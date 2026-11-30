// Stand-in "game" for testing Survival.asi without AC Odyssey.
// Usage: TestHost.exe <folder with Survival.asi> <seconds> <screenshot.bmp> [saves]
// Opens a 1280x720 D3D11 window (without stealing focus), loads the plugin like the ASI
// loader would, renders a plain background, then saves the last frame.
// With "saves": loads the fake uplay_r1_loader64.dll first and plays a save/load scenario,
// saving <screenshot>_before.bmp (before any load), _menu.bmp (after a main-menu scan of
// all saves, must still be hidden) and _loaded.bmp (after loading slot 12), then presses
// the eat/drink keys against a stand-in bag and saves _eat.bmp, then a stray meditation
// end (ignored) and a 4 s meditation, saving _meditate.bmp, then a player death (sent twice,
// like the game) that must restore slot 5's meters, saving _death.bmp; then a menu (meters pause)
// hub open/close (_menuclosed.bmp: bars visible), quitting to title (_title.bmp: hidden) and F7
// (_f7.bmp: visible again), then Esc + a pause page alive for 2 s (meters pause, object log reports it),
// then a shop: H buys a meal, J a drink (_shop.bmp). Run >= 32 s.
#include <windows.h>
#include <d3d11.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

// ---- Stand-in bag and keyboard, found by the plugin through these exports ----
struct FakeItem {
    unsigned long long id;
    int count;
};
static FakeItem g_bag[] = {
    {0x000001836BED9290ull, 2},    // Bread
    {0x000001836BED9298ull, 1},    // Red Apple
    {0x000001836BED92C0ull, 1},    // Honey Bottle
    {0x000001836BED9278ull, 1},    // Rotten Meat
    {0x0000001BFDB9F655ull, 500},  // Drachmae (not food; the shop pays with it)
    {0x000001506FB5C135ull, 10},   // Soft Leather (hunting: more of it arrives at 14 s in "health")
    {0x000001836BEE04C4ull, 0},    // Animal Meat (the hunting meat goes here)
};
static volatile int g_keyHeld = 0;
extern "C" __declspec(dllexport) int SurvivalTest_InventorySnapshot(unsigned long long* ids, int* counts, int max) {
    int n = 0;
    for (const FakeItem& it : g_bag)
        if (it.count > 0 && n < max) ids[n] = it.id, counts[n] = it.count, ++n;
    return n;
}
extern "C" __declspec(dllexport) int SurvivalTest_InventoryRemove(unsigned long long id, int amount) {
    for (FakeItem& it : g_bag)
        if (it.id == id && it.count >= amount) {
            it.count -= amount;
            fwprintf(stdout, L"[host] bag: removed %d x %016llX, %d left\n", amount, id, it.count);
            fflush(stdout);
            return 1;
        }
    return 0;
}
extern "C" __declspec(dllexport) int SurvivalTest_InventoryAdd(unsigned long long id, int amount) {
    for (FakeItem& it : g_bag)
        if (it.id == id) {
            it.count += amount;
            fwprintf(stdout, L"[host] bag: added %d x %016llX, now %d\n", amount, id, it.count);
            fflush(stdout);
            return 1;
        }
    return 0;  // the stand-in bag only holds the items listed above
}
extern "C" __declspec(dllexport) int SurvivalTest_KeyDown(int vk) { return g_keyHeld == vk; }

