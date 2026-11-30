#pragma once
// Watches the game create some of its event objects (meditation, player death, menus) by
// hooking their constructors, and the Esc menu page's constructor and destructor.
// See the developer notes for how they are found.
#include <windows.h>

#include <cstdint>
#include <vector>

namespace gameevents {

enum Kind {
    MeditationStart,
    MeditationEnd,
    PlayerDeath,
    Desynchronization,
    MenuEnter,         // a menu opened (pause, map, inventory...)
    MenuExit,          // a menu closed
    MainMenuEntered,   // the in-game menu hub opened (map, inventory...), NOT the title screen
    MainMenuExited,    // ...and closed
    ReturnToTitle,     // "quit to main menu" chosen
    // Logged only (0.4.1), to learn which of them mark the Esc pause menu:
    PageOpened,
    PageClosed,
    PauseMenuActivity,
    ExitedUIMenu,
    // The Esc menu is a side panel, class BladePage (found with the object log, 0.5.0): built when it
    // opens, deleted when it closes.
    EscPageOpened,
    EscPageClosed,
    PauseViewModelCreated,    // logged only; its constructor gives the object log the view-model base
    ShopEnter,                // a merchant's shop menu opened
    ShopExit,
    LoadingStarted,           // a loading screen began (loading a save, fast travel...)
    LoadingEnded,             // ...and ended (never seen in-game in 0.7.1)
    // Logged only (0.7.2): which of these marks the end of a loading screen / the HUD coming back.
    FastTravelDone,
    TeleportCompleted,
    PlayerSpawn,
    LoadingIconShown,
    LoadingIconBlocked,
    kKindCount
};
const char* Name(Kind k);

// Finds and hooks the constructors. Returns true for each kind that is watched.
void Install(bool watch[kKindCount]);

// The shared starting routine the constructor of `k` calls first (0 = unknown). For the object log.
uintptr_t BaseOf(Kind k);

struct Event {
    Kind kind;
    ULONGLONG tick;    // GetTickCount64 when the game created the event
    uintptr_t caller;  // exe offset of the code that created it (for the log)
};
// Events since the last call. Repeats of the same kind within a moment are merged
// (the game builds each event more than once).
std::vector<Event> Poll();

}  // namespace gameevents
