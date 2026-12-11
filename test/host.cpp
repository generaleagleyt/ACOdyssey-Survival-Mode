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

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include <Xinput.h>

#define MODMENU_NO_HELPERS
#include "../include/ModMenuAPI.h"
#if __has_include("../../ACO Mod Kit/src/camrecords_data.h")
#include "../../ACO Mod Kit/src/camrecords_data.h"  // the "cameramod" scenario plants a camera mod's numbers
#define HAVE_CAMERA_RECORDS 1
#endif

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
    {0x000001506FB5C135ull, 10},   // Soft Leather (hunting: more of it arrives at 16 s in "health")
    {0x000001836BEE04C4ull, 0},    // Animal Meat (the hunting meat goes here)
    {0x00000167ACE055A9ull, 1},    // Torch ("torch" scenario)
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
// The stand-in camera data class (Third Person Camera Editor): its objects start with this address, like the game's vtable.
static const unsigned char g_fakeCameraVtable[64] = {1};
extern "C" __declspec(dllexport) uintptr_t SurvivalTest_CameraVtable() { return reinterpret_cast<uintptr_t>(g_fakeCameraVtable); }
// The game's settings object (Third Person Camera Editor's field of view): FOVScale float at +0x344 (the game's slider, 1.15 here),
// AutoFOV byte at +0x396 (as the game's ini loader writes them, reference 6b).
alignas(16) static unsigned char g_fakeGameSettings[0x400] = {};
constexpr size_t kFakeFovScale = 0x344, kFakeAutoFov = 0x396;
extern "C" __declspec(dllexport) void* SurvivalTest_GameSettings() { return g_fakeGameSettings; }
static float FakeFovScale() { float f; memcpy(&f, g_fakeGameSettings + kFakeFovScale, 4); return f; }
static void SetFakeFovScale(float f) { memcpy(g_fakeGameSettings + kFakeFovScale, &f, 4); }
// SURVIVAL_TEST_VTABLE_HOOK=1: the overlay hooks Present through the swap chain's method table (its fallback when
// another program has patched Present so that MinHook can't hook it in place).
extern "C" __declspec(dllexport) int SurvivalTest_OverlayVtableOnly() {
    wchar_t v[8] = {};
    return GetEnvironmentVariableW(L"SURVIVAL_TEST_VTABLE_HOOK", v, 8) && v[0] == L'1';
}
// The stand-in gamepad (button bits as in include/PadButtons.h), seen through XInput slot 0.
static volatile unsigned g_padHeld = 0;
extern "C" __declspec(dllexport) unsigned SurvivalTest_PadButtons() { return g_padHeld; }

// ---- Stand-in player: player data -> handle at +0x1A50 -> character holding a local matrix (near 0,0)
// and a world matrix. The plugin must pick the world one and log the fast-travel distance.
alignas(16) static unsigned char g_playerDataObj[0x2000];
alignas(16) static unsigned char g_character[0x4000];
// The game keeps "in water" in the character's FireComponent: two FireParticles (0x4F0 and 0x860 after it), each with
// a water block at +0xF0 (FF x8, two 1.0f at +0x28, 0.6f at +0x34, flag at +0x3F). The game's FireComponent moves
// with the size of the part of the character before it; here it is past 0x2000, where Survival 0.3.0 stopped looking
// (its waterskin then never refilled).
constexpr size_t kFakeFireAt = 0x2400, kFakeParticleLow = kFakeFireAt + 0x4F0, kFakeParticleHigh = kFakeFireAt + 0x860;
constexpr size_t kFakeFlagLow = kFakeParticleLow + 0xF0 + 0x3F, kFakeFlagHigh = kFakeParticleHigh + 0xF0 + 0x3F;
static uintptr_t g_fakeFireVtable[16], g_fakeParticleVtable[16];
extern "C" __declspec(dllexport) void SurvivalTest_FireClasses(uintptr_t* component, uintptr_t* particle) {
    *component = reinterpret_cast<uintptr_t>(g_fakeFireVtable);
    *particle = reinterpret_cast<uintptr_t>(g_fakeParticleVtable);
}
static void PlantFakeFire() {
    const uintptr_t ch = reinterpret_cast<uintptr_t>(g_character), fire = ch + kFakeFireAt;
    *reinterpret_cast<uintptr_t*>(fire) = reinterpret_cast<uintptr_t>(g_fakeFireVtable);
    *reinterpret_cast<uintptr_t*>(fire + 0x10) = ch;
    const float one = 1.0f, six = 0.6f;
    for (size_t p : {kFakeParticleLow, kFakeParticleHigh}) {
        unsigned char* q = g_character + p;
        *reinterpret_cast<uintptr_t*>(q) = reinterpret_cast<uintptr_t>(g_fakeParticleVtable);
        *reinterpret_cast<uintptr_t*>(q + 0x38) = fire;
        memset(q + 0xF0, 0xFF, 8);
        memcpy(q + 0xF0 + 0x28, &one, 4);
        memcpy(q + 0xF0 + 0x2C, &one, 4);
        memcpy(q + 0xF0 + 0x34, &six, 4);
    }
}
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
static bool g_walkFrozen = false;  // the stand-in world ignores W (as the game does on a loading screen)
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
STANDIN_CTOR(SurvivalTest_WorldTransitionEndCtor, 108)
// Stand-in copies of the two damage spots the plugin changes (effects.cpp), placed in an
// executable section so its code search finds them like in the game.
#pragma section(".survt", read, execute)
__declspec(allocate(".survt")) __declspec(align(16)) static const unsigned char g_fakeDamageCode[] = {
    // warrior & hunter: lea rdx,[rsp+38]; mov rcx,rsi; mov dword ptr [rsp+50], 1.0f
    0x48, 0x8D, 0x54, 0x24, 0x38, 0x48, 0x8B, 0xCE, 0xC7, 0x44, 0x24, 0x50, 0x00, 0x00, 0x80, 0x3F,
    0xCC, 0xCC, 0xCC, 0xCC,
    // assassin damage getter: mov eax,[rcx+194h]; ret
    0x8B, 0x81, 0x94, 0x01, 0x00, 0x00, 0xC3, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC};