// ---- Stand-in player: player data -> handle at +0x1A50 -> character holding a local matrix (near 0,0)
// and a world matrix. The plugin must pick the world one and log the fast-travel distance.
alignas(16) static unsigned char g_playerDataObj[0x2000];
alignas(16) static unsigned char g_character[0x1000];  // +0xEEF: in-water flag
alignas(16) static float g_timeScaleBlock[16] = {1.0f, 1.0f, 0, 0, 1.0f};  // +0x10 = the character's time scale
struct FakeHandle {
    void* object;
    uint32_t flags;  // bit 31 = valid, like the game's
    uint32_t pad;
};
static FakeHandle g_playerHandle = {g_character, 0x80000000u, 0};
static uintptr_t g_playerData = 0;  // stands in for the pointer at exe+0x5B01C48 (0 = no game loaded)
extern "C" __declspec(dllexport) uintptr_t* SurvivalTest_PlayerData() { return &g_playerData; }
extern "C" __declspec(dllexport) int SurvivalTest_PlayerLevel() { return 9; }  // like the tester's character
static void SetMatrix(size_t off, float x, float y, float z) {
    float m[16] = {0, 1, 0, 0, -1, 0, 0, 0, 0, 0, 1, 0, x, y, z, 1};  // turned 90 degrees, at x,y,z
    memcpy(g_character + off, m, sizeof m);
}
// Stand-in health components: current at +0x130, max at +0x134 (like the game's). The plugin hooks
// SurvivalTest_SetHealth and asks SurvivalTest_HealthOwner whose it is.
alignas(16) static unsigned char g_playerHealth[0x140];
alignas(16) static unsigned char g_npcHealth[0x140];
alignas(16) static unsigned char g_npcCharacter[0x100];
static int& HpNow(uintptr_t h) { return *reinterpret_cast<int*>(h + 0x130); }
static int& HpMax(uintptr_t h) { return *reinterpret_cast<int*>(h + 0x134); }
extern "C" __declspec(dllexport) __declspec(noinline) uintptr_t SurvivalTest_SetHealth(uintptr_t h, int value) {
    HpNow(h) = value;
    return 0;
}
extern "C" __declspec(dllexport) __declspec(noinline) uintptr_t SurvivalTest_HealthOwner(uintptr_t h) {
    return h == reinterpret_cast<uintptr_t>(g_playerHealth) ? reinterpret_cast<uintptr_t>(g_character)
                                                             : reinterpret_cast<uintptr_t>(g_npcCharacter);
}
extern "C" __declspec(dllexport) __declspec(noinline) int SurvivalTest_HealthMax(uintptr_t h) { return HpMax(h); }
using SetHealthPtr = uintptr_t (*)(uintptr_t, int);
static volatile SetHealthPtr g_setHealth = &SurvivalTest_SetHealth;  // called through a pointer, like the game
// The game's out-of-combat regeneration, every 0.5 s: +100 up to the maximum. An NPC regenerates too.
static void FakeRegen(double t) {
    static double last = 0, lastPrint = 0;
    if (!g_playerData || t - last < 0.5) return;
    last = t;
    const auto ph = reinterpret_cast<uintptr_t>(g_playerHealth), nh = reinterpret_cast<uintptr_t>(g_npcHealth);
    g_setHealth(ph, HpNow(ph) + 100 < HpMax(ph) ? HpNow(ph) + 100 : HpMax(ph));
    g_setHealth(nh, HpNow(nh) + 100 < HpMax(nh) ? HpNow(nh) + 100 : HpMax(nh));
    if (t - lastPrint >= 1.0) {
        lastPrint = t;
        fwprintf(stdout, L"[host] t=%.1f health: player %d/%d, npc %d/%d, time scale %.2f\n", t, HpNow(ph), HpMax(ph), HpNow(nh),
                 HpMax(nh), g_timeScaleBlock[4]);
        fflush(stdout);
    }
}

static void SetupFakePlayer() {
    *reinterpret_cast<void**>(g_character + 0x1E8) = g_timeScaleBlock;
    HpNow(reinterpret_cast<uintptr_t>(g_playerHealth)) = 3000;
    HpMax(reinterpret_cast<uintptr_t>(g_playerHealth)) = 4000;
    HpNow(reinterpret_cast<uintptr_t>(g_npcHealth)) = 100;
    HpMax(reinterpret_cast<uintptr_t>(g_npcHealth)) = 800;
    *reinterpret_cast<void**>(g_playerDataObj + 0x1A50) = &g_playerHandle;
    SetMatrix(0x30, 0.0f, 0.0f, 0.9f);           // local: at the origin, ignored
    SetMatrix(0x90, 1200.0f, -3400.0f, 25.0f);   // world
    g_playerData = reinterpret_cast<uintptr_t>(g_playerDataObj);
}
// Stand-in meditation event constructors (distinct bodies so the linker can't merge them).
extern "C" __declspec(dllexport) __declspec(noinline) uintptr_t SurvivalTest_MeditationStartCtor(uintptr_t self) {
    *reinterpret_cast<volatile unsigned*>(self) = 0xC13D76D3;
    return self;
}
extern "C" __declspec(dllexport) __declspec(noinline) uintptr_t SurvivalTest_MeditationEndCtor(uintptr_t self) {
    *reinterpret_cast<volatile unsigned*>(self + 4) = 0xFDA81473;
    return self + 1;
}
extern "C" __declspec(dllexport) __declspec(noinline) uintptr_t SurvivalTest_PlayerDeathCtor(uintptr_t self) {
    *reinterpret_cast<volatile unsigned*>(self + 8) = 0x440CEF8A;
    return self + 2;
}
extern "C" __declspec(dllexport) __declspec(noinline) uintptr_t SurvivalTest_DesyncCtor(uintptr_t self) {
    *reinterpret_cast<volatile unsigned*>(self + 12) = 0x84921CD4;
    return self + 3;
}
// Stand-in for the game's shared event starting routine (the object log hooks it).
extern "C" __declspec(dllexport) __declspec(noinline) uintptr_t SurvivalTest_EventBase(uintptr_t self) {
    *reinterpret_cast<volatile unsigned*>(self + 68) = 1;
    return self;
}
// Menu event stand-ins: distinct bodies (each writes its own offset) so they stay separate functions.
#define STANDIN_CTOR(name, off)                                                                   \
    extern "C" __declspec(dllexport) __declspec(noinline) uintptr_t name(uintptr_t self) { \
        SurvivalTest_EventBase(self);                                                           \
        *reinterpret_cast<volatile unsigned*>(self + (off)) = (off);                            \
        return self + (off);                                                                    \
    }
