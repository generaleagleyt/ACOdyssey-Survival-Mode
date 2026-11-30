#pragma once
// Keeping chosen key and mouse-button presses away from the game (Energy effects: too tired to sprint, too
// exhausted to fight). ACO reads keyboard and mouse through Windows raw input (GetRawInputData); the plugin
// filters what that call hands back. Only presses are dropped, never releases, so nothing gets stuck held.
#include <vector>

namespace input {

// Hooks user32!GetRawInputData. False = blocking keys is off (logged).
bool Install();

// The keys / mouse buttons (Windows virtual-key codes, VK_LBUTTON etc.) whose presses the game must not see.
// An empty list blocks nothing. Cheap; call whenever the wanted list may have changed.
void SetBlocked(const std::vector<int>& vks);

// Since the last call: raw keyboard and mouse events the game read, and presses dropped.
struct Stats {
    int keyboard = 0, mouse = 0, blocked = 0;
};
Stats TakeStats();

}  // namespace input
