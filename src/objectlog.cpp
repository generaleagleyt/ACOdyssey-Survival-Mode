#include "objectlog.h"

#include <windows.h>
#include <MinHook.h>
#include <intrin.h>

#include <algorithm>
#include <atomic>
#include <string>
#include <vector>

#include "log.h"

namespace objectlog {
namespace {

// ---- Tuning ------------------------------------------------------------------
constexpr ULONGLONG kWindowMs = 3000;  // how long after a mark to collect
constexpr uint32_t kRareBefore = 3;    // "normally rare" = built fewer times than this before the mark
constexpr size_t kMaxLines = 40;       // log lines per window
constexpr size_t kTableSize = 16384;   // distinct callers tracked per kind (power of two)

enum Kind { kEvent, kPage, kViewModel, kKinds };
const char* kKindName[kKinds] = {"event", "page", "view model"};

struct Slot {
    std::atomic<uintptr_t> key{0};  // return address into the code that built the object
    std::atomic<uint32_t> count{0};
};
Slot g_table[kKinds][kTableSize];

using BaseFn = uintptr_t (*)(uintptr_t, uintptr_t, uintptr_t, uintptr_t);
BaseFn g_orig[kKinds] = {};
bool g_active = false;

void Count(int kind, uintptr_t caller) {
    size_t h = (caller >> 2) * 0x9E3779B97F4A7C15ull;
    for (size_t probe = 0; probe < 64; ++probe) {
        Slot& s = g_table[kind][(h + probe) & (kTableSize - 1)];
        uintptr_t k = s.key.load(std::memory_order_relaxed);
        if (k == 0) {
            uintptr_t expected = 0;
            if (s.key.compare_exchange_strong(expected, caller)) k = caller;
            else k = expected;
        }
        if (k == caller) {
            s.count.fetch_add(1, std::memory_order_relaxed);
            return;
        }
    }
}

template <int K>
uintptr_t Detour(uintptr_t a, uintptr_t b, uintptr_t c, uintptr_t d) {
    Count(K, reinterpret_cast<uintptr_t>(_ReturnAddress()));
    return g_orig[K](a, b, c, d);
}

uintptr_t Base() { return reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr)); }

// Window state (render thread only).
std::vector<uint32_t> g_before;  // counts at the mark, same layout as g_table
ULONGLONG g_windowEnd = 0;
std::string g_why;

}  // namespace

void Install(uintptr_t eventBase, uintptr_t pageBase, uintptr_t viewModelBase) {
    MH_STATUS st = MH_Initialize();
    if (st != MH_OK && st != MH_ERROR_ALREADY_INITIALIZED) return;
    const uintptr_t bases[kKinds] = {eventBase, pageBase, viewModelBase};
    void* detours[kKinds] = {reinterpret_cast<void*>(&Detour<kEvent>), reinterpret_cast<void*>(&Detour<kPage>),
                             reinterpret_cast<void*>(&Detour<kViewModel>)};
    for (int k = 0; k < kKinds; ++k) {
        if (!bases[k]) continue;
        void* target = reinterpret_cast<void*>(bases[k]);
        const bool ok = MH_CreateHook(target, detours[k], reinterpret_cast<void**>(&g_orig[k])) == MH_OK && MH_EnableHook(target) == MH_OK;
        LOG("objectlog: %s base at exe+0x%llX %s", kKindName[k], static_cast<unsigned long long>(bases[k] - Base()), ok ? "watched" : "could NOT be hooked");
        g_active = g_active || ok;
    }
    if (g_active) LOG("objectlog: on. Press Esc or the object log key at a moment of interest; results appear 3 s later");
}

bool Active() { return g_active; }

void Mark(const char* why) {
    if (!g_active) return;
    if (g_windowEnd) return;  // one window at a time
    g_before.resize(kKinds * kTableSize);
    for (int k = 0; k < kKinds; ++k)
        for (size_t i = 0; i < kTableSize; ++i) g_before[k * kTableSize + i] = g_table[k][i].count.load(std::memory_order_relaxed);
    g_why = why;
    g_windowEnd = GetTickCount64() + kWindowMs;
    LOG("objectlog: mark (%s)", why);
}

void Frame() {
    if (!g_windowEnd || GetTickCount64() < g_windowEnd) return;
    struct Hit {
        int kind;
        uintptr_t caller;
        uint32_t now, before;
    };
    std::vector<Hit> hits;
    for (int k = 0; k < kKinds; ++k)
        for (size_t i = 0; i < kTableSize; ++i) {
            const uint32_t now = g_table[k][i].count.load(std::memory_order_relaxed);
            const uint32_t before = g_before[k * kTableSize + i];
            if (now > before && before < kRareBefore) hits.push_back({k, g_table[k][i].key.load(), now, before});
        }
    std::sort(hits.begin(), hits.end(), [](const Hit& a, const Hit& b) { return a.kind != b.kind ? a.kind < b.kind : a.caller < b.caller; });
    LOG("objectlog: after mark (%s): %zu rare thing(s) built", g_why.c_str(), hits.size());
    for (size_t i = 0; i < hits.size() && i < kMaxLines; ++i)
        LOG("objectlog:   %s built by exe+0x%llX  x%u (before the mark: %u)", kKindName[hits[i].kind],
            static_cast<unsigned long long>(hits[i].caller - Base()), hits[i].now - hits[i].before, hits[i].before);
    g_windowEnd = 0;
}

}  // namespace objectlog