STANDIN_CTOR(SurvivalTest_MenuEnterCtor, 16)
STANDIN_CTOR(SurvivalTest_MenuExitCtor, 20)
STANDIN_CTOR(SurvivalTest_MainMenuEnteredCtor, 24)
STANDIN_CTOR(SurvivalTest_MainMenuExitedCtor, 28)
STANDIN_CTOR(SurvivalTest_ReturnToTitleCtor, 32)
STANDIN_CTOR(SurvivalTest_PageOpenedCtor, 36)
STANDIN_CTOR(SurvivalTest_PageClosedCtor, 40)
STANDIN_CTOR(SurvivalTest_PauseMenuActivityCtor, 44)
STANDIN_CTOR(SurvivalTest_ExitedUIMenuCtor, 48)
STANDIN_CTOR(SurvivalTest_EscPageCtor, 52)
STANDIN_CTOR(SurvivalTest_EscPageDtor, 56)
STANDIN_CTOR(SurvivalTest_PauseViewModelCtor, 60)
STANDIN_CTOR(SurvivalTest_PauseViewModelDtor, 64)
STANDIN_CTOR(SurvivalTest_ShopEnterCtor, 72)
STANDIN_CTOR(SurvivalTest_ShopExitCtor, 76)
STANDIN_CTOR(SurvivalTest_LoadStartCtor, 80)
STANDIN_CTOR(SurvivalTest_LoadEndCtor, 84)
STANDIN_CTOR(SurvivalTest_FastTravelDoneCtor, 88)
STANDIN_CTOR(SurvivalTest_TeleportDoneCtor, 92)
STANDIN_CTOR(SurvivalTest_PlayerSpawnCtor, 96)
STANDIN_CTOR(SurvivalTest_LoadIconShownCtor, 100)
STANDIN_CTOR(SurvivalTest_LoadIconBlockedCtor, 104)
// Stand-in copies of the two damage spots the plugin changes (effects.cpp), placed in an
// executable section so its code search finds them like in the game.
#pragma section(".survt", read, execute)
__declspec(allocate(".survt")) __declspec(align(16)) static const unsigned char g_fakeDamageCode[] = {
    // warrior & hunter: lea rdx,[rsp+38]; mov rcx,rsi; mov dword ptr [rsp+50], 1.0f
    0x48, 0x8D, 0x54, 0x24, 0x38, 0x48, 0x8B, 0xCE, 0xC7, 0x44, 0x24, 0x50, 0x00, 0x00, 0x80, 0x3F,
    0xCC, 0xCC, 0xCC, 0xCC,
    // assassin damage getter: mov eax,[rcx+194h]; ret
    0x8B, 0x81, 0x94, 0x01, 0x00, 0x00, 0xC3, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC};
// Stand-in "set adrenaline" routine: starts like the game's, then stores min(value, max).
__declspec(allocate(".survt")) __declspec(align(16)) static const unsigned char g_fakeAdrenalineCode[] = {
    0x40, 0x53,                                // push rbx
    0x48, 0x83, 0xEC, 0x20,                    // sub rsp,20h
    0x45, 0x0F, 0xB6, 0xC8,                    // movzx r9d,r8b
    0x48, 0x8B, 0xD9,                          // mov rbx,rcx
    0x39, 0x91, 0xA8, 0x02, 0x00, 0x00,        // cmp [rcx+2A8h],edx
    0x74, 0x11,                                // je done
    0x8B, 0x81, 0xAC, 0x02, 0x00, 0x00,        // mov eax,[rcx+2ACh]
    0x3B, 0xD0,                                // cmp edx,eax
    0x0F, 0x47, 0xD0,                          // cmova edx,eax
    0x89, 0x91, 0xA8, 0x02, 0x00, 0x00,        // mov [rcx+2A8h],edx
    0x48, 0x83, 0xC4, 0x20,                    // done: add rsp,20h
    0x5B,                                      // pop rbx
    0xC3,                                      // ret
    0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC};
