#pragma once
// Effects on the player from low meters. For now: how much damage the player deals.
// The two damage spots come from the public AC Odyssey 1.5.6 cheat table ("Damage multiplier >
// Player"), checked on the exe: see the developer notes.

namespace effects {

// Finds the damage code. False = damage effects are off (meters still work).
bool Init();

// Damage the player deals, as a factor (1 = normal). Cheap to call every frame.
void SetDamageFactor(float factor);

// How much of each adrenaline gain is kept (1 = normal, 0.5 = half). Spending is never changed.
void SetAdrenalineFactor(float factor);

}  // namespace effects
