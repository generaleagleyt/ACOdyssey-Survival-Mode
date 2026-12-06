#include "torches.h"

#include <windows.h>
#include <MinHook.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <mutex>
#include <vector>

#include "callwatch.h"
#include "inventory.h"
#include "log.h"
#include "sigscan.h"

namespace torches {
namespace {

// ---- Tuning ------------------------------------------------------------------
constexpr unsigned long long kTorchId = 0x00000167ACE055A9ULL;  // "Torch" (ACD_TrashLoot_Uncommon_Torch)
constexpr ULONGLONG kStoredWithinMs = 750;    // let go + deleted within this = put away (seen: ~35 ms)
constexpr ULONGLONG kRecountMs = 5000;        // ask the bag ourselves when no bag read happened for this long
constexpr ULONGLONG kRefusedMsgEveryMs = 2500; // the "no torch" message at most this often (T is held down)
constexpr const char* kMsgNoTorch = "No torch in your bag";
constexpr int kTagAdd = 50;
constexpr int kTagRemove = 51;
constexpr int kTagCount = 52;

// ToggleTorch(self, component, takeOut) at exe+0x36EBB70 (1.5.6): the player's T. Takes out (takeOut=1: sends the
// "pull out torch" message 0xF9 through exe+0x3644200) or puts away (exe+0x3676C20); returns whether it worked, and
// only then updates the HUD. One caller (exe+0x36ED2E5, the player's weapon-selection logic).
const char* kSigToggle =
    "48 89 5C 24 10 48 89 6C 24 20 57 48 83 EC 20 48 89 74 24 30 48 8B F2 C6 44 24 40 00 41 0F B6 F8 48 8B D9 45 84 C0 "
    "74 ?? 48 8B 89 50 01 00 00 E8";
const char* kSigToggleHooked =  // the same after another plugin put a 5-byte jump over its start
    "E9 ?? ?? ?? ?? 48 89 6C 24 20 57 48 83 EC 20 48 89 74 24 30 48 8B F2 C6 44 24 40 00 41 0F B6 F8 48 8B D9 45 84 C0 "
    "74 ?? 48 8B 89 50 01 00 00 E8";
constexpr const char* kTorchClass = "TorchComponent";
constexpr int kTypeFnSlot = 8;
constexpr int kSlotDelete = 0;     // deleting destructor
constexpr int kSlotLetGo = 86;     // (torch, character, ...): a character's hand lets go (put away, thrown, dropped)
constexpr int kSlotPickedUp = 90;  // (torch, character, ...): a character picks it up from the ground
constexpr int kLastSlot = 98;      // the vtable's last method (slot 99 is no longer code): a shape check

using ToggleFn = uint64_t (*)(uintptr_t self, uintptr_t component, uint64_t takeOut);
ToggleFn g_origToggle = nullptr;

bool g_available = false;
std::atomic<bool> g_enabled{true};
bool g_popup = true;
std::atomic<uintptr_t> g_player{0};
uintptr_t g_base = 0, g_end = 0;

// Game threads -> frame.
std::atomic<int> g_refused{0};
std::atomic<int> g_pickedUp{0};
struct LetGo {
    uintptr_t torch;
    ULONGLONG tick;
    bool deleted;
};
std::mutex g_mutex;
std::vector<LetGo> g_letGo;        // the player's torches that left the hand, not yet judged
std::atomic<int> g_letGoCount{0};  // g_letGo.size(), read without the lock

// Frame only.
int g_owedAdd = 0, g_owedRemove = 0;  // Torch items still to give / take
int g_adding = 0, g_removing = 0;     // in the running job
std::atomic<int> g_pending{0};        // owed + running, signed (+ adds, - removes): the bag will change by this much
ULONGLONG g_lastRefusedMsg = 0;
const char* g_message = nullptr;

// What the bag holds once the pending changes are done (-1 = not known yet).
int Expected() {
    const int c = inventory::WatchedCount();
    return c < 0 ? -1 : c + g_pending.load();
}

uint64_t DetourToggle(uintptr_t self, uintptr_t component, uint64_t takeOut) {
    if ((takeOut & 0xFF) && g_enabled.load(std::memory_order_relaxed) && Expected() == 0) {
        g_refused.fetch_add(1, std::memory_order_relaxed);
        return 0;  // "didn't work": the game skips the torch and the HUD change
    }
    return g_origToggle(self, component, takeOut);
}

void OnLetGo(int, const uint64_t* regs) {
    const uintptr_t player = g_player.load(std::memory_order_relaxed);
    if (!player || regs[callwatch::RDX] != player) return;
    std::lock_guard<std::mutex> lock(g_mutex);
    g_letGo.push_back({static_cast<uintptr_t>(regs[callwatch::RCX]), GetTickCount64(), false});
    g_letGoCount = static_cast<int>(g_letGo.size());
}

void OnPickedUp(int, const uint64_t* regs) {
    const uintptr_t player = g_player.load(std::memory_order_relaxed);
    if (player && regs[callwatch::RDX] == player) g_pickedUp.fetch_add(1);
}

void OnDeleted(int, const uint64_t* regs) {
    if (!g_letGoCount.load(std::memory_order_relaxed)) return;  // nearly always: no lock
    std::lock_guard<std::mutex> lock(g_mutex);
    for (LetGo& g : g_letGo)
        if (g.torch == regs[callwatch::RCX]) g.deleted = true;
}

uint32_t Crc32(const char* s) {  // same as zlib.crc32: game type ids are the CRC32 of the class name
    uint32_t c = 0xFFFFFFFFu;
    for (; *s; ++s) {
        c ^= static_cast<uint8_t>(*s);
        for (int k = 0; k < 8; ++k) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
    }
    return ~c;
}

bool InImage(uintptr_t p) { return p > g_base && p < g_end; }

// The class's vtable: the one place in the exe's data that points at its type function (in slot 8).
uintptr_t FindVtable(const char* cls) {
    const uint32_t id = Crc32(cls);
    char pattern[32];
    snprintf(pattern, sizeof pattern, "B8 %02X %02X %02X %02X C3", id & 0xFF, (id >> 8) & 0xFF, (id >> 16) & 0xFF, id >> 24);
    int count = 0;
    const uintptr_t typeFn = sigscan::Find(pattern, &count);
    if (count != 1) {
        LOG("torches: %s type function found %d times (need 1)", cls, count);
        return 0;
    }
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(g_base);
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(g_base + dos->e_lfanew);
    const IMAGE_SECTION_HEADER* sec = IMAGE_FIRST_SECTION(nt);
    std::vector<uintptr_t> hits;
    for (int i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++sec) {
        const DWORD ch = sec->Characteristics;
        if (!(ch & IMAGE_SCN_CNT_INITIALIZED_DATA) || (ch & IMAGE_SCN_MEM_EXECUTE) || !(ch & IMAGE_SCN_MEM_READ)) continue;
        const auto* p = reinterpret_cast<const uintptr_t*>(g_base + sec->VirtualAddress);
        const size_t n = std::min(sec->Misc.VirtualSize, sec->SizeOfRawData) / 8;
        for (size_t k = kTypeFnSlot; k < n; ++k)
            if (p[k] == typeFn) hits.push_back(reinterpret_cast<uintptr_t>(p + k - kTypeFnSlot));
    }
    if (hits.size() != 1) {
        LOG("torches: %s vtable found %zu times (need 1)", cls, hits.size());
        return 0;
    }
    return hits[0];
}

void Message(const char* m) { g_message = m; }

}  // namespace

bool Available() { return g_available; }

bool Install() {
    g_base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(g_base + reinterpret_cast<const IMAGE_DOS_HEADER*>(g_base)->e_lfanew);
    g_end = g_base + nt->OptionalHeader.SizeOfImage;
    inventory::SetWatched(kTorchId);
    MH_STATUS st = MH_Initialize();
    if (st != MH_OK && st != MH_ERROR_ALREADY_INITIALIZED) return false;

    // The stand-in game (TestHost) hands over its own versions of the four routines.
    HMODULE exe = GetModuleHandleW(nullptr);
    uintptr_t toggle = reinterpret_cast<uintptr_t>(GetProcAddress(exe, "SurvivalTest_TorchToggle"));
    uintptr_t letGo = reinterpret_cast<uintptr_t>(GetProcAddress(exe, "SurvivalTest_TorchLetGo"));
    uintptr_t pickedUp = reinterpret_cast<uintptr_t>(GetProcAddress(exe, "SurvivalTest_TorchPickedUp"));
    uintptr_t deleted = reinterpret_cast<uintptr_t>(GetProcAddress(exe, "SurvivalTest_TorchDeleted"));
    const bool standIn = toggle != 0;
    if (!standIn) {
        int count = 0;
        toggle = sigscan::Find(kSigToggle, &count);
        if (count != 1) {
            int hooked = 0;
            const uintptr_t at = sigscan::Find(kSigToggleHooked, &hooked);
            if (count == 0 && hooked == 1) toggle = at;
            else {
                LOG("torches: the player's torch routine found %d times (need 1); torches stay as in the game", count + hooked);
                return false;
            }
        }
        const uintptr_t vt = FindVtable(kTorchClass);
        if (!vt) return false;
        const auto* slots = reinterpret_cast<const uintptr_t*>(vt);
        if (!InImage(slots[kLastSlot]) || InImage(slots[kLastSlot + 1])) {
            LOG("torches: %s vtable is not the expected shape (%d methods); torches stay as in the game", kTorchClass, kLastSlot + 1);
            return false;
        }
        deleted = slots[kSlotDelete];
        letGo = slots[kSlotLetGo];
        pickedUp = slots[kSlotPickedUp];
        LOG("torches: %s vtable at exe+0x%llX", kTorchClass, static_cast<unsigned long long>(vt - g_base));
    }
    if (!toggle || !letGo || !pickedUp || !deleted) {
        LOG("torches: stand-in routines missing; torches stay as in the game");
        return false;
    }
    if (MH_CreateHook(reinterpret_cast<void*>(toggle), reinterpret_cast<void*>(&DetourToggle), reinterpret_cast<void**>(&g_origToggle)) != MH_OK ||
        MH_EnableHook(reinterpret_cast<void*>(toggle)) != MH_OK) {
        LOG("torches: could not hook the player's torch routine; torches stay as in the game");
        return false;
    }
    const bool watched = callwatch::Watch(letGo, &OnLetGo, 0) && callwatch::Watch(pickedUp, &OnPickedUp, 0) &&
                         callwatch::Watch(deleted, &OnDeleted, 0);
    if (!watched) {
        // T is still refused correctly with an empty bag; only throwing / picking up would not change the bag.
        LOG("torches: could not watch the torch object (let go / picked up / deleted); torches stay as in the game");
        MH_DisableHook(reinterpret_cast<void*>(toggle));
        return false;
    }
    auto rel = [](uintptr_t a) { return static_cast<unsigned long long>(a - g_base); };
    LOG("torches: hooked%s: T at exe+0x%llX, let go exe+0x%llX, picked up exe+0x%llX, deleted exe+0x%llX",
        standIn ? " (TestHost stand-in)" : "", rel(toggle), rel(letGo), rel(pickedUp), rel(deleted));
    g_available = true;
    return true;
}

void Configure(bool enabled, bool popup) {
    if (g_enabled.exchange(enabled) != enabled) {
        LOG("torches: %s", enabled ? "torches are items (T needs a Torch in the bag)" : "off (torches as in the game)");
        Reset("setting changed");
    }
    g_popup = popup;
}

void Reset(const char* why) {
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        g_letGo.clear();
        g_letGoCount = 0;
    }
    g_pickedUp = 0;
    g_owedAdd = g_owedRemove = 0;
    g_pending = g_adding - g_removing;  // a running job still finishes
    inventory::ForgetWatched();
    if (why) LOG("torches: reset (%s)", why);
}

