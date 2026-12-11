// Survival mod for Assassin's Creed Odyssey (Steam 1.5.6) - ASI plugin entry point.
#include <windows.h>

#include <string>

#include "config.h"
#include "log.h"
#include "overlay.h"
#include "saves.h"
#include "gamepad.h"
#include "input.h"
#include "inventory.h"
#include "effects.h"
#include "fasttravel.h"
#include "gamestates.h"
#include "player.h"
#include "survivalevents.h"
#include "torches.h"
#include "startup.h"
#include "survival.h"

#define SURVIVAL_VERSION "0.3.1"

namespace {

std::wstring ExeName() {
    wchar_t path[MAX_PATH];
    GetModuleFileNameW(nullptr, path, MAX_PATH);
    std::wstring p = path;
    return p.substr(p.find_last_of(L"\\/") + 1);
}

DWORD WINAPI InitThread(LPVOID) {
    const std::wstring dir = startup::PluginDir();
    // Log lines are buffered until a real game window exists (see log.h).
    LOG("Survival mod %s starting in %ls (process %lu)", SURVIVAL_VERSION, ExeName().c_str(), GetCurrentProcessId());

    Config cfg = config::Load(dir + L"Survival.ini");
    if (!cfg.enabled) {
        logx::Commit(dir + L"Survival.log");
        LOG("disabled in Survival.ini ([General] Enabled=0); doing nothing");
        return 0;
    }

    // Wait for a real game window (skips the launcher copy and the splash), up to 10 minutes.
    const HWND gameWindow = startup::WaitForGameWindow();
    if (!gameWindow) return 0;  // launcher copy: exits without ever writing the log
    logx::Commit(dir + L"Survival.log");
    LOG("game window found (%p)", gameWindow);
    Sleep(2000);  // let the game finish creating its renderer

    // Always set up, so [Eating] Enabled and [Effects] Enabled can be switched in the Mod Menu at once.
    // At normal values they change nothing in the game.
    startup::HookSetupLock hookLock;
    inventory::Init();
    player::Init();
    gamestates::Init();  // "is the player in a dialogue?" (the bars hide in dialogues)
    input::Install();  // Energy effects keep keys from the game
    gamepad::Install();  // eat/drink combos on a gamepad
    fasttravel::Install();
    if (!effects::Init()) LOG("effects: no damage code found; low meters have no effect");
    bool watch[gameevents::kKindCount] = {};
    // Events whose settings can be switched on in the Mod Menu are always watched (cheap).
    watch[gameevents::MeditationStart] = watch[gameevents::MeditationEnd] = true;
    watch[gameevents::PlayerDeath] = cfg.perSave;
    watch[gameevents::Desynchronization] = true;  // logged only, to learn when the game sends it
    // The in-game menu hub (map, inventory...) is what the game calls "main menu".
    // (Meters pause while one is open.)
    watch[gameevents::MenuEnter] = watch[gameevents::MenuExit] = true;
    watch[gameevents::MainMenuEntered] = watch[gameevents::MainMenuExited] = true;
    watch[gameevents::ReturnToTitle] = cfg.perSave;
    for (int k = gameevents::PageOpened; k <= gameevents::ExitedUIMenu; ++k) watch[k] = true;  // logged only
    watch[gameevents::EscPageOpened] = watch[gameevents::EscPageClosed] = true;
    watch[gameevents::ShopEnter] = watch[gameevents::ShopExit] = true;
    watch[gameevents::LoadingStarted] = watch[gameevents::LoadingEnded] = true;
    for (int k = gameevents::FastTravelDone; k <= gameevents::LoadingIconBlocked; ++k) watch[k] = true;  // logged only
    watch[gameevents::WorldTransitionEnd] = true;  // the player has control again after a loading screen
    gameevents::Install(gameevents::kSurvivalEvents, gameevents::kKindCount, watch);
    torches::Install();  // torches as items (switched on and off by [Torches] Enabled)
    if (cfg.meditation && !(watch[gameevents::MeditationStart] && watch[gameevents::MeditationEnd]))
        LOG("meditation: detection is OFF (Energy only refills with the debug key)");

    const bool saveHooks = cfg.perSave && saves::Install(cfg.minSaveBytes, cfg.loadQuietMs);
    survival::Init(cfg, dir, saveHooks, watch[gameevents::WorldTransitionEnd]);

    const bool overlayOk = overlay::Install(nullptr, survival::Frame, cfg.hudFont);
    hookLock.Release();
    if (!overlayOk) {
        LOG("overlay could not be installed; meters are not shown");
        return 0;
    }
    LOG("startup complete");
    return 0;
}

}  // namespace

// ---- ACO Mod Menu (optional; see include\ModMenuAPI.h). The texts are in plugins\ModMenu\Survival Mode.ini. ----
extern "C" __declspec(dllexport) const char* ModMenu_ModVersion() { return SURVIVAL_VERSION; }
extern "C" __declspec(dllexport) int ModMenu_GetSettings(const ModMenuSetting** out) {
    const auto& list = config::Describe();
    *out = list.data();
    return static_cast<int>(list.size());
}
extern "C" __declspec(dllexport) void ModMenu_SettingChanged(const char* section, const char* key) {
    survival::SettingChanged(section, key);
}

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(module);
        if (HANDLE t = CreateThread(nullptr, 0, InitThread, nullptr, 0, nullptr)) CloseHandle(t);
    }
    return TRUE;
}
