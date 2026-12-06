#include "gamepad.h"

#include <windows.h>
#include <Xinput.h>
#include <MinHook.h>

#include <atomic>
#include <cstring>

#include "PadButtons.h"
#include "log.h"

namespace gamepad {
namespace {

using GetStateFn = DWORD(WINAPI*)(DWORD, XINPUT_STATE*);
using TestPadFn = unsigned (*)();

constexpr int kMaxHooks = 6;
constexpr int kMaxCombos = 8;
constexpr DWORD kUsers = 4;  // XUSER_MAX_COUNT
constexpr ULONGLONG kRescanMs = 2000;  // with no pad, look again this often (asking empty slots is slow)

GetStateFn g_orig[kMaxHooks] = {};
GetStateFn g_read = nullptr;  // for the plugin's own reads (an export; goes through the hooks, which then pass it on)
TestPadFn g_test = nullptr;   // the stand-in game's pad

std::atomic<unsigned> g_hold[kMaxCombos], g_button[kMaxCombos];
std::atomic<int> g_count{0};
std::atomic<bool> g_active{false};
std::atomic<unsigned> g_hidden[kUsers];  // buttons the game is not shown, until they are let go
std::atomic<unsigned> g_prev[kUsers];    // what the game was last told was held (raw), to see new presses

thread_local int t_depth = 0;  // >0 inside XInput called by a hook or by the plugin: pass the state on as is

int g_user = -1;  // the slot the pad was last found in
ULONGLONG g_nextScan = 0;

// The state XInput gave the game, with the hidden buttons taken out.
void Filter(DWORD user, XINPUT_STATE* st) {
    XINPUT_GAMEPAD& g = st->Gamepad;
    const unsigned raw = padbuttons::Bits(g.wButtons, g.bLeftTrigger, g.bRightTrigger);
    const unsigned fresh = raw & ~g_prev[user].exchange(raw);
    unsigned hidden = g_hidden[user].load() & raw;  // let go: shown again
    if (g_active.load()) {
        const int n = g_count.load();
        for (int i = 0; i < n; ++i) {
            const unsigned hold = g_hold[i].load(), button = g_button[i].load();
            if (button && (fresh & button) && (raw & hold) == hold) hidden |= button;
        }
    }
    g_hidden[user].store(hidden);
    if (!hidden) return;
    g.wButtons = static_cast<WORD>(g.wButtons & ~(hidden & 0xFFFF));
    if (hidden & padbuttons::kLT) g.bLeftTrigger = 0;
    if (hidden & padbuttons::kRT) g.bRightTrigger = 0;
}

DWORD Hooked(int i, DWORD user, XINPUT_STATE* st) {
    ++t_depth;
    DWORD r = g_orig[i](user, st);
    --t_depth;
    if (g_test && st && user == 0) {  // stand-in game: its pad is in slot 0
        const unsigned b = g_test();
        std::memset(st, 0, sizeof *st);
        st->Gamepad.wButtons = static_cast<WORD>(b & 0xFFFF);
        st->Gamepad.bLeftTrigger = (b & padbuttons::kLT) ? 255 : 0;
        st->Gamepad.bRightTrigger = (b & padbuttons::kRT) ? 255 : 0;
        r = ERROR_SUCCESS;
    }
    if (t_depth > 0 || r != ERROR_SUCCESS || !st || user >= kUsers) return r;
    Filter(user, st);
    return r;
}

template <int I>
DWORD WINAPI Detour(DWORD user, XINPUT_STATE* st) {
    return Hooked(I, user, st);
}
constexpr GetStateFn kDetours[kMaxHooks] = {&Detour<0>, &Detour<1>, &Detour<2>, &Detour<3>, &Detour<4>, &Detour<5>};

}  // namespace

bool Install() {
    g_test = reinterpret_cast<TestPadFn>(GetProcAddress(GetModuleHandleW(nullptr), "SurvivalTest_PadButtons"));
    const wchar_t* dlls[] = {L"xinput9_1_0.dll", L"xinput1_4.dll", L"xinput1_3.dll", L"xinput1_2.dll", L"xinput1_1.dll"};
    void* done[kMaxHooks] = {};
    int n = 0;
    MH_STATUS st = MH_Initialize();
    const bool mh = st == MH_OK || st == MH_ERROR_ALREADY_INITIALIZED;
    for (const wchar_t* dll : dlls) {
        HMODULE m = GetModuleHandleW(dll);
        if (!m) continue;
        // XInputGetState, and the unnamed ordinal 100 (the same with the Guide button) that some games use.
        for (const char* proc : {"XInputGetState", reinterpret_cast<const char*>(100)}) {
            void* target = reinterpret_cast<void*>(GetProcAddress(m, proc));
            if (!target || n >= kMaxHooks) continue;
            bool seen = false;
            for (int i = 0; i < n; ++i) seen |= done[i] == target;
            if (seen) continue;  // one DLL forwarding to another: hook the function once
            if (!g_read && proc != reinterpret_cast<const char*>(100)) g_read = reinterpret_cast<GetStateFn>(target);
            if (mh && MH_CreateHook(target, reinterpret_cast<void*>(kDetours[n]), reinterpret_cast<void**>(&g_orig[n])) == MH_OK &&
                MH_EnableHook(target) == MH_OK) {
                done[n++] = target;
                LOG("gamepad: %ls %s hooked (combo buttons can be kept from the game)", dll,
                    proc == reinterpret_cast<const char*>(100) ? "ordinal 100" : proc);
            }
        }
    }
    if (!g_read) {  // the game hasn't loaded XInput: read the pad anyway (nothing to keep from the game)
        if (HMODULE m = LoadLibraryW(L"xinput1_4.dll")) g_read = reinterpret_cast<GetStateFn>(GetProcAddress(m, "XInputGetState"));
        LOG("gamepad: the game has no XInput loaded; %s", g_read ? "reading the pad through xinput1_4.dll" : "no XInput found, gamepad off");
    }
    return g_read != nullptr || g_test != nullptr;
}

void SetCombos(const std::vector<Combo>& combos, bool active) {
    int n = 0;
    for (const Combo& c : combos) {
        if (!c.button || n >= kMaxCombos) continue;
        g_hold[n].store(c.hold);
        g_button[n].store(c.button);
        ++n;
    }
    g_count.store(n);
    g_active.store(active && n > 0);
}

unsigned Read() {
    if (!g_read && !g_test) return 0;
    XINPUT_STATE s{};
    auto ask = [&](DWORD user) {
        if (g_test) {  // through the hook, like the game: it fills slot 0 from the stand-in
            if (user != 0) return false;
            ++t_depth;
            const DWORD r = g_read ? g_read(0, &s) : ERROR_DEVICE_NOT_CONNECTED;
            --t_depth;
            if (r != ERROR_SUCCESS || !g_read) {
                const unsigned b = g_test();
                s = {};
                s.Gamepad.wButtons = static_cast<WORD>(b & 0xFFFF);
                s.Gamepad.bLeftTrigger = (b & padbuttons::kLT) ? 255 : 0;
                s.Gamepad.bRightTrigger = (b & padbuttons::kRT) ? 255 : 0;
            }
            return true;
        }
        ++t_depth;
        const DWORD r = g_read(user, &s);
        --t_depth;
        return r == ERROR_SUCCESS;
    };
    if (g_user >= 0 && ask(static_cast<DWORD>(g_user)))
        return padbuttons::Bits(s.Gamepad.wButtons, s.Gamepad.bLeftTrigger, s.Gamepad.bRightTrigger);
    if (g_user >= 0) {
        LOG("gamepad: the pad in slot %d is gone", g_user + 1);
        g_user = -1;
        g_nextScan = 0;
    }
    if (GetTickCount64() < g_nextScan) return 0;
    g_nextScan = GetTickCount64() + kRescanMs;
    for (DWORD u = 0; u < kUsers; ++u)
        if (ask(u)) {
            g_user = static_cast<int>(u);
            LOG("gamepad: found a pad in slot %d", g_user + 1);
            return padbuttons::Bits(s.Gamepad.wButtons, s.Gamepad.bLeftTrigger, s.Gamepad.bRightTrigger);
        }
    return 0;
}

}  // namespace gamepad
