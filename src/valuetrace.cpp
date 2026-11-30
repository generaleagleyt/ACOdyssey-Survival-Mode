#include "valuetrace.h"

#include <windows.h>
#include <tlhelp32.h>

#include <atomic>
#include <cstdio>

#include "log.h"

namespace valuetrace {
namespace {

constexpr int kMaxHits = 16;     // kept between two TakeHits calls
constexpr int kMaxFrames = 24;   // call chain depth noted per hit
constexpr int kMaxScan = 24;     // code addresses found on the raw stack (when the chain is cut short)
constexpr int kScanBytes = 0x1000;

struct RawHit {
    int slot;
    int value;
    DWORD thread;
    int frames;
    DWORD64 rip[kMaxFrames];
    int scanned;
    DWORD64 scan[kMaxScan];
    DWORD64 reg[12];  // rax rbx rcx rdx rsi rdi rbp r8 r9 r12 r13 r14
};

std::atomic<uintptr_t> g_addr[kSlots] = {};
std::atomic_flag g_lock = ATOMIC_FLAG_INIT;
RawHit g_hits[kMaxHits];
int g_hitCount = 0;
PVOID g_veh = nullptr;
uintptr_t g_exeBase = 0, g_exeEnd = 0;

bool InExe(DWORD64 a) { return a >= g_exeBase && a < g_exeEnd; }

// Walks the call chain from the context of the write (no allocation: runs on the game's thread).
int Unwind(CONTEXT c, DWORD64* out) {
    int n = 0;
    __try {
        while (n < kMaxFrames && c.Rip) {
            out[n++] = c.Rip;
            DWORD64 imageBase = 0;
            PRUNTIME_FUNCTION fe = RtlLookupFunctionEntry(c.Rip, &imageBase, nullptr);
            if (fe) {
                PVOID handlerData = nullptr;
                DWORD64 establisher = 0;
                RtlVirtualUnwind(UNW_FLAG_NHANDLER, imageBase, c.Rip, fe, &c, &handlerData, &establisher, nullptr);
            } else {
                c.Rip = *reinterpret_cast<DWORD64*>(c.Rsp);  // leaf function: the return address is on top
                c.Rsp += 8;
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    return n;
}

// Values on the raw stack that point into the game's code: likely return addresses, even where unwinding fails.
int ScanStack(DWORD64 rsp, DWORD64* out) {
    int n = 0;
    __try {
        for (int off = 0; off < kScanBytes && n < kMaxScan; off += 8) {
            const DWORD64 v = *reinterpret_cast<DWORD64*>(rsp + off);
            if (InExe(v)) out[n++] = v;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    return n;
}

LONG CALLBACK Handler(PEXCEPTION_POINTERS ep) {
    if (ep->ExceptionRecord->ExceptionCode != EXCEPTION_SINGLE_STEP) return EXCEPTION_CONTINUE_SEARCH;
    CONTEXT* c = ep->ContextRecord;
    int slot = -1;
    for (int i = 0; i < kSlots; ++i)
        if ((c->Dr6 & (1ull << i)) && g_addr[i].load()) slot = i;
    if (slot < 0) return EXCEPTION_CONTINUE_SEARCH;  // not one of our traces
    const uintptr_t addr = g_addr[slot].load();
    c->Dr6 &= ~0xFull;
    if (!g_lock.test_and_set(std::memory_order_acquire)) {
        if (g_hitCount < kMaxHits) {
            RawHit& h = g_hits[g_hitCount++];
            h.slot = slot;
            __try {
                h.value = *reinterpret_cast<int*>(addr);
            } __except (EXCEPTION_EXECUTE_HANDLER) {
                h.value = -1;
            }
            h.thread = GetCurrentThreadId();
            h.frames = Unwind(*c, h.rip);
            h.scanned = ScanStack(c->Rsp, h.scan);
            const DWORD64 r[12] = {c->Rax, c->Rbx, c->Rcx, c->Rdx, c->Rsi, c->Rdi, c->Rbp, c->R8, c->R9, c->R12, c->R13, c->R14};
            for (int i = 0; i < 12; ++i) h.reg[i] = r[i];
        }
        g_lock.clear(std::memory_order_release);
    }
    return EXCEPTION_CONTINUE_EXECUTION;  // a data trace stops after the write: just carry on
}

// Writes all 4 trace slots (from g_addr) into every thread but this one. One thread is paused at a time and
// nothing is allocated while it is paused (it might hold the heap lock).
DWORD WINAPI SetAll(LPVOID) {
    uintptr_t addr[kSlots];
    int used = 0;
    for (int i = 0; i < kSlots; ++i) used += (addr[i] = g_addr[i].load()) != 0;
    const DWORD self = GetCurrentThreadId(), pid = GetCurrentProcessId();
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (snap == INVALID_HANDLE_VALUE) return 0;
    THREADENTRY32 te{sizeof te};
    int done = 0, failed = 0;
    for (BOOL ok = Thread32First(snap, &te); ok; ok = Thread32Next(snap, &te)) {
        if (te.th32OwnerProcessID != pid || te.th32ThreadID == self) continue;
        HANDLE t = OpenThread(THREAD_GET_CONTEXT | THREAD_SET_CONTEXT | THREAD_SUSPEND_RESUME, FALSE, te.th32ThreadID);
        if (!t) {
            ++failed;
            continue;
        }
        if (SuspendThread(t) != static_cast<DWORD>(-1)) {
            CONTEXT c{};
            c.ContextFlags = CONTEXT_DEBUG_REGISTERS;
            if (GetThreadContext(t, &c)) {
                DWORD64* dr[kSlots] = {&c.Dr0, &c.Dr1, &c.Dr2, &c.Dr3};
                for (int i = 0; i < kSlots; ++i) {
                    c.Dr7 &= ~((0x3ull << (i * 2)) | (0xFull << (16 + i * 4)));  // enable bits, kind, length
                    *dr[i] = addr[i];
                    if (addr[i]) c.Dr7 |= (1ull << (i * 2)) | (0x1ull << (16 + i * 4)) | (0x3ull << (18 + i * 4));  // local, on write, 4 bytes
                }
                if (SetThreadContext(t, &c)) ++done;
                else ++failed;
            } else {
                ++failed;
            }
            ResumeThread(t);
        }
        CloseHandle(t);
    }
    CloseHandle(snap);
    if (used) LOG("trace: %d address(es) traced on %d thread(s) (%d refused)", used, done, failed);
    else LOG("trace: stopped (%d thread(s))", done);
    return 0;
}

void Run() {
    HANDLE t = CreateThread(nullptr, 0, SetAll, nullptr, 0, nullptr);
    if (t) CloseHandle(t);
}

std::string Name(DWORD64 a) {
    char buf[96];
    if (InExe(a)) {
        std::snprintf(buf, sizeof buf, "exe+0x%llX", static_cast<unsigned long long>(a - g_exeBase));
        return buf;
    }
    HMODULE m = nullptr;
    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCWSTR>(a), &m) && m) {
        wchar_t path[MAX_PATH];
        GetModuleFileNameW(m, path, MAX_PATH);
        const wchar_t* file = wcsrchr(path, L'\\');
        std::snprintf(buf, sizeof buf, "%ls+0x%llX", file ? file + 1 : path,
                      static_cast<unsigned long long>(a - reinterpret_cast<DWORD64>(m)));
        return buf;
    }
    std::snprintf(buf, sizeof buf, "%llX", static_cast<unsigned long long>(a));
    return buf;
}

}  // namespace

bool Arm(int slot, uintptr_t addr) {
    if (slot < 0 || slot >= kSlots || (addr & 3)) return false;
    if (!g_exeBase) {
        g_exeBase = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
        auto* dos = reinterpret_cast<IMAGE_DOS_HEADER*>(g_exeBase);
        auto* nt = reinterpret_cast<IMAGE_NT_HEADERS*>(g_exeBase + dos->e_lfanew);
        g_exeEnd = g_exeBase + nt->OptionalHeader.SizeOfImage;
    }
    if (!g_veh) g_veh = AddVectoredExceptionHandler(1, Handler);
    if (!g_veh) return false;
    g_addr[slot] = addr;
    Run();
    return true;
}

void Refresh() {
    for (int i = 0; i < kSlots; ++i)
        if (g_addr[i].load()) {
            Run();
            return;
        }
}

void Disarm() {
    bool any = false;
    for (int i = 0; i < kSlots; ++i) any |= g_addr[i].exchange(0) != 0;
    if (any) Run();
}

uintptr_t Armed(int slot) { return slot >= 0 && slot < kSlots ? g_addr[slot].load() : 0; }

std::vector<Hit> TakeHits() {
    RawHit copy[kMaxHits];
    int n = 0;
    while (g_lock.test_and_set(std::memory_order_acquire)) {
    }
    n = g_hitCount;
    for (int i = 0; i < n; ++i) copy[i] = g_hits[i];
    g_hitCount = 0;
    g_lock.clear(std::memory_order_release);

    std::vector<Hit> out;
    static const char* kRegNames[12] = {"rax", "rbx", "rcx", "rdx", "rsi", "rdi", "rbp", "r8", "r9", "r12", "r13", "r14"};
    for (int i = 0; i < n; ++i) {
        Hit h{copy[i].slot, copy[i].value, copy[i].thread, {}, {}};
        for (int f = 0; f < copy[i].frames; ++f) h.frames.push_back(Name(copy[i].rip[f]));
        h.frames.push_back("| on the stack:");
        for (int f = 0; f < copy[i].scanned; ++f) h.frames.push_back(Name(copy[i].scan[f]));
        char buf[64];
        for (int r = 0; r < 12; ++r) {
            std::snprintf(buf, sizeof buf, "%s=%llX ", kRegNames[r], static_cast<unsigned long long>(copy[i].reg[r]));
            h.regs += buf;
        }
        out.push_back(std::move(h));
    }
    return out;
}

}  // namespace valuetrace
