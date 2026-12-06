#pragma once
// Gamepad combos: hold one button, press another (e.g. RS + DpadLeft = eat). ACO reads gamepads through XInput
// (it imports XInputGetState from xinput9_1_0.dll); the plugin reads the same pad and filters what XInput hands
// the game, so the second button of a combo never reaches the game while the combo is used.
// Button bits and names: include\PadButtons.h.
#include <vector>

namespace gamepad {

struct Combo {
    unsigned hold = 0;    // buttons that must be held (0 = none: the button alone)
    unsigned button = 0;  // the button pressed while holding
};

// Hooks XInputGetState in every XInput DLL the game loaded. False = no XInput found (logged).
bool Install();

// The combos whose second button the game must not see. `active` = combos work right now (not in a menu...);
// while not active nothing new is hidden, but a button already hidden stays hidden until it is let go
// (the game never sees half a press).
void SetCombos(const std::vector<Combo>& combos, bool active);

// The buttons held now on the first connected pad (0 = none, or no pad). Calls XInput: once per frame is fine.
unsigned Read();

}  // namespace gamepad
