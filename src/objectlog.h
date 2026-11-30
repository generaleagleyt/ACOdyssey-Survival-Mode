#pragma once
// Object log (debug tool, [Debug] ObjectLog=1): counts which game code builds events, UI pages and
// view models. On a mark (Esc, or the object log key), it logs what was built in the next few seconds that
// is normally rare. The log shows code addresses; a helper script (not included) turns them into class names.
#include <cstdint>

namespace objectlog {

// Bases: the shared starting routine every event / page / view model calls (0 = skip that kind).
void Install(uintptr_t eventBase, uintptr_t pageBase, uintptr_t viewModelBase);
bool Active();

// Starts a window; `why` goes into the log ("Esc", "object log key").
void Mark(const char* why);

// Call every frame: writes the window's result to the log when it ends.
void Frame();

}  // namespace objectlog