static unsigned char g_fakeAdrOwner[0x300] = {};
// Adds `gain` adrenaline through the stand-in routine (hooked by the plugin) and prints the result.
static void FakeAdrenalineGain(unsigned gain, double t) {
    auto* now = reinterpret_cast<unsigned*>(g_fakeAdrOwner + 0x2A8);
    *reinterpret_cast<unsigned*>(g_fakeAdrOwner + 0x2AC) = 100000;
    const unsigned before = *now;
    using Fn = uintptr_t (*)(uintptr_t, unsigned, unsigned char);
    reinterpret_cast<Fn>(const_cast<unsigned char*>(g_fakeAdrenalineCode))(reinterpret_cast<uintptr_t>(g_fakeAdrOwner), before + gain, 0);
    fwprintf(stdout, L"[host] t=%.1f adrenaline: gain %u asked, %u kept (%u -> %u)\n", t, gain, *now - before, before, *now);
    fflush(stdout);
}
static float FakeWarriorFactor() {
    float f;
    memcpy(&f, (const void*)(g_fakeDamageCode + 12), sizeof f);
    return f;
}
static int FakeAssassinDamage() {
    static unsigned char stats[0x200] = {};
    *reinterpret_cast<int*>(stats + 0x194) = 100;  // the stat is 100
    using Fn = int (*)(uintptr_t);
    return reinterpret_cast<Fn>(const_cast<unsigned char*>(g_fakeDamageCode + 20))(reinterpret_cast<uintptr_t>(stats));
}
using MedCtor = uintptr_t (*)(uintptr_t);
static volatile MedCtor g_menuEnter = &SurvivalTest_MenuEnterCtor;
static volatile MedCtor g_menuExit = &SurvivalTest_MenuExitCtor;
static volatile MedCtor g_mainMenu = &SurvivalTest_MainMenuEnteredCtor;
static volatile MedCtor g_mainMenuExit = &SurvivalTest_MainMenuExitedCtor;
static volatile MedCtor g_pausePage = &SurvivalTest_EscPageCtor;
static volatile MedCtor g_pausePageGone = &SurvivalTest_EscPageDtor;
static volatile MedCtor g_shopEnter = &SurvivalTest_ShopEnterCtor;
static volatile MedCtor g_shopExit = &SurvivalTest_ShopExitCtor;
static volatile MedCtor g_loadStart = &SurvivalTest_LoadStartCtor;
static volatile MedCtor g_loadEnd = &SurvivalTest_LoadEndCtor;
static volatile MedCtor g_toTitle = &SurvivalTest_ReturnToTitleCtor;
static volatile MedCtor g_death = &SurvivalTest_PlayerDeathCtor;
static volatile MedCtor g_desync = &SurvivalTest_DesyncCtor;
static volatile MedCtor g_medStart = &SurvivalTest_MeditationStartCtor;  // called through a pointer, like the game
static volatile MedCtor g_medEnd = &SurvivalTest_MeditationEndCtor;
static unsigned char g_eventObj[256];  // stand-in event objects write up to offset 76

static LRESULT CALLBACK Proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_DESTROY) PostQuitMessage(0);
    return DefWindowProcW(h, m, w, l);
}

static ID3D11Device* dev;
static ID3D11DeviceContext* ctx;
static ID3D11Texture2D* back;
static int W = 1280, H = 720;  // SURVIVAL_TEST_SIZE=<w>x<h> changes it (pictures for the mod page)

static bool Capture(const std::wstring& path) {
    D3D11_TEXTURE2D_DESC td{};
    back->GetDesc(&td);
    td.Usage = D3D11_USAGE_STAGING;
    td.BindFlags = 0;
    td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ID3D11Texture2D* staging = nullptr;
    dev->CreateTexture2D(&td, nullptr, &staging);
    ctx->CopyResource(staging, back);
    D3D11_MAPPED_SUBRESOURCE map{};
    std::vector<unsigned char> px(W * H * 4);
    if (FAILED(ctx->Map(staging, 0, D3D11_MAP_READ, 0, &map))) return false;
    for (int y = 0; y < H; ++y) {
        auto* src = static_cast<unsigned char*>(map.pData) + y * map.RowPitch;
        for (int x = 0; x < W; ++x) {  // RGBA -> BGRA
            px[(y * W + x) * 4 + 0] = src[x * 4 + 2];
            px[(y * W + x) * 4 + 1] = src[x * 4 + 1];
            px[(y * W + x) * 4 + 2] = src[x * 4 + 0];
            px[(y * W + x) * 4 + 3] = 255;
        }
    }
    ctx->Unmap(staging, 0);
    staging->Release();
    FILE* f = nullptr;
    if (_wfopen_s(&f, path.c_str(), L"wb") || !f) return false;
    BITMAPFILEHEADER fh{};
    BITMAPINFOHEADER ih{};
    ih.biSize = sizeof(ih);
    ih.biWidth = W;
    ih.biHeight = -H;
    ih.biPlanes = 1;
    ih.biBitCount = 32;
    fh.bfType = 0x4D42;
    fh.bfOffBits = sizeof(fh) + sizeof(ih);
    fh.bfSize = fh.bfOffBits + static_cast<DWORD>(px.size());
    fwrite(&fh, sizeof(fh), 1, f);
    fwrite(&ih, sizeof(ih), 1, f);
    fwrite(px.data(), 1, px.size(), f);
    fclose(f);
    return true;
}

