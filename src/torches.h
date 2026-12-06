#pragma once
// Torches are real items ([Torches] Enabled): the torch the player pulls out with T is one of the "Torch" items in
// the bag (ACD_TrashLoot_Uncommon_Torch). No Torch in the bag = T does nothing. Throwing or dropping the torch takes
// one from the bag; picking a torch up from the ground (a thrown one, one an enemy dropped) puts one in the bag;
// putting it away (T again) keeps it.
//
// How the game is followed (Steam 1.5.6, found with the research probes; see the reference doc, "Torches"):
//   - the player's T runs ToggleTorch(self, component, takeOut) (exe+0x36EBB70; player only, it updates the HUD).
//     When it answers 0 for "take out", the game shows nothing and the hand stays empty.
//   - each torch in the world is an object with a TorchComponent. Its vtable slot 86 runs when a character's hand
//     lets go of it (rcx = torch, rdx = character), slot 90 when a character picks it up from the ground, slot 0
//     when it is deleted. Put away = let go, then that same torch is deleted within a few frames (~35 ms seen);
//     thrown / dropped = let go and it stays in the world.
#include <cstdint>

namespace inventory {
struct Result;
}

namespace torches {

// Finds the game's code by fingerprint and hooks it. False = the feature is off (logged); nothing else changes.
bool Install();
bool Available();

void Configure(bool enabled, bool popup);

// Every frame. `player` = the player's character (0 = none); `quiet` = no loading screen; `calm` = also no menu/shop
// (bag counts are only asked for then).
void Frame(uintptr_t player, bool quiet, bool calm);

// A loading screen started or a save was loaded: forget what was in flight.
void Reset(const char* why);

// Inventory job results; true if the result was one of ours.
bool OnResult(const inventory::Result& r);

// A message for the player (refused T), once; nullptr = none.
const char* TakeMessage();

}  // namespace torches
