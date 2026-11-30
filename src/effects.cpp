#include "effects.h"

#include <windows.h>
#include <MinHook.h>

#include <atomic>
#include <cstdint>
#include <cstring>

#include "log.h"
#include "sigscan.h"

namespace effects {
namespace {

// Warrior & hunter hits: the game passes a factor of 1.0 to the routine that applies a hit:
//   lea rdx,[rsp+38]; mov rcx,rsi; mov dword ptr [rsp+50], 1.0f; call ApplyHit
// The factor is the last 4 bytes of the pattern; it is rewritten in place.
const char* kSigWarriorHunter = "48 8D 54 24 38 48 8B CE C7 44 24 50 00 00 80 3F";
constexpr int kWarriorHunterImm = 12;
constexpr float kNormal = 1.0f;

// Assassin hits: a small function returning the assassin damage stat: mov eax,[rcx+194h]; ret
const char* kSigAssassin = "8B 81 94 01 00 00 C3 CC CC CC CC CC CC CC";

// The game's "set adrenaline" routine (exe+0x22D7560 on 1.5.6): SetAdrenaline(owner, newValue, flag).
// It keeps the current value at +0x2A8, caps it at the maximum (+0x2AC) and recounts full
// segments (+0x2B0). Every gain and every spend passes through it. Found from the trainer's
// "Adrenaline update routine" fingerprint; see the developer notes.
const char* kSigSetAdrenaline = "40 53 48 83 EC 20 45 0F B6 C8 48 8B D9 39 91 A8 02 00 00";
constexpr uintptr_t kAdrenalineNow = 0x2A8;
constexpr uintptr_t kAdrenalineMax = 0x2AC;
constexpr int kMaxOwnersLogged = 8;  // distinct adrenaline owners written to the log (player vs others)

float* g_imm = nullptr;  // the 1.0f inside the warrior & hunter code
using GetIntFn = int (*)(uintptr_t);
GetIntFn g_origAssassin = nullptr;
std::atomic<float> g_factor{kNormal};
float g_written = kNormal;

using SetAdrenalineFn = uintptr_t (*)(uintptr_t owner, unsigned value, unsigned char flag);
SetAdrenalineFn g_origSetAdrenaline = nullptr;
std::atomic<float> g_adrFactor{kNormal};
uintptr_t g_owners[kMaxOwnersLogged] = {};
std::atomic<int> g_ownerCount{0};

// Reads the owner's current and maximum adrenaline; false if the memory isn't readable.
bool ReadAdrenaline(uintptr_t owner, unsigned& now, unsigned& max) {
    __try {
        now = *reinterpret_cast<const unsigned*>(owner + kAdrenalineNow);
        max = *reinterpret_cast<const unsigned*>(owner + kAdrenalineMax);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void NoteOwner(uintptr_t owner, unsigned now, unsigned max, unsigned value) {
    const int n = g_ownerCount.load(std::memory_order_relaxed);
    for (int i = 0; i < n && i < kMaxOwnersLogged; ++i)
        if (g_owners[i] == owner) return;
    if (n >= kMaxOwnersLogged) return;
    g_owners[n] = owner;
    g_ownerCount.store(n + 1, std::memory_order_relaxed);
    LOG("effects: adrenaline owner #%d at %p (now %u, max %u, being set to %u)", n + 1, reinterpret_cast<void*>(owner), now, max, value);
}

uintptr_t DetourSetAdrenaline(uintptr_t owner, unsigned value, unsigned char flag) {
    unsigned now = 0, max = 0;
    if (ReadAdrenaline(owner, now, max)) {
        NoteOwner(owner, now, max, value);
        const float f = g_adrFactor.load(std::memory_order_relaxed);
        if (f != kNormal && value > now) {  // a gain: keep only part of it
            const unsigned gain = value - now;
            value = now + static_cast<unsigned>(static_cast<float>(gain) * f);
        }
    }
    return g_origSetAdrenaline(owner, value, flag);
}

int DetourAssassin(uintptr_t self) {
    const int v = g_origAssassin(self);
    const float f = g_factor.load(std::memory_order_relaxed);
    return f == kNormal ? v : static_cast<int>(static_cast<float>(v) * f);
}

bool WriteImm(float value) {
    DWORD old = 0;
    if (!VirtualProtect(g_imm, sizeof(float), PAGE_EXECUTE_READWRITE, &old)) return false;
    // 4-byte aligned in Steam 1.5.6, so the game never sees half a value.
    LONG bits = 0;
    std::memcpy(&bits, &value, sizeof bits);
    InterlockedExchange(reinterpret_cast<volatile LONG*>(g_imm), bits);
    VirtualProtect(g_imm, sizeof(float), old, &old);
    FlushInstructionCache(GetCurrentProcess(), g_imm, sizeof(float));
    return true;
}

uintptr_t Base() { return reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr)); }

}  // namespace

bool Init() {
    int count = 0;
    uintptr_t wh = sigscan::Find(kSigWarriorHunter, &count);
    if (count == 1) {
        g_imm = reinterpret_cast<float*>(wh + kWarriorHunterImm);
        LOG("effects: warrior & hunter damage factor at exe+0x%llX", static_cast<unsigned long long>(wh - Base()));
    } else {
        LOG("effects: warrior & hunter damage code has %d matches (need 1); not changed", count);
    }
    uintptr_t as = sigscan::Find(kSigAssassin, &count);
    if (count == 1) {
        MH_STATUS st = MH_Initialize();
        if ((st == MH_OK || st == MH_ERROR_ALREADY_INITIALIZED) &&
            MH_CreateHook(reinterpret_cast<void*>(as), reinterpret_cast<void*>(&DetourAssassin), reinterpret_cast<void**>(&g_origAssassin)) == MH_OK &&
            MH_EnableHook(reinterpret_cast<void*>(as)) == MH_OK) {
            LOG("effects: assassin damage at exe+0x%llX hooked", static_cast<unsigned long long>(as - Base()));
        } else {
            LOG("effects: assassin damage could not be hooked; not changed");
        }
    } else {
        LOG("effects: assassin damage code has %d matches (need 1); not changed", count);
    }
    uintptr_t adr = sigscan::Find(kSigSetAdrenaline, &count);
    if (count == 1) {
        MH_STATUS st = MH_Initialize();
        if ((st == MH_OK || st == MH_ERROR_ALREADY_INITIALIZED) &&
            MH_CreateHook(reinterpret_cast<void*>(adr), reinterpret_cast<void*>(&DetourSetAdrenaline), reinterpret_cast<void**>(&g_origSetAdrenaline)) == MH_OK &&
            MH_EnableHook(reinterpret_cast<void*>(adr)) == MH_OK) {
            LOG("effects: adrenaline routine at exe+0x%llX hooked", static_cast<unsigned long long>(adr - Base()));
        } else {
            g_origSetAdrenaline = nullptr;
            LOG("effects: adrenaline routine could not be hooked; not changed");
        }
    } else {
        LOG("effects: adrenaline routine has %d matches (need 1); not changed", count);
    }
    return g_imm || g_origAssassin || g_origSetAdrenaline;
}

void SetAdrenalineFactor(float factor) {
    if (!(factor >= 0.0f && factor <= 100.0f)) factor = kNormal;
    g_adrFactor.store(factor, std::memory_order_relaxed);
}

void SetDamageFactor(float factor) {
    if (!(factor > 0.0f && factor <= 100.0f)) factor = kNormal;
    g_factor.store(factor, std::memory_order_relaxed);
    if (g_imm && factor != g_written) {
        if (WriteImm(factor)) g_written = factor;
        else LOG("effects: could not change the damage factor (%lu)", GetLastError());
    }
}

}  // namespace effects