// Stand-in "is this character in a dialogue?" routine (the game's exe+0x21E3AB0, same bytes, found by the kit's
// gamestates by them): its state lookup here returns the character itself, its state test reads the byte at
// character +0x3000 (1 = in a dialogue). The health scenario sets it from 11.5 to 12.5 s.
constexpr size_t kFakeTalking = 0x3000;
__declspec(allocate(".survt")) __declspec(align(16)) static const unsigned char g_fakeInDialogue[64] = {
    0x48, 0x83, 0xEC, 0x28, 0x48, 0x8B, 0xCA, 0xE8, 0x24, 0x00, 0x00, 0x00,        // sub rsp,28h; mov rcx,rdx; call +48
    0x48, 0x85, 0xC0, 0x74, 0x18, 0xBA, 0x4C, 0x00, 0x00, 0x00, 0x48, 0x8B, 0xC8,  // test; jz +41; mov edx,4Ch; mov rcx,rax
    0xE8, 0x1A, 0x00, 0x00, 0x00, 0x84, 0xC0, 0x74, 0x07, 0xB0, 0x01, 0x48, 0x83, 0xC4, 0x28, 0xC3,  // call +56 ... ret 1
    0x32, 0xC0, 0x48, 0x83, 0xC4, 0x28, 0xC3,                                      // ret 0
    0x48, 0x8B, 0xC1, 0xC3, 0xCC, 0xCC, 0xCC, 0xCC,                                // +48: mov rax,rcx; ret
    0x0F, 0xB6, 0x81, 0x00, 0x30, 0x00, 0x00, 0xC3};                               // +56: movzx eax,byte [rcx+3000h]; ret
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
static volatile MedCtor g_controlsBack = &SurvivalTest_WorldTransitionEndCtor;
static volatile MedCtor g_toTitle = &SurvivalTest_ReturnToTitleCtor;
static volatile MedCtor g_death = &SurvivalTest_PlayerDeathCtor;
static volatile MedCtor g_desync = &SurvivalTest_DesyncCtor;
static volatile MedCtor g_medStart = &SurvivalTest_MeditationStartCtor;  // called through a pointer, like the game
static volatile MedCtor g_medEnd = &SurvivalTest_MeditationEndCtor;
static unsigned char g_eventObj[256];  // stand-in event objects write up to offset 76

// The game's "is fast travel locked?" check (the plugin hooks it): never locked here.
extern "C" __declspec(dllexport) __declspec(noinline) bool SurvivalTest_IsFastTravelLocked(void* manager) {
    return manager == nullptr;  // (never null in practice; keeps the function from being folded)
}
using LockedFn = bool (*)(void*);
static volatile LockedFn g_isLocked = &SurvivalTest_IsFastTravelLocked;

// ---- Stand-in torches ("torch" scenario): the player's T, and a torch object's let-go / picked-up / deleted.
// The plugin hooks these like the game's ToggleTorch and TorchComponent methods (see src/torches.h).
static int g_torchInHand = 0;  // the stand-in "torch object" the player holds (0 = none)
extern "C" __declspec(dllexport) __declspec(noinline) uint64_t SurvivalTest_TorchToggle(uintptr_t self, uintptr_t comp, uint64_t takeOut) {
    if (self == 1 && comp == 1) return 2;  // never: keeps the body distinct
    if (takeOut & 0xFF) g_torchInHand = 1;
    return 1;
}
extern "C" __declspec(dllexport) __declspec(noinline) void SurvivalTest_TorchLetGo(uintptr_t torch, uintptr_t character) {
    g_torchInHand = static_cast<int>(torch == character);  // (never true)
}
extern "C" __declspec(dllexport) __declspec(noinline) void SurvivalTest_TorchPickedUp(uintptr_t torch, uintptr_t character) {
    g_torchInHand = static_cast<int>(torch != character);
}
extern "C" __declspec(dllexport) __declspec(noinline) void SurvivalTest_TorchDeleted(uintptr_t torch) {
    if (torch == 1) g_torchInHand = 3;  // never
}
using ToggleFn = uint64_t (*)(uintptr_t, uintptr_t, uint64_t);
using LetGoFn = void (*)(uintptr_t, uintptr_t);
using DeletedFn = void (*)(uintptr_t);
static volatile ToggleFn g_toggle = &SurvivalTest_TorchToggle;  // called through pointers, like the game
static volatile LetGoFn g_letGo = &SurvivalTest_TorchLetGo;
static volatile LetGoFn g_pickedUp = &SurvivalTest_TorchPickedUp;
static volatile DeletedFn g_deleted = &SurvivalTest_TorchDeleted;
static int TorchCount() {
    for (const FakeItem& it : g_bag)
        if (it.id == 0x00000167ACE055A9ull) return it.count;
    return -1;
}
// "menu" scenario: which settings-menu page to show (0 = leave it to the menu).
static int g_menuPage = 0;
constexpr int kMenuPages = 16;  // pictures taken: Survival Mode's 15 pages and the Mod Menu's own
extern "C" __declspec(dllexport) int SurvivalTest_MenuPage() { return g_menuPage; }
// "menu" scenario, the menu open during play: 1 = the editing view, 2 = the full view, 0 = leave it to the menu.
static int g_menuView = 0;
extern "C" __declspec(dllexport) int SurvivalTest_MenuView() { return g_menuView; }