using OpenFn = int (*)(unsigned, unsigned, unsigned*, void*);
using ReadFn = int (*)(unsigned, unsigned, unsigned, char**, unsigned*, void*);
using WriteFn = int (*)(unsigned, unsigned, char**, void*);
using CloseFn = int (*)(unsigned);
using SetNameFn = int (*)(unsigned, const char*);
static OpenFn uOpen;
static ReadFn uRead;
static WriteFn uWrite;
static CloseFn uClose;
static SetNameFn uSetName;

static void FakeSave(unsigned slot, unsigned bytes, const char* name) {
    unsigned h = 0;
    uOpen(slot, 1, &h, nullptr);
    uSetName(h, name);
    for (unsigned done = 0; done < bytes; done += 65536) uWrite(h, bytes - done < 65536 ? bytes - done : 65536, nullptr, nullptr);
    uClose(h);
}
static void FakeLoad(unsigned slot, unsigned bytes) {
    unsigned h = 0;  // slot 12 is async in the fake: h is filled by the first Read
    uOpen(slot, 0, &h, nullptr);
    unsigned got = 0;
    for (unsigned done = 0; done < bytes; done += 131072) uRead(h, 131072, done, nullptr, &got, nullptr);
    uClose(h);
}

// Prints where a crash happened (module + offset) so stand-in test failures can be located.
static LONG WINAPI CrashReport(EXCEPTION_POINTERS* ep) {
    const auto addr = reinterpret_cast<uintptr_t>(ep->ExceptionRecord->ExceptionAddress);
    HMODULE mod = nullptr;
    wchar_t name[MAX_PATH] = L"?";
    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCWSTR>(addr), &mod))
        GetModuleFileNameW(mod, name, MAX_PATH);
    fwprintf(stdout, L"[host] CRASH 0x%08lX at %s+0x%llX (reading/writing 0x%llX)\n", ep->ExceptionRecord->ExceptionCode, name,
             static_cast<unsigned long long>(addr - reinterpret_cast<uintptr_t>(mod)),
             ep->ExceptionRecord->NumberParameters > 1 ? static_cast<unsigned long long>(ep->ExceptionRecord->ExceptionInformation[1]) : 0ull);
    fflush(stdout);
    return EXCEPTION_EXECUTE_HANDLER;
}

