#pragma once
// Switching fast travel off. The game has its own "is fast travel locked?" check, which story missions use
// to forbid travel for a while; the map, the travel prompt and the travel itself all ask it. While fast travel
// is not allowed, the mod answers "locked", so the game refuses travel the same way it does in those missions.

namespace fasttravel {

// Finds and hooks the game's check. False = not found (fast travel can't be switched off; logged).
bool Install();
// false = the game sees fast travel as locked. Cheap; call whenever the setting may have changed.
void SetAllowed(bool allowed);
// How often the game asked while travel was switched off, since the last call (for the log).
int TakeRefusals();

}  // namespace fasttravel