void Frame(uintptr_t player, bool quiet, bool calm) {
    g_player.store(player, std::memory_order_relaxed);
    if (!g_available) return;
    if (!g_enabled) {
        g_refused = 0;
        g_pickedUp = 0;
        if (g_letGoCount) {
            std::lock_guard<std::mutex> lock(g_mutex);
            g_letGo.clear();
            g_letGoCount = 0;
        }
        return;
    }
    const ULONGLONG now = GetTickCount64();
    if (g_refused.exchange(0)) {
        if (now - g_lastRefusedMsg >= kRefusedMsgEveryMs) {
            Message(kMsgNoTorch);
            LOG("torches: T refused (no Torch in the bag)");
        }
        g_lastRefusedMsg = now;
    }
    if (const int n = g_pickedUp.exchange(0)) {
        g_owedAdd += n;
        g_pending += n;
        LOG("torches: picked up %d torch(es) from the ground: +%d Torch", n, n);
    }
    if (g_letGoCount) {
        std::lock_guard<std::mutex> lock(g_mutex);
        for (size_t i = 0; i < g_letGo.size();) {
            const LetGo& g = g_letGo[i];
            if (!g.deleted && now - g.tick < kStoredWithinMs) {
                ++i;
                continue;
            }
            if (g.deleted) LOG("torches: put away (%llu ms after letting go): the bag keeps it", now - g.tick);
            else {
                ++g_owedRemove;
                --g_pending;
                LOG("torches: thrown or dropped (still in the world after %llu ms): -1 Torch", kStoredWithinMs);
            }
            g_letGo.erase(g_letGo.begin() + static_cast<long long>(i));
        }
        g_letGoCount = static_cast<int>(g_letGo.size());
    }
    if (!quiet || !player || inventory::Busy()) return;
    if (g_owedAdd > 0) {
        if (inventory::StartAdd(kTorchId, g_owedAdd, g_popup, kTagAdd)) {
            g_adding = g_owedAdd;
            g_owedAdd = 0;
        }
        return;
    }
    if (g_owedRemove > 0) {
        if (inventory::StartRemoveUpTo({kTorchId}, g_owedRemove, kTagRemove)) {
            g_removing = g_owedRemove;
            g_owedRemove = 0;
        }
        return;
    }
    ULONGLONG when = 0;
    inventory::WatchedCount(&when);
    if (calm && now - when >= kRecountMs) inventory::StartCount(kTorchId, kTagCount);
}

bool OnResult(const inventory::Result& r) {
    if (r.tag == kTagAdd) {
        g_pending -= g_adding;
        if (r.kind != inventory::Result::Added) LOG("torches: giving %d Torch FAILED (%s)", g_adding, r.error.c_str());
        g_adding = 0;
        return true;
    }
    if (r.tag == kTagRemove) {
        g_pending += g_removing;
        if (r.kind == inventory::Result::Removed && r.amount < g_removing) {
            g_owedRemove += g_removing - r.amount;  // one stack had fewer: take the rest from the next
            g_pending -= g_removing - r.amount;
        } else if (r.kind == inventory::Result::NoneCarried) {
            LOG("torches: no Torch left in the bag to take");
        } else if (r.kind != inventory::Result::Removed) {
            LOG("torches: taking %d Torch FAILED (%s)", g_removing, r.error.c_str());
        }
        g_removing = 0;
        return true;
    }
    if (r.tag == kTagCount) {
        if (r.kind != inventory::Result::Counted) LOG("torches: counting torches failed (%s)", r.error.c_str());
        return true;
    }
    return false;
}

const char* TakeMessage() {
    const char* m = g_message;
    g_message = nullptr;
    return m;
}

}  // namespace torches