int wmain(int argc, wchar_t** argv) {
    SetUnhandledExceptionFilter(CrashReport);
    if (argc < 4) {
        fwprintf(stderr, L"usage: TestHost <plugin dir> <seconds> <out.bmp> [saves]\n");
        return 2;
    }
    const std::wstring dir = argv[1];
    const double seconds = _wtof(argv[2]);
    const std::wstring shot = argv[3];
    const bool scenario = argc > 4 && std::wstring(argv[4]) == L"saves";
    // "health": a stand-in player whose Food runs out (use an ini with tiny FoodHours); F8 eats at 30 s.
    const bool healthTest = argc > 4 && std::wstring(argv[4]) == L"health";
    // "pictures": HUD bars at 4 s (_bars.bmp), then a shop with our tiles at 6 s (_shop.bmp). Run twice with
    // SURVIVAL_TEST_BG=black and =white; scripts/make-pictures.py turns the pair into transparent PNGs.
    const bool pictures = argc > 4 && std::wstring(argv[4]) == L"pictures";
    wchar_t env[64] = {};
    if (GetEnvironmentVariableW(L"SURVIVAL_TEST_SIZE", env, 64)) swscanf_s(env, L"%dx%d", &W, &H);
    float bg[4] = {0.35f, 0.22f, 0.15f, 1.0f};
    if (GetEnvironmentVariableW(L"SURVIVAL_TEST_BG", env, 64)) {
        const float v = std::wstring(env) == L"white" ? 1.0f : 0.0f;
        bg[0] = bg[1] = bg[2] = v;
    }

    if (scenario) {
        wchar_t self[MAX_PATH];
        GetModuleFileNameW(nullptr, self, MAX_PATH);
        std::wstring p = self;
        p = p.substr(0, p.find_last_of(L'\\') + 1) + L"uplay_r1_loader64.dll";
        HMODULE up = LoadLibraryW(p.c_str());
        if (!up) { fwprintf(stderr, L"fake uplay not found\n"); return 1; }
        uOpen = reinterpret_cast<OpenFn>(GetProcAddress(up, "UPLAY_SAVE_Open"));
        uRead = reinterpret_cast<ReadFn>(GetProcAddress(up, "UPLAY_SAVE_Read"));
        uWrite = reinterpret_cast<WriteFn>(GetProcAddress(up, "UPLAY_SAVE_Write"));
        uClose = reinterpret_cast<CloseFn>(GetProcAddress(up, "UPLAY_SAVE_Close"));
        uSetName = reinterpret_cast<SetNameFn>(GetProcAddress(up, "UPLAY_SAVE_SetName"));
    }

    WNDCLASSEXW wc{sizeof(wc)};
    wc.lpfnWndProc = Proc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"SurvivalTestHost";
    RegisterClassExW(&wc);
    RECT r{0, 0, W, H};
    AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, FALSE);
    HWND hwnd = CreateWindowExW(WS_EX_NOACTIVATE, wc.lpszClassName, L"Survival test host", WS_OVERLAPPEDWINDOW, 40, 40,
                                r.right - r.left, r.bottom - r.top, nullptr, nullptr, wc.hInstance, nullptr);
    ShowWindow(hwnd, SW_SHOWNOACTIVATE);

    DXGI_SWAP_CHAIN_DESC sd{};
    sd.BufferCount = 1;
    sd.BufferDesc.Width = W;
    sd.BufferDesc.Height = H;
    sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.OutputWindow = hwnd;
    sd.SampleDesc.Count = 1;
    sd.Windowed = TRUE;
    sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
    IDXGISwapChain* swap = nullptr;
    if (FAILED(D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION,
                                             &sd, &swap, &dev, nullptr, &ctx))) {
        fwprintf(stderr, L"D3D11 init failed\n");
        return 1;
    }
    swap->GetBuffer(0, __uuidof(ID3D11Texture2D), reinterpret_cast<void**>(&back));
    ID3D11RenderTargetView* rtv = nullptr;
    dev->CreateRenderTargetView(back, nullptr, &rtv);

    if (!LoadLibraryW((dir + L"\\Survival.asi").c_str())) {
        fwprintf(stderr, L"LoadLibrary failed (%lu)\n", GetLastError());
        return 1;
    }

    const std::wstring base = shot.substr(0, shot.size() - 4);
    ULONGLONG start = GetTickCount64();
    int step = 0;
    MSG msg;
    while (GetTickCount64() - start < static_cast<ULONGLONG>(seconds * 1000)) {
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
        ctx->OMSetRenderTargets(1, &rtv, nullptr);
        ctx->ClearRenderTargetView(rtv, bg);
        swap->Present(1, 0);
        const double t = (GetTickCount64() - start) / 1000.0;
        FakeRegen(t);
        if (pictures) {
            static int pstep = 0;
            if (!g_playerData && t > 1.0) SetupFakePlayer();
            if (pstep == 0 && t > 4.0) { Capture(base + L"_bars.bmp"); ++pstep; }
            else if (pstep == 1 && t > 4.5) { g_shopEnter(reinterpret_cast<uintptr_t>(g_eventObj)); ++pstep; }
            else if (pstep == 2 && t > 6.0) { Capture(base + L"_shop.bmp"); ++pstep; }
        }
        if (healthTest) {
            static int hstep = 0;
            if (!g_playerData && t > 1.0) {
                SetupFakePlayer();
                // The game's water block (found by its shape): FF x8, two 1.0f at +0x28, 0.6f at +0x34, flag at +0x3F.
                memset(g_character + 0x910, 0xFF, 8);
                const float one = 1.0f, six = 0.6f;
                memcpy(g_character + 0x938, &one, 4);
                memcpy(g_character + 0x93C, &one, 4);
                memcpy(g_character + 0x944, &six, 4);
            }
            // A fast travel: loading starts at 3 s, the player arrives 2.7 km away and moves at 6.5 s.
            if (hstep == 0 && t > 3.0) { g_loadStart(reinterpret_cast<uintptr_t>(g_eventObj)); ++hstep; }
            else if (hstep == 1 && t > 6.0) { SetMatrix(0x90, 2400.0f, -1000.0f, 30.0f); ++hstep; }
            else if (hstep == 2 && t > 8.8) { Capture(base + L"_travel_draining.bmp"); ++hstep; }
            else if (hstep == 3 && t > 11.0) { Capture(base + L"_travel_done.bmp"); ++hstep; }
            else if (hstep == 4 && t > 14.0) { g_bag[5].count += 7; ++hstep; }  // a looted animal: +7 leather
            else if (hstep == 5 && t > 17.0) { g_character[0x94F] = 1; ++hstep; }  // swimming (the game's in-water flag)
            else if (hstep == 6 && t > 20.0) { g_bag[5].count += 3; g_bag[4].count += 40; ++hstep; }  // a chest: leather + drachmae
            else if (hstep == 7 && t > 22.0) { Capture(base + L"_starving.bmp"); ++hstep; }
            // F8 (Food +30) at 30 s; W at 6.5 s; J (drink: a sip on land at 15.5 s, a refill in the water at 18 s).
            g_keyHeld = t > 30.0 && t < 30.4 ? 0x77 : (t > 6.5 && t < 6.8 ? 'W' : 0);
            if ((t > 15.5 && t < 15.8) || (t > 18.0 && t < 18.3)) g_keyHeld = 'J';
        }
        if (scenario) {
            // Report the damage spots whenever they change (the plugin rewrites/hooks them).
            static float lastF = -1;
            static int lastA = -1;
            const float f = FakeWarriorFactor();
            const int as = FakeAssassinDamage();
            if (f != lastF || as != lastA) {
                fwprintf(stdout, L"[host] t=%.1f damage: warrior&hunter factor %.2f, assassin 100 -> %d\n", t, f, as);
                fflush(stdout);
                lastF = f;
                lastA = as;
            }
            if (step == 0 && t > 4.0) { Capture(base + L"_before.bmp"); ++step; }
            else if (step == 1 && t > 4.2) {  // main menu: reads every save at once -> must be ignored
                FakeSave(1, 8198, "profile");
                for (unsigned s = 2; s <= 6; ++s) FakeLoad(s, 500000);
                ++step;
            }
            else if (step == 2 && t > 6.2) { Capture(base + L"_menu.bmp"); ++step; }
            // A real load: one save, inside a loading screen (bars must stay hidden until it ends).
            else if (step == 3 && t > 6.4) { g_loadStart(reinterpret_cast<uintptr_t>(g_eventObj)); FakeLoad(12, 493379); SetupFakePlayer(); ++step; }
            else if (step == 4 && t > 8.4) { Capture(base + L"_loading.bmp"); g_keyHeld = 'W'; ++step; }  // 2 s: too early
            else if (step == 5 && t > 9.6) { g_keyHeld = 0; FakeSave(5, 480077, "Autosave"); FakeAdrenalineGain(1000, t); ++step; }
            // Eat/drink: H, J, H, H, H, H at 1 s intervals, each held for 0.3 s.
            else if (step >= 6 && step < 18) {
                static const int keys[6] = {'H', 'J', 'H', 'H', 'H', 'H'};
                const int press = (step - 6) / 2;
                const double at = 9.0 + press;
                if (step % 2 == 0 && t > at) { g_keyHeld = keys[press]; ++step; }
                else if (step % 2 == 1 && t > at + 0.3) { g_keyHeld = 0; ++step; }
            }
            else if (step == 18 && t > 14.5) { Capture(base + L"_eat.bmp"); FakeAdrenalineGain(1000, t); ++step; }
            else if (step == 19 && t > 14.8) { g_medEnd(reinterpret_cast<uintptr_t>(g_eventObj)); ++step; }   // stray end
            else if (step == 20 && t > 15.0) { g_medStart(reinterpret_cast<uintptr_t>(g_eventObj)); ++step; }
            else if (step == 21 && t > 19.0) { g_medEnd(reinterpret_cast<uintptr_t>(g_eventObj)); ++step; }
            else if (step == 22 && t > 19.5) { Capture(base + L"_meditate.bmp"); g_loadStart(reinterpret_cast<uintptr_t>(g_eventObj)); ++step; }  // fast travel: loading starts...
            else if (step == 23 && t > 20.0) {
                SetMatrix(0x90, 2400.0f, -1000.0f, 30.0f);  // carried about 2683 m
                FakeSave(6, 480000, "AutoSave05");  // ...and the autosave on arrival ends it
                g_death(reinterpret_cast<uintptr_t>(g_eventObj));
                g_death(reinterpret_cast<uintptr_t>(g_eventObj));
                g_desync(reinterpret_cast<uintptr_t>(g_eventObj));
                ++step;
            }
            else if (step == 24 && t > 20.6) { Capture(base + L"_death.bmp"); ++step; }
            // Menu hub (the game's "main menu": map, inventory) open for 2 s, sent twice like the game:
            // meters must pause, then run again and stay visible. Then quit to title (bars hide), then F7.
            else if (step == 25 && t > 21.0) { g_mainMenu(reinterpret_cast<uintptr_t>(g_eventObj)); g_mainMenu(reinterpret_cast<uintptr_t>(g_eventObj)); ++step; }
            else if (step == 26 && t > 23.0) { g_mainMenuExit(reinterpret_cast<uintptr_t>(g_eventObj)); ++step; }
            else if (step == 27 && t > 23.3) { Capture(base + L"_menuclosed.bmp"); ++step; }
            else if (step == 28 && t > 23.5) { g_toTitle(reinterpret_cast<uintptr_t>(g_eventObj)); ++step; }
            else if (step == 29 && t > 24.0) { Capture(base + L"_title.bmp"); ++step; }
            else if (step == 30 && t > 24.2) { g_keyHeld = VK_F7; ++step; }
            else if (step == 31 && t > 24.4) { g_keyHeld = 0; ++step; }
            else if (step == 32 && t > 24.8) { Capture(base + L"_f7.bmp"); ++step; }
            // Esc (object log mark) then the pause page built, destroyed 2 s later: meters must not drain in
            // between, and the object log must report the page's constructor.
            else if (step == 33 && t > 24.9) { g_keyHeld = VK_ESCAPE; ++step; }
            else if (step == 34 && t > 25.0) { g_keyHeld = 0; g_pausePage(reinterpret_cast<uintptr_t>(g_eventObj)); ++step; }
            else if (step == 35 && t > 27.0) { Capture(base + L"_esc.bmp"); g_pausePageGone(reinterpret_cast<uintptr_t>(g_eventObj)); ++step; }
            // Shop: H buys a Bread (500 -> 480 drachmae), J a Honey Bottle (480 -> 465); then the shop closes.
            else if (step == 36 && t > 28.5) { g_shopEnter(reinterpret_cast<uintptr_t>(g_eventObj)); ++step; }
            else if (step == 37 && t > 28.8) { g_keyHeld = 'H'; ++step; }
            else if (step == 38 && t > 29.1) { g_keyHeld = 0; ++step; }
            else if (step == 39 && t > 29.8) { g_keyHeld = 'J'; ++step; }
            else if (step == 40 && t > 30.1) { g_keyHeld = 0; ++step; }
            else if (step == 41 && t > 30.8) { g_shopExit(reinterpret_cast<uintptr_t>(g_eventObj)); ++step; }
            else if (step == 42 && t > 31.0) { Capture(base + L"_shop.bmp"); ++step; }
            // Pack: F6 opens it; Insert stores the Bread stack from the bag; Right drinks a sip from the
            // water skin (row 0); Down selects Bread; Left moves one Bread back to the bag; Delete drops one.
            // Then a shop: J fills the water skin (5 drachmae) instead of buying a drink; H eats from the pack.
            else if (step >= 43 && step < 59) {
                static const int keys[8] = {VK_F6, VK_INSERT, VK_RIGHT, VK_DOWN, VK_LEFT, VK_DELETE, VK_INSERT, 'H'};
                const int press = (step - 43) / 2;
                const double at = 31.5 + press * 0.8;
                if (step % 2 == 0 && t > at) { g_keyHeld = keys[press]; ++step; }
                else if (step % 2 == 1 && t > at + 0.3) { g_keyHeld = 0; ++step; }
            }
            else if (step == 59 && t > 38.2) { Capture(base + L"_pack.bmp"); ++step; }
            else if (step == 60 && t > 38.4) { g_shopEnter(reinterpret_cast<uintptr_t>(g_eventObj)); ++step; }
            else if (step == 61 && t > 38.6) { g_keyHeld = 'J'; ++step; }
            else if (step == 62 && t > 38.9) { g_keyHeld = 0; ++step; }
            else if (step == 63 && t > 39.4) { g_keyHeld = 'H'; ++step; }   // stock 1 (test ini): sold out
            else if (step == 64 && t > 39.7) { g_keyHeld = 0; ++step; }
            else if (step == 65 && t > 40.2) { g_shopExit(reinterpret_cast<uintptr_t>(g_eventObj)); ++step; }
            else if (step == 66 && t > 40.5) { Capture(base + L"_pack2.bmp"); ++step; }
            // Insert stores the Honey Bottle bought earlier; save to slot 5; load slot 12 (no pack stored:
            // empty) then slot 5 again (pack must come back with the Honey Bottle).
            else if (step == 67 && t > 40.7) { g_keyHeld = VK_INSERT; ++step; }
            else if (step == 68 && t > 41.0) { g_keyHeld = 0; ++step; }
            else if (step == 69 && t > 41.7) { FakeSave(5, 480077, "Autosave"); ++step; }
            else if (step == 70 && t > 42.0) { FakeLoad(12, 493379); ++step; }
            else if (step == 71 && t > 44.1) { FakeLoad(5, 480077); ++step; }
        }
    }
    bool saved = Capture(shot);
    fwprintf(stdout, L"rendered %.1fs, screenshot %s\n", seconds, saved ? L"saved" : L"FAILED");
    fflush(stdout);
    DestroyWindow(hwnd);
    ExitProcess(saved ? 0 : 1);
}
