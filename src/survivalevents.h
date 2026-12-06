#pragma once
// The game events Survival Mode listens to (the kit's gameevents module hooks them; an event's kind is its place in
// this list). Each line of the list in survivalevents.cpp matches one name here, in the same order.
#include "gameevents.h"

namespace gameevents {

enum Kind : int {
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
    // The player has control again after a loading screen (the HUD comes back 2-3 s after the picture fades in).
    // Found with the event timeline (2026-12-04, now in the ACO Research plugin): 0.4-1.3 s before the player's own
    // "I can move" mark on 3 save loads and 2 fast travels.
    WorldTransitionEnd,
    kKindCount
};

extern const Watch kSurvivalEvents[kKindCount];

}  // namespace gameevents