// ---- Stand-in raw input: the "game" reads keyboard and mouse events through GetRawInputData like ACO; the plugins'
// hooks (the kit's input module) ask here for the event behind this fake handle, then edit it as they would the game's.
static const HRAWINPUT kFakeRawHandle = reinterpret_cast<HRAWINPUT>(static_cast<uintptr_t>(0x7E570001));
static RAWINPUT g_fakeRaw;
extern "C" __declspec(dllexport) UINT SurvivalTest_RawInput(HRAWINPUT h, void* data, UINT size) {
    if (h != kFakeRawHandle || !data || size < sizeof(RAWINPUT)) return 0;
    std::memcpy(data, &g_fakeRaw, sizeof(RAWINPUT));
    return sizeof(RAWINPUT);
}
// The game reads one raw event; returns what it got after every plugin's hook (dwType 99 = nothing came back).
static RAWINPUT GameReadsRaw(const RAWINPUT& in) {
    g_fakeRaw = in;
    RAWINPUT out{};
    UINT size = sizeof out;
    if (GetRawInputData(kFakeRawHandle, RID_INPUT, &out, &size, sizeof(RAWINPUTHEADER)) == static_cast<UINT>(-1)) out.header.dwType = 99;
    return out;
}
static RAWINPUT RawMouse(long dx, long dy) {
    RAWINPUT r{};
    r.header.dwType = RIM_TYPEMOUSE;
    r.header.dwSize = sizeof r;
    r.data.mouse.usFlags = MOUSE_MOVE_RELATIVE;
    r.data.mouse.lLastX = dx;
    r.data.mouse.lLastY = dy;
    return r;
}
static RAWINPUT RawWheel(short delta) {
    RAWINPUT r{};
    r.header.dwType = RIM_TYPEMOUSE;
    r.header.dwSize = sizeof r;
    r.data.mouse.usButtonFlags = RI_MOUSE_WHEEL;
    r.data.mouse.usButtonData = static_cast<USHORT>(delta);
    return r;
}
static RAWINPUT RawKey(USHORT vk, bool up) {
    RAWINPUT r{};
    r.header.dwType = RIM_TYPEKEYBOARD;
    r.header.dwSize = sizeof r;
    r.data.keyboard.VKey = vk;
    r.data.keyboard.Flags = up ? RI_KEY_BREAK : RI_KEY_MAKE;
    r.data.keyboard.Message = up ? WM_KEYUP : WM_KEYDOWN;
    return r;
}
static bool SeesPress(const RAWINPUT& r) { return r.header.dwType == RIM_TYPEKEYBOARD && !(r.data.keyboard.Flags & RI_KEY_BREAK); }
static unsigned GamePad() {  // the buttons the game sees on pad 0 (0xFFFF = not connected)
    XINPUT_STATE xs{};
    return XInputGetState(0, &xs) == ERROR_SUCCESS ? xs.Gamepad.wButtons : 0xFFFFu;
}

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
    // "menu": the Esc menu opens at 4 s (_esc.bmp: the MODS button), End opens the settings menu at 5.5 s, then a
    // picture of each page (_menu<N>.bmp); the fast-travel check is asked before and after.
    // Then the menu during play: End closes it at 15.4 s, the Esc menu goes and control is back (16 s); the game
    // reads a mouse move (must see it), End at 16.8 s opens the menu in play (_play.bmp: the full window, a pointer in
    // the middle); 17.4-17.9 s the mouse moves 160, 80, W is held and pad A is held: the game must see no movement, no
    // W press and an idle pad (_pointer.bmp: the pointer moved right and down); at 18.05 s the pointer goes onto
    // "Pointer speed during play" and double-clicks it, then presses Num 2 (_type.bmp at 18.8 s: the typing box is open
    // and shows "2", typed by the menu from the keyboard state as no Windows message comes) and Esc at 18.9 s (cancels
    // the typing, the menu stays open); the editing view of Survival Mode's Foods page at 19.2 s (_edit.bmp: a low
    // see-through window at the bottom, one page, the page buttons above it, no page list); one wheel notch down at
    // 20.0 s (_wheel.bmp: one row further down); a click on the "Effects" page button at 20.4 s (_tab.bmp: that page);
    // End at 20.8 s closes it: W, still held, must stay hidden until let go,
    // then a new W press, mouse movement and pad A reach the game again. Run about 23 s.
    const bool menuTest = argc > 4 && std::wstring(argv[4]) == L"menu";
    // "pad": gamepad combos (hold RS, press DpadLeft = eat, DpadRight = drink); prints what the game sees through XInput.
    const bool padTest = argc > 4 && std::wstring(argv[4]) == L"pad";
    // "torch": [Torches] (put [Saves] PerSave=0 in the ini): 1 Torch in the bag. T at 4 s (works), thrown at 5 s
    // (-1: bag 0), T at 7 s (refused), the thrown torch picked up at 9 s (+1), put away at 11 s (deleted 30 ms later:
    // bag stays 1), T at 13 s (works), a torch let go by someone else at 14 s (ignored). Run about 18 s.
    const bool torchTest = argc > 4 && std::wstring(argv[4]) == L"torch";
    // "research": ACOResearch.asi next to Survival.asi. A loading screen at 4 s (both plugins have hooked by then),
    // control back at 5 s, F11 (mark) at 6 s, the Esc page at 7 s (closed 7.5 s), meditation 8-8.5 s, F10 (snapshot)
    // at 9 s, F11 again at 20.5 s (the value trace starts 15 s after the loading screen). Run about 23 s.
    const bool researchTest = argc > 4 && std::wstring(argv[4]) == L"research";
    // "camera": ACOResearch.asi with ACOResearch-Camera.txt. Three camera offset arrays from the list are put in
    // memory (packed after a fake vtable, padded to 16 bytes, and as raw file data); F7 at 4 s must scale the packed
    // and file ones by [Camera] Scale and leave the padded one (a "plain" array: (0, -4, -0.5) x12) alone, F7 at 7 s
    // must put them back. Prints them at 3, 6 and 9 s. Run about 10 s.
    const bool cameraTest = argc > 4 && std::wstring(argv[4]) == L"camera";
    // "cameramod": ThirdPersonCameraEditor.asi (+ the Mod Menu with Third Person Camera Editor.ini), [General] Preset=1. Camera data objects are put in
    // memory at 1 s: A (plain numbers), the 16 objects of Ascension's ACD_Ground record in file order (B = #12, the
    // running camera, whose numbers Ascension also uses in Assassin#16: only its place tells its vanilla numbers), and
    // two that must never be touched: C (A's numbers without the class) and D (the class but another header). F9 at
    // 4 s = "Vanilla" (A the same, B ACD_Ground#12's vanilla numbers (0, -4, 0.8)), F9 at 7 s = "Close" (picture _name.bmp at 7.4 s), at 9 s the Close line is changed
    // like the Mod Menu does, at 10.5 s A is replaced by A2 (A's first numbers) and a loading screen ends: A2 must be
    // changed ~1.5 s later. Esc page at 13.7 s, End at 14 s opens the menu (_menu.bmp at 15 s), F9 at 15.3 s must do
    // nothing (menu open), End at 16 s closes it. With ACO Research: object B is read every frame, and F8 at 17.2 s
    // (camera in use) must list B as the one object read.
    // Per situation: Ascension's Swim record (5 objects) and WalkIdle (W) are planted too, and the test ini has
    // [Sneaking] Close=0, 0, 0.2 and [Swimming] Close=0.25, -0.35, 0 (no [Walking]: the plugin adds its default,
    // Close "like running"). At 8.5 s (Close) and 10 s (Close=0.5, 0, 0 + [Walking] Close=0.1, 0, 0 without "like
    // running", as the Mod Menu writes them at 9 s) the host checks B, S (sneaking, ACD_Ground#11), W and Swim#0
    // against the vanilla numbers and prints "per situation ... OK" or "... FAIL". Pages 2 and 3 of the menu (On
    // foot, Water & riding) are pictured as _menu2.bmp and _menu3.bmp.
    // Prints the objects at 3, 6.5, 8.5, 10, 13.5 and 17 s. Run about 20 s.
    const bool cameraModTest = argc > 4 && std::wstring(argv[4]) == L"cameramod";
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

    // ACO Research and the ACO Mod Menu, when they are next to Survival.asi (in the game they load first too: plugins
    // load by name).
    if (GetFileAttributesW((dir + L"\\ACOResearch.asi").c_str()) != INVALID_FILE_ATTRIBUTES && !LoadLibraryW((dir + L"\\ACOResearch.asi").c_str()))
        fwprintf(stderr, L"ACOResearch.asi: LoadLibrary failed (%lu)\n", GetLastError());
    if (GetFileAttributesW((dir + L"\\ModMenu.asi").c_str()) != INVALID_FILE_ATTRIBUTES && !LoadLibraryW((dir + L"\\ModMenu.asi").c_str()))
        fwprintf(stderr, L"ModMenu.asi: LoadLibrary failed (%lu)\n", GetLastError());
    if (GetFileAttributesW((dir + L"\\ThirdPersonCameraEditor.asi").c_str()) != INVALID_FILE_ATTRIBUTES && !LoadLibraryW((dir + L"\\ThirdPersonCameraEditor.asi").c_str()))
        fwprintf(stderr, L"ThirdPersonCameraEditor.asi: LoadLibrary failed (%lu)\n", GetLastError());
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
        {   // W walks the stand-in character forward at 5 m/s, unless the world is frozen (a loading screen)
            static double lastT = 0;
            if (g_keyHeld == 'W' && g_character && !g_walkFrozen) {
                float x = 0;
                memcpy(&x, g_character + 0x90 + 48, 4);
                x += static_cast<float>(5.0 * (t - lastT));
                memcpy(g_character + 0x90 + 48, &x, 4);
            }
            lastT = t;
        }
        if (pictures) {
            static int pstep = 0;
            if (!g_playerData && t > 1.0) SetupFakePlayer();
            if (pstep == 0 && t > 4.0) { Capture(base + L"_bars.bmp"); ++pstep; }
            else if (pstep == 1 && t > 4.5) { g_shopEnter(reinterpret_cast<uintptr_t>(g_eventObj)); ++pstep; }
            else if (pstep == 2 && t > 6.0) { Capture(base + L"_shop.bmp"); ++pstep; }
        }
        if (menuTest) {
            static int mstep = 0;
            static unsigned char dummyManager[16];
            if (!g_playerData && t > 1.0) SetupFakePlayer();
            static int tstep = 0;  // first the title screen: an Esc-type page before any save loads (no MODS button); after both plugins hooked (~t=3.1)
            if (tstep == 0 && t > 3.2) { g_pausePage(reinterpret_cast<uintptr_t>(g_eventObj)); ++tstep; }
            else if (tstep == 1 && t > 3.6) { Capture(base + L"_title.bmp"); g_pausePageGone(reinterpret_cast<uintptr_t>(g_eventObj)); ++tstep; }
            else if (tstep == 2 && t > 3.8) { g_loadStart(reinterpret_cast<uintptr_t>(g_eventObj)); ++tstep; }  // a save loads
            if (tstep < 3) {
            } else if (mstep == 0 && t > 3.0) {
                fwprintf(stdout, L"[host] fast travel locked? %d\n", g_isLocked(dummyManager) ? 1 : 0);
                fflush(stdout);
                ++mstep;
            } else if (mstep == 1 && t > 4.0) { g_pausePage(reinterpret_cast<uintptr_t>(g_eventObj)); ++mstep; }
            else if (mstep == 2 && t > 5.0) { Capture(base + L"_esc.bmp"); ++mstep; }
            else if (mstep == 3 && t > 6.2 && t < 6.5) {  // just opened: every mod folded, nothing picked yet
                static bool shot = false;
                if (!shot) Capture(base + L"_folded.bmp"), shot = true;
            }
            else if (mstep >= 3 && mstep < 3 + kMenuPages && t > 6.5 + (mstep - 3) * 0.6) {
                g_menuPage = mstep - 2;
                if (t > 6.5 + (mstep - 3) * 0.6 + 0.4) {
                    wchar_t n[16];
                    swprintf_s(n, L"_menu%d.bmp", g_menuPage);
                    Capture(base + n);
                    ++mstep;
                }
            } else if (mstep == 3 + kMenuPages) {
                fwprintf(stdout, L"[host] fast travel locked? %d\n", g_isLocked(dummyManager) ? 1 : 0);
                // What the Mod Menu does after a change: write the ini, then tell the plugin.
                WritePrivateProfileStringW(L"Travel", L"AllowFastTravel", L"0", (dir + L"\\Survival.ini").c_str());
                using ChangedFn = void (*)(const char*, const char*);
                if (auto changed = reinterpret_cast<ChangedFn>(GetProcAddress(GetModuleHandleW(L"Survival.asi"), "ModMenu_SettingChanged")))
                    changed("Travel", "AllowFastTravel");
                // The default table lines Survival hands to the Mod Menu (for "Restore defaults" on the Foods page).
                using DescribeFn = int (*)(const ModMenuSetting**);
                if (auto describe = reinterpret_cast<DescribeFn>(GetProcAddress(GetModuleHandleW(L"Survival.asi"), "ModMenu_GetSettings"))) {
                    const ModMenuSetting* list = nullptr;
                    const int n = describe(&list);
                    int rows = 0;
                    for (int i = 0; i < n; ++i) {
                        if (list[i].type != MODMENU_ROW) continue;
                        ++rows;
                        if (!_stricmp(list[i].key, "Animal Meat") || !_stricmp(list[i].key, "Raw Meat") || !_stricmp(list[i].key, "Rotten Meat"))
                            fwprintf(stdout, L"[host] default line [%hs] %hs=%hs\n", list[i].section, list[i].key, list[i].defaultValue);
                    }
                    fwprintf(stdout, L"[host] %d setting(s), %d default table line(s)\n", n - rows, rows);
                }
                fflush(stdout);
                ++mstep;
            } else if (mstep == 4 + kMenuPages && t > 6.5 + kMenuPages * 0.6 + 1.0) {
                fwprintf(stdout, L"[host] after AllowFastTravel=0 from the Mod Menu: fast travel locked? %d\n", g_isLocked(dummyManager) ? 1 : 0);
                WritePrivateProfileStringW(L"Travel", L"AllowFastTravel", L"1", (dir + L"\\Survival.ini").c_str());
                fflush(stdout);
                ++mstep;
            }
            // The menu during play (see the scenario's comment above).
            static int pstep = 0;
            static long sentX = 0, sentY = 0, seenX = 0, seenY = 0;
            static int wSeen = 0;
            static unsigned padSeen = 0;
            const bool afterPages = mstep >= 5 + kMenuPages;
            const double tp = t - (kMenuPages - 12) * 0.6;  // the times below were set with 12 page pictures
            auto say = [](const wchar_t* fmt, auto... a) { fwprintf(stdout, fmt, a...); fflush(stdout); };
            if (!afterPages) {
            } else if (pstep == 0 && tp > 15.9) { g_pausePageGone(reinterpret_cast<uintptr_t>(g_eventObj)); ++pstep; }
            else if (pstep == 1 && tp > 16.0) { g_controlsBack(reinterpret_cast<uintptr_t>(g_eventObj)); ++pstep; }
            else if (pstep == 2 && tp > 16.3) {
                const RAWINPUT r = GameReadsRaw(RawMouse(30, 0));
                say(L"[host] in play, menu closed: the game sees a mouse move of %ld (sent 30)\n", r.data.mouse.lLastX);
                ++pstep;
            } else if (pstep == 3 && tp > 17.3) { Capture(base + L"_play.bmp"); ++pstep; }
            else if (pstep == 4 && tp > 17.4 && tp < 17.9) {  // every frame: mouse, W held (repeats), pad A held
                const long mx = sentX < 160 ? 4 : 0, my = mx / 2;
                const RAWINPUT m = GameReadsRaw(RawMouse(mx, my));
                sentX += mx, sentY += my, seenX += m.data.mouse.lLastX, seenY += m.data.mouse.lLastY;
                wSeen += SeesPress(GameReadsRaw(RawKey('W', false)));
                g_padHeld = 0x1000;  // A
                padSeen |= GamePad();
            } else if (pstep == 4 && tp >= 17.9) {
                say(L"[host] in play, menu open: the game saw mouse %ld,%ld (sent %ld,%ld), %d W press(es), pad 0x%04X (A held)\n",
                    seenX, seenY, sentX, sentY, wSeen, padSeen);
                g_padHeld = 0;
                ++pstep;
            } else if (pstep == 5 && tp > 18.0) { Capture(base + L"_pointer.bmp"); ++pstep; }
            else if (pstep == 6 && tp > 18.05) { GameReadsRaw(RawMouse(125, -278)); ++pstep; }  // onto "Pointer speed during play"
            else if (pstep == 7 && tp > 18.8) { Capture(base + L"_type.bmp"); ++pstep; }
            else if (pstep == 8 && tp > 19.2) { g_menuView = 1; g_menuPage = 7; ++pstep; }  // Survival's Foods page (a long table)
            else if (pstep == 9 && tp > 19.3) { g_menuPage = 0; ++pstep; }
            else if (pstep == 10 && tp > 19.8) { Capture(base + L"_edit.bmp"); g_menuView = 0; ++pstep; }
            else if (pstep == 11 && tp > 19.85) { GameReadsRaw(RawMouse(-345, 574)); ++pstep; }  // onto the page
            else if (pstep == 12 && tp > 20.0) { GameReadsRaw(RawWheel(-WHEEL_DELTA)); ++pstep; }
            else if (pstep == 13 && tp > 20.3) { Capture(base + L"_wheel.bmp"); ++pstep; }
            else if (pstep == 14 && tp > 20.35) { GameReadsRaw(RawMouse(-314, -129)); ++pstep; }  // onto the "Effects" page button
            else if (pstep == 15 && tp > 20.6) { Capture(base + L"_tab.bmp"); ++pstep; }
            else if (pstep == 16 && tp > 21.2) {  // menu closed at 20.8 s; W still held since then
                const bool held = SeesPress(GameReadsRaw(RawKey('W', false)));
                say(L"[host] after closing: W still held from before %ls\n", held ? L"REACHES the game (FAIL)" : L"stays hidden (OK)");
                ++pstep;
            } else if (pstep == 17 && tp > 21.4) { GameReadsRaw(RawKey('W', true)); ++pstep; }
            else if (pstep == 18 && tp > 21.6) {
                const bool w = SeesPress(GameReadsRaw(RawKey('W', false)));
                const RAWINPUT m = GameReadsRaw(RawMouse(30, 0));
                g_padHeld = 0x1000;
                const unsigned pad = GamePad();
                g_padHeld = 0;
                say(L"[host] after closing: a new W press %ls, mouse move %ld (sent 30), pad 0x%04X (A held)\n",
                    w ? L"reaches the game (OK)" : L"is HIDDEN (FAIL)", m.data.mouse.lLastX, pad);
                GameReadsRaw(RawKey('W', true));
                ++pstep;
            }
            g_keyHeld = (t > 5.5 && t < 5.8) || (afterPages && ((tp > 15.4 && tp < 15.6) || (tp > 16.8 && tp < 17.0) || (tp > 20.8 && tp < 21.0)))
                            ? VK_END
                        : afterPages && ((tp > 18.2 && tp < 18.25) || (tp > 18.35 && tp < 18.4) || (tp > 20.4 && tp < 20.45)) ? VK_LBUTTON  // double-click, page button
                        : afterPages && tp > 18.5 && tp < 18.55 ? VK_NUMPAD2   // typed into the box (no Windows message: the menu reads it)
                        : afterPages && tp > 18.9 && tp < 18.95 ? VK_ESCAPE    // cancels the typing, not the menu
                                                                                              : 0;
        }
        if (padTest) {
            static int pstep = 0;
            if (!g_playerData && t > 1.0) SetupFakePlayer();
            // phases: {from, to, buttons held, what it checks}
            struct Phase { double from, to; unsigned pad; const wchar_t* what; };
            static const Phase kPhases[] = {
                {4.0, 4.4, 0x0080, L"RS alone: the game sees RS"},
                {4.4, 4.8, 0x0084, L"RS + DpadLeft: eat; the game sees only RS"},
                {4.8, 5.2, 0x0004, L"RS let go, DpadLeft still held: still hidden"},
                {5.2, 5.6, 0x0000, L"nothing held"},
                {5.6, 6.0, 0x0004, L"DpadLeft alone: the game sees it, no eating"},
                {6.0, 6.4, 0x0000, L"nothing held"},
                {6.4, 6.8, 0x0088, L"RS + DpadRight: drink; the game sees only RS"},
                {6.8, 7.2, 0x0000, L"nothing held"},
                {7.6, 8.0, 0x0084, L"Esc menu open, RS + DpadLeft: no eating, the game sees both"},
                {8.0, 8.4, 0x0000, L"nothing held"},
            };
            g_padHeld = 0;
            for (const Phase& p : kPhases)
                if (t >= p.from && t < p.to) g_padHeld = p.pad;
            if (pstep == 0 && t > 7.3) { g_pausePage(reinterpret_cast<uintptr_t>(g_eventObj)); ++pstep; }
            else if (pstep == 1 && t > 8.5) { g_pausePageGone(reinterpret_cast<uintptr_t>(g_eventObj)); ++pstep; }
            // The game reads the pad every frame; report once in the middle of each phase.
            XINPUT_STATE xs{};
            const DWORD r = XInputGetState(0, &xs);
            static int reported = -1;
            for (int i = 0; i < static_cast<int>(sizeof kPhases / sizeof kPhases[0]); ++i)
                if (i > reported && t > (kPhases[i].from + kPhases[i].to) / 2) {
                    reported = i;
                    fwprintf(stdout, L"[host] pad 0x%04X -> game sees 0x%04X%ls  (%ls)\n", kPhases[i].pad,
                             r == ERROR_SUCCESS ? xs.Gamepad.wButtons : 0xFFFF, r == ERROR_SUCCESS ? L"" : L" (not connected)", kPhases[i].what);
                    fflush(stdout);
                }
        }
        if (torchTest) {
            static int tstep = 0;
            static double deleteAt = 0;
            const uintptr_t me = reinterpret_cast<uintptr_t>(g_character);
            const uintptr_t torch = 0x7000;  // the stand-in torch object
            auto report = [&](const wchar_t* what, uint64_t r) {
                fwprintf(stdout, L"[host] t=%.1f torch: %ls -> %llu; bag holds %d Torch\n", t, what, r, TorchCount());
                fflush(stdout);
            };
            if (!g_playerData && t > 1.0) SetupFakePlayer();
            if (tstep == 0 && t > 4.0) { report(L"T (bag 1: must work, 1)", g_toggle(5, 6, 1)); ++tstep; }
            else if (tstep == 1 && t > 5.0) { g_letGo(torch, me); report(L"thrown", 0); ++tstep; }
            else if (tstep == 2 && t > 7.0) { report(L"T (bag 0: must be refused, 0)", g_toggle(5, 6, 1)); ++tstep; }
            else if (tstep == 3 && t > 7.5) { Capture(base + L"_refused.bmp"); ++tstep; }
            else if (tstep == 4 && t > 9.0) { g_pickedUp(torch, me); report(L"picked up", 0); ++tstep; }
            else if (tstep == 5 && t > 11.0) { g_letGo(torch, me); deleteAt = t + 0.03; report(L"put away", 0); ++tstep; }
            else if (tstep == 6 && t > deleteAt) { g_deleted(torch); ++tstep; }
            else if (tstep == 7 && t > 13.0) { report(L"T (bag 1: must work, 1)", g_toggle(5, 6, 1)); ++tstep; }
            else if (tstep == 8 && t > 14.0) { g_letGo(0x8000, me + 8); report(L"an NPC let go of a torch", 0); ++tstep; }
            else if (tstep == 9 && t > 16.5) { report(L"end", 0); ++tstep; }
        }
        if (cameraTest) {
            static int cstep = 0;
            static unsigned char* objs = nullptr;  // [0x200]: packed (vtable at +0), [0x200..]: padded, [0x400..]: file data
            auto first = [](unsigned char* p, size_t stride) {
                float v[3];
                memcpy(v, p, 12);
                float w[3];
                memcpy(w, p + 11 * stride, 12);
                return std::to_wstring(v[0]) + L" " + std::to_wstring(v[1]) + L" " + std::to_wstring(v[2]) + L" ... last " +
                       std::to_wstring(w[0]) + L" " + std::to_wstring(w[1]) + L" " + std::to_wstring(w[2]);
            };
            auto report = [&](const wchar_t* when) {
                fwprintf(stdout, L"[host] t=%.1f camera %ls: packed %ls | padded %ls | file %ls\n", t, when, first(objs + 8, 12).c_str(),
                         first(objs + 0x200, 16).c_str(), first(objs + 0x408, 12).c_str());
                fflush(stdout);
            };
            if (cstep == 0 && t > 1.0) {
                // The list's 1st, 2nd and 3rd arrays with a non-zero "back" value.
                std::vector<std::vector<unsigned char>> arrays;
                FILE* f = _wfopen((dir + L"\\ACOResearch-Camera.txt").c_str(), L"r");
                char line[1024];
                while (f && arrays.size() < 3 && fgets(line, sizeof line, f)) {
                    char* tab = strchr(line, '\t');
                    if (line[0] == ';' || !tab || strlen(tab + 1) < 288) continue;
                    std::vector<unsigned char> a(144);
                    for (int i = 0; i < 144; ++i) { unsigned b = 0; sscanf_s(tab + 1 + 2 * i, "%2x", &b); a[i] = static_cast<unsigned char>(b); }
                    if (a[4] | a[5] | a[6] | a[7]) arrays.push_back(a);
                }
                if (f) fclose(f);
                objs = static_cast<unsigned char*>(HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, 0x600));
                if (arrays.size() == 3) {
                    const uintptr_t vt = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr)) + 0x1230;
                    memcpy(objs, &vt, 8);
                    memcpy(objs + 8, arrays[0].data(), 144);
                    for (int i = 0; i < 12; ++i) memcpy(objs + 0x200 + i * 16, arrays[1].data() + i * 12, 12);
                    const unsigned char head[8] = {0x3C, 0xBE, 0xEC, 0xF7, 1, 0, 1, 1};
                    memcpy(objs + 0x400, head, 8);
                    memcpy(objs + 0x408, arrays[2].data(), 144);
                    arrays.clear();
                    arrays.shrink_to_fit();
                } else {
                    fwprintf(stdout, L"[host] camera: ACOResearch-Camera.txt missing or too short\n");
                }
                ++cstep;
            }
            else if (cstep == 1 && t > 3.0) { report(L"before"); ++cstep; }
            else if (cstep == 2 && t > 6.0) { report(L"after F7 (scaled)"); ++cstep; }
            else if (cstep == 3 && t > 9.0) { report(L"after 2nd F7 (restored)"); ++cstep; }
            g_keyHeld = (t > 4.0 && t < 4.3) || (t > 7.0 && t < 7.3) ? VK_F7 : 0;
        }
        if (cameraModTest) {
            static int cstep = 0;
            static unsigned char* mem = nullptr;  // objects A, C, D, A2, then ACD_Ground#0..15, 0x100 apart
            constexpr size_t kA = 0, kC = 0x100, kD = 0x200, kA2 = 0x300, kGround = 0x400, kB = kGround + 12 * 0x100;
            constexpr size_t kS = kGround + 11 * 0x100, kSwim = kGround + 16 * 0x100, kW = kSwim + 5 * 0x100, kAim = kW + 0x100;
            constexpr size_t kAim8 = kAim + 8 * 0x100, kMemSize = kAim + 15 * 0x100;  // Aiming#0..14; #8 = arrow drawn
            // Vanilla numbers (first Vec3 and last Vec3) of B, S, W and Swim#0, for the per-situation checks.
            static float vB[36], vS[36], vW[36], vSwim[36], vAim8[36];
            const uintptr_t vt = reinterpret_cast<uintptr_t>(g_fakeCameraVtable);
            const unsigned long long header = 0x0000000001010001ull;
            auto plant = [&](size_t at, bool cls, unsigned long long head, const float* arr) {
                if (cls) memcpy(mem + at, &vt, 8);
                memcpy(mem + at + 8, &head, 8);
                memcpy(mem + at + 16, arr, 144);
            };
            auto vec = [&](size_t at, int i) {
                float v[3];
                memcpy(v, mem + at + 16 + i * 12, 12);
                wchar_t b[64];
                swprintf_s(b, L"(%.3f %.3f %.3f)", v[0], v[1], v[2]);
                return std::wstring(b);
            };
            // One object's first and last Vec3 against vanilla * distance + (side, 0, height).
            auto isAt = [&](size_t at, const float* van, float dist, float side, float height) {
                for (int i : {0, 11}) {
                    float v[3];
                    memcpy(v, mem + at + 16 + i * 12, 12);
                    const float want[3] = {van[i * 3] * dist + side, van[i * 3 + 1] * dist, van[i * 3 + 2] * dist + height};
                    for (int k = 0; k < 3; ++k)
                        if (fabsf(v[k] - want[k]) > 1e-3f) return false;
                }
                return true;
            };
            auto situations = [&](const wchar_t* when, bool b, bool sn, bool w, bool sw) {
                fwprintf(stdout, L"[host] t=%.1f camera per situation %ls: running B %ls, sneaking S %ls %ls, walking W %ls %ls, swimming %ls %ls -> %ls\n",
                         t, when, b ? L"ok" : L"WRONG", vec(kS, 0).c_str(), sn ? L"ok" : L"WRONG", vec(kW, 0).c_str(),
                         w ? L"ok" : L"WRONG", vec(kSwim, 0).c_str(), sw ? L"ok" : L"WRONG", b && sn && w && sw ? L"OK" : L"FAIL");
                fflush(stdout);
            };
            // Aiming#8 (bow, arrow drawn) against vanilla * distance + (side, 0, height).
            auto aiming = [&](const wchar_t* when, bool ok) {
                fwprintf(stdout, L"[host] t=%.1f camera aiming %ls: Aiming#8 %ls -> %ls\n", t, when, vec(kAim8, 0).c_str(),
                         ok ? L"OK" : L"FAIL");
                fflush(stdout);
            };
            auto report = [&](const wchar_t* when) {
                fwprintf(stdout, L"[host] t=%.1f camera %ls: A %ls  B %ls..%ls  C %ls  D %ls  A2 %ls\n", t, when, vec(kA, 0).c_str(),
                         vec(kB, 0).c_str(), vec(kB, 11).c_str(), vec(kC, 0).c_str(), vec(kD, 0).c_str(), vec(kA2, 0).c_str());
                fflush(stdout);
            };
            if (cstep == 0 && t > 1.0) {
                // Pages of their own, as in the game (its camera objects are not on the process heap). On the heap,
                // ACO Research's guard-page watch also caught the heap manager and other threads there: 4 runs in
                // 10 crashed or hung.
                mem = static_cast<unsigned char*>(VirtualAlloc(nullptr, kMemSize, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
                float plain[36];
                for (int i = 0; i < 12; ++i) plain[i * 3] = 0, plain[i * 3 + 1] = -4.0f, plain[i * 3 + 2] = 0.2f;
                plant(kA, true, header, plain);
#ifdef HAVE_CAMERA_RECORDS
                for (const auto& r : camrecords::data::kRecords) {
                    if (strcmp(r.name, "ACD_Ground") != 0) continue;
                    const auto& asc = r.part[1];  // Ascension
                    for (int i = 0; i < asc.count; ++i)
                        plant(kGround + i * 0x100, true, header, camrecords::data::kArrays[camrecords::data::kSequence[asc.first + i]]);
                    const float* v = camrecords::data::kArrays[camrecords::data::kSequence[r.part[0].first + 12]];
                    fwprintf(stdout, L"[host] camera: B (ACD_Ground#12) vanilla numbers start (%.3f %.3f %.3f)\n", v[0], v[1], v[2]);
                    memcpy(vB, v, sizeof vB);
                    memcpy(vS, camrecords::data::kArrays[camrecords::data::kSequence[r.part[0].first + 11]], sizeof vS);
                }
                // The swimming record (the 5-array "Swim") right after ACD_Ground, as in the game; WalkIdle after it.
                for (const auto& r : camrecords::data::kRecords) {
                    const auto& asc = r.part[1];
                    if (strcmp(r.name, "Swim") == 0 && asc.count == 5) {
                        for (int i = 0; i < asc.count; ++i)
                            plant(kSwim + i * 0x100, true, header, camrecords::data::kArrays[camrecords::data::kSequence[asc.first + i]]);
                        memcpy(vSwim, camrecords::data::kArrays[camrecords::data::kSequence[r.part[0].first]], sizeof vSwim);
                    }
                    if (strcmp(r.name, "WalkIdle") == 0) {
                        plant(kW, true, header, camrecords::data::kArrays[camrecords::data::kSequence[asc.first]]);
                        memcpy(vW, camrecords::data::kArrays[camrecords::data::kSequence[r.part[0].first]], sizeof vW);
                    }
                    if (strcmp(r.name, "Aiming") == 0) {  // after WalkIdle (bow aiming; the test ini sets [Aiming] Close)
                        for (int i = 0; i < asc.count && i < 15; ++i)
                            plant(kAim + i * 0x100, true, header, camrecords::data::kArrays[camrecords::data::kSequence[asc.first + i]]);
                        memcpy(vAim8, camrecords::data::kArrays[camrecords::data::kSequence[r.part[0].first + 8]], sizeof vAim8);
                    }
                }
#endif
                plant(kC, false, header, plain);
                plant(kD, true, 0x0000000001010002ull, plain);
                ++cstep;
            }
            else if (cstep == 1 && t > 3.0) { report(L"before (Game camera)"); ++cstep; }
            else if (cstep == 2 && t > 6.5) { report(L"after F9 (Vanilla)"); ++cstep; }
            else if (cstep == 3 && t > 7.4) { Capture(base + L"_name.bmp"); ++cstep; }
            else if (cstep == 4 && t > 8.5) {
                report(L"after F9 (Close 0.45, 0.35, 0.31, vanilla)");
                // Close: running 0.45 x; sneaking +0.2 m up; walking like running (B's numbers); swimming 0.70 x, side 0.
                situations(L"(Close; walking like running)", isAt(kB, vB, 0.45f, 0.35f, 0.31f), isAt(kS, vS, 0.45f, 0.35f, 0.51f),
                           isAt(kW, vB, 0.45f, 0.35f, 0.31f), isAt(kSwim, vSwim, 0.70f, 0.0f, 0.31f));
                aiming(L"(Close; [Aiming] side -0.7)", isAt(kAim8, vAim8, 0.45f, -0.35f, 0.31f));
                ++cstep;
            }
            else if (cstep == 5 && t > 9.0) {
                WritePrivateProfileStringW(L"Presets", L"Close", L"0.5, 0, 0, vanilla, hotkey", (dir + L"\\ThirdPersonCameraEditor.ini").c_str());
                WritePrivateProfileStringW(L"Walking", L"Close", L"0.1, 0, 0", (dir + L"\\ThirdPersonCameraEditor.ini").c_str());
                using ChangedFn = void (*)(const char*, const char*);
                if (auto fn = reinterpret_cast<ChangedFn>(GetProcAddress(GetModuleHandleW(L"ThirdPersonCameraEditor.asi"), "ModMenu_SettingChanged"))) {
                    fn("Presets", "Close");
                    fn("Walking", "Close");
                }
                ++cstep;
            }
            else if (cstep == 6 && t > 10.0) {
                report(L"after Close=0.5, 0, 0 from the Mod Menu");
                // Walking now from its own (vanilla WalkIdle) numbers, 0.6 x; the rest follow Close's new line.
                situations(L"(Close=0.5, 0, 0; walking +0.1, own camera)", isAt(kB, vB, 0.5f, 0, 0), isAt(kS, vS, 0.5f, 0, 0.2f),
                           isAt(kW, vW, 0.6f, 0, 0), isAt(kSwim, vSwim, 0.75f, -0.35f, 0));
                aiming(L"(Close=0.5, 0, 0; [Aiming] side -0.7)", isAt(kAim8, vAim8, 0.5f, -0.7f, 0));
                ++cstep;
            }
            else if (cstep == 7 && t > 10.5) {
                float a0[36];
                for (int i = 0; i < 12; ++i) a0[i * 3] = 0, a0[i * 3 + 1] = -4.0f, a0[i * 3 + 2] = 0.2f;
                memset(mem + kA, 0, 16 + 144);  // A is gone...
                plant(kA2, true, header, a0);    // ...and A2 is new, with the game's numbers
                g_loadStart(reinterpret_cast<uintptr_t>(g_eventObj));  // (also tells the Mod Menu a save is loaded)
                g_controlsBack(reinterpret_cast<uintptr_t>(g_eventObj));
                ++cstep;
            }
            else if (cstep == 8 && t > 13.5) { report(L"after a loading screen (A2 new)"); ++cstep; }
            else if (cstep == 9 && t > 13.7) { g_pausePage(reinterpret_cast<uintptr_t>(g_eventObj)); ++cstep; }  // the menu opens from Esc
            else if (cstep == 10 && t > 15.0) { Capture(base + L"_menu.bmp"); ++cstep; }
            else if (cstep == 11 && t > 15.45) { Capture(base + L"_menu2.bmp"); ++cstep; }
            else if (cstep == 12 && t > 15.85) { Capture(base + L"_menu3.bmp"); ++cstep; }
            else if (cstep == 13 && t > 16.6) { g_pausePageGone(reinterpret_cast<uintptr_t>(g_eventObj)); ++cstep; }
            else if (cstep == 14 && t > 17.0) {
                wchar_t p[16];
                GetPrivateProfileStringW(L"General", L"Preset", L"?", p, 16, (dir + L"\\ThirdPersonCameraEditor.ini").c_str());
                fwprintf(stdout, L"[host] camera: Preset=%ls in the ini (expect 3)\n", p);
                report(L"end");
                ++cstep;
            }
            // Third Person Camera Editor's field of view (its test ini has no [FieldOfView]: the default 1.45 must win over the game's
            // 1.15): at 6 s it must be 1.45; at 11 s the "player" moves the game's slider to 1.00 and turns AutoFOV on;
            // at 12.5 s it must be 1.45 again with AutoFOV off.
            // [Test] GameFovStart in the plugin's ini: the game's own value at start (default 1.15; 1.45 = the same as
            // ours, which must not count as a change every frame).
            static int fstep = 0;
            static float fovStart = 1.15f;
            if (fstep == 0) {
                wchar_t v[32];
                GetPrivateProfileStringW(L"Test", L"GameFovStart", L"1.15", v, 32, (dir + L"\\ThirdPersonCameraEditor.ini").c_str());
                fovStart = static_cast<float>(_wtof(v));
                SetFakeFovScale(fovStart);
                ++fstep;
            } else if (fstep == 1 && t > 6.0) {
                fwprintf(stdout, L"[host] t=6.0 camera field of view: FOVScale %.3f (expect 1.450 over the game's %.2f) -> %ls\n",
                         FakeFovScale(), fovStart, fabsf(FakeFovScale() - 1.45f) < 0.001f ? L"OK" : L"FAIL");
                ++fstep;
            } else if (fstep == 2 && t > 11.0) { SetFakeFovScale(1.0f); g_fakeGameSettings[kFakeAutoFov] = 1; ++fstep; }
            else if (fstep == 3 && t > 12.5) {
                const bool ok = fabsf(FakeFovScale() - 1.45f) < 0.001f && g_fakeGameSettings[kFakeAutoFov] == 0;
                fwprintf(stdout, L"[host] t=12.5 camera field of view after the game's slider moved to 1.00 + AutoFOV on: FOVScale %.3f, "
                         L"AutoFOV %d (expect 1.450, 0) -> %ls\n", FakeFovScale(), g_fakeGameSettings[kFakeAutoFov], ok ? L"OK" : L"FAIL");
                ++fstep;
            }
            // The game "uses" camera object B: read every frame (ACO Research's camera-in-use reading at 17.2 s must
            // list B, and only B, as read).
            if (mem) {
                static volatile float sink = 0;
                float b[36];
                memcpy(b, mem + kB + 16, sizeof b);
                sink = sink + b[1];
            }
            g_menuPage = t > 14.4 && t < 15.2 ? 1 : t >= 15.2 && t < 15.6 ? 2 : t >= 15.6 && t < 16.0 ? 3 : 0;  // Camera's pages 1-3
            g_keyHeld = (t > 4.0 && t < 4.3) || (t > 7.0 && t < 7.3) || (t > 15.3 && t < 15.6) ? VK_F9
                        : (t > 14.0 && t < 14.3) || (t > 16.0 && t < 16.3)                   ? VK_END
                        : t > 17.2 && t < 17.5                                                ? VK_F8
                                                                                               : 0;
        }
        if (researchTest) {
            static int rstep = 0;
            const uintptr_t ev = reinterpret_cast<uintptr_t>(g_eventObj);
            if (!g_playerData && t > 1.0) SetupFakePlayer();
            if (rstep == 0 && t > 4.0) { g_loadStart(ev); ++rstep; }
            else if (rstep == 1 && t > 5.0) { g_controlsBack(ev); ++rstep; }
            else if (rstep == 2 && t > 6.4) { Capture(base + L"_mark.bmp"); ++rstep; }
            else if (rstep == 3 && t > 7.0) { g_pausePage(ev); ++rstep; }
            else if (rstep == 4 && t > 7.5) { g_pausePageGone(ev); ++rstep; }
            else if (rstep == 5 && t > 8.0) { g_medStart(ev); ++rstep; }
            else if (rstep == 6 && t > 8.5) { g_medEnd(ev); ++rstep; }
            g_keyHeld = (t > 6.0 && t < 6.3) || (t > 20.5 && t < 20.8) ? VK_F11 : t > 9.0 && t < 9.3 ? VK_F10 : 0;
        }
        if (healthTest) {
            static int hstep = 0;
            if (!g_playerData && t > 1.0) {
                SetupFakePlayer();
                PlantFakeFire();  // the water flags, past 0x2000 into the character
            }
            // A fast travel: loading starts at 3 s, the player arrives 2.7 km away and moves at 6.5 s.
            if (hstep == 0 && t > 3.0) { g_loadStart(reinterpret_cast<uintptr_t>(g_eventObj)); ++hstep; }
            else if (hstep == 1 && t > 6.0) { SetMatrix(0x90, 2400.0f, -1000.0f, 30.0f); ++hstep; }

            else if (hstep == 2 && t > 8.8) { Capture(base + L"_travel_draining.bmp"); ++hstep; }
            else if (hstep == 3 && t > 11.0) { Capture(base + L"_travel_done.bmp"); ++hstep; }
            else if (hstep == 4 && t > 16.0) { g_bag[5].count += 7; ++hstep; }  // a looted animal: +7 leather (after the settle wait's bite)
            // A dialogue from 11.5 to 12.5 s (the game's state): the bars, the waterskin and the lines must go.
            static int tstep = 0;
            if (tstep == 0 && t > 11.5) { g_character[kFakeTalking] = *static_cast<const volatile unsigned char*>(g_fakeInDialogue) == 0x48 ? 1 : 0; ++tstep; }
            else if (tstep == 1 && t > 12.0) { Capture(base + L"_talk.bmp"); ++tstep; }
            else if (tstep == 2 && t > 12.5) { g_character[kFakeTalking] = 0; ++tstep; }
            static bool skinShot = false;  // the HUD waterskin at 4/5 sips (after the sip at 15.5 s)
            if (!skinShot && t > 16.8) { Capture(base + L"_skin.bmp"); skinShot = true; }
            else if (hstep == 5 && t > 17.0) { g_character[kFakeFlagLow] = g_character[kFakeFlagHigh] = 1; ++hstep; }  // swimming
            else if (hstep == 6 && t > 20.0) { g_bag[5].count += 3; g_bag[4].count += 40; ++hstep; }  // a chest: leather + drachmae
            else if (hstep == 7 && t > 22.0) { Capture(base + L"_starving.bmp"); ++hstep; }
            // F8 (Food +30) at 30 s; J (drink: a sip on land at 15.5 s, a refill in the water at 18 s).
            // W at 6.2 s while the loading screen still holds the world (must NOT end it), then at 7.2 s for real.
            static bool controlsBack = false;  // the game hands back control at 6.8 s
            if (!controlsBack && t > 6.8) { g_controlsBack(reinterpret_cast<uintptr_t>(g_eventObj)); controlsBack = true; }
            g_walkFrozen = t < 7.0;
            g_keyHeld = t > 30.0 && t < 30.4 ? 0x77 : ((t > 6.2 && t < 6.5) || (t > 7.2 && t < 7.6) ? 'W' : 0);
            if ((t > 15.5 && t < 15.8) || (t > 18.0 && t < 18.3)) g_keyHeld = 'J';
            // H while the travel cost drains (bars back at 8.3 s): the bite must wait until 5 s after that (13.3 s),
            // as the game crashed on 2026-12-06 when a bite ran right after a fast travel. _settle_wait.bmp: the note.
            if (t > 9.0 && t < 9.3) g_keyHeld = 'H';
            static bool settleShot = false;
            if (!settleShot && t > 9.6) { Capture(base + L"_settle_wait.bmp"); settleShot = true; }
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
