// Survival mod for Assassin's Creed Odyssey (Steam 1.5.6) - ASI plugin entry point.
#include <windows.h>

#include <string>

#include "config.h"
#include "log.h"
#include "overlay.h"
#include "saves.h"
#include "input.h"
#include "inventory.h"
#include "effects.h"
#include "player.h"
#include "gameevents.h"
#include "objectlog.h"
#include "survival.h"

#define SURVIVAL_VERSION "0.2.1"

namespace {

HMODULE g_self = nullptr;

std::wstring PluginDir() {
    wchar_t path[MAX_PATH];
    GetModuleFileNameW(g_self, path, MAX_PATH);
    std::wstring p = path;
    return p.substr(0, p.find_last_of(L"\\/") + 1);
}

std::wstring ExeName() {
    wchar_t path[MAX_PATH];
    GetModuleFileNameW(nullptr, path, MAX_PATH);
    std::wstring p = path;
    return p.substr(p.find_last_of(L"\\/") + 1);
}

struct FindCtx {
    DWORD pid;
    HWND found;
};

BOOL CALLBACK FindGameWindow(HWND h, LPARAM lp) {
    auto* ctx = reinterpret_cast<FindCtx*>(lp);
    DWORD pid = 0;
    GetWindowThreadProcessId(h, &pid);
    RECT rc{};
    if (pid == ctx->pid && IsWindowVisible(h) && !GetWindow(h, GW_OWNER) && GetClientRect(h, &rc) &&
        rc.right - rc.left >= 640 && rc.bottom - rc.top >= 360) {
        ctx->found = h;
        return FALSE;
    }
    return TRUE;
}

DWORD WINAPI InitThread(LPVOID) {
    const std::wstring dir = PluginDir();
    // Log lines are buffered until a real game window exists (see log.h).
    LOG("Survival mod %s starting in %ls (process %lu)", SURVIVAL_VERSION, ExeName().c_str(), GetCurrentProcessId());

    Config cfg = config::Load(dir + L"Survival.ini");
    if (!cfg.enabled) {
        logx::Commit(dir + L"Survival.log");
        LOG("disabled in Survival.ini ([General] Enabled=0); doing nothing");
        return 0;
    }

    // Wait for a real game window (skips the launcher copy and the splash), up to 10 minutes.
    FindCtx ctx{GetCurrentProcessId(), nullptr};
    for (int i = 0; i < 2400 && !ctx.found; ++i) {
        EnumWindows(FindGameWindow, reinterpret_cast<LPARAM>(&ctx));
        if (!ctx.found) Sleep(250);
    }
    if (!ctx.found) return 0;  // launcher copy: exits without ever writing the log
    logx::Commit(dir + L"Survival.log");
    LOG("game window found (%p)", ctx.found);
    Sleep(2000);  // let the game finish creating its renderer

    if (cfg.eating) inventory::Init();
    else LOG("inventory: eating disabled in Survival.ini ([Eating] Enabled=0)");
    player::Init();
    if (cfg.effects) input::Install();
    if (cfg.effects && !effects::Init()) LOG("effects: no damage code found; low meters have no effect");
    bool watch[gameevents::kKindCount] = {};
    watch[gameevents::MeditationStart] = watch[gameevents::MeditationEnd] = cfg.meditation;
    watch[gameevents::PlayerDeath] = cfg.perSave && cfg.restoreOnDeath;
    watch[gameevents::Desynchronization] = true;  // logged only, to learn when the game sends it
    // The in-game menu hub (map, inventory...) is what the game calls "main menu".
    watch[gameevents::MenuEnter] = watch[gameevents::MenuExit] = cfg.pauseInMenus || cfg.hudHideInMenus;
    watch[gameevents::MainMenuEntered] = watch[gameevents::MainMenuExited] = cfg.pauseInMenus || cfg.hudHideInMenus;
    watch[gameevents::ReturnToTitle] = cfg.perSave;
    for (int k = gameevents::PageOpened; k <= gameevents::ExitedUIMenu; ++k) watch[k] = true;  // logged only
    watch[gameevents::EscPageOpened] = watch[gameevents::EscPageClosed] = cfg.pauseInMenus || cfg.hudHideInMenus || cfg.objectLog;
    watch[gameevents::PauseViewModelCreated] = cfg.objectLog;
    watch[gameevents::ShopEnter] = watch[gameevents::ShopExit] = cfg.shop || cfg.pauseInMenus;
    watch[gameevents::LoadingStarted] = watch[gameevents::LoadingEnded] = cfg.pauseInMenus || cfg.hudHideWhileLoading;
    for (int k = gameevents::FastTravelDone; k <= gameevents::LoadingIconBlocked; ++k) watch[k] = true;  // logged only
    gameevents::Install(watch);
    if (cfg.objectLog) {
        // TestHost provides a stand-in base; in the game the bases come from known constructors.
        auto testBase = reinterpret_cast<uintptr_t>(GetProcAddress(GetModuleHandleW(nullptr), "SurvivalTest_EventBase"));
        objectlog::Install(testBase ? testBase : gameevents::BaseOf(gameevents::MeditationStart),
                     testBase ? 0 : gameevents::BaseOf(gameevents::EscPageOpened),
                     testBase ? 0 : gameevents::BaseOf(gameevents::PauseViewModelCreated));
    }
    if (cfg.meditation && !(watch[gameevents::MeditationStart] && watch[gameevents::MeditationEnd]))
        LOG("meditation: detection is OFF (Energy only refills with the debug key)");

    const bool saveHooks = cfg.perSave && saves::Install(cfg.minSaveBytes, cfg.loadQuietMs);
    survival::Init(cfg, dir, saveHooks);

    if (!overlay::Install(nullptr, survival::Frame, cfg.hudFont)) {
        LOG("overlay could not be installed; meters are not shown");
        return 0;
    }
    LOG("startup complete");
    return 0;
}

}  // namespace

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_self = module;
        DisableThreadLibraryCalls(module);
        if (HANDLE t = CreateThread(nullptr, 0, InitThread, nullptr, 0, nullptr)) CloseHandle(t);
    }
    return TRUE;
}
