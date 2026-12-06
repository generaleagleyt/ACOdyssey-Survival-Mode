#pragma once
#include <windows.h>

#include <string>

#include "config.h"

namespace survival {
// Called once at startup. `dir` = the plugins folder. `perSaveAvailable` = save hooks installed.
// controlsEvent: the game's "the world transition is over" event is watched (it marks control coming back).
void Init(const Config& cfg, const std::wstring& dir, bool perSaveAvailable, bool controlsEvent);
// Called every frame from the overlay (render thread).
void Frame(float dt, HWND gameWindow);
// The ACO Mod Menu wrote a setting to Survival.ini (any thread); it is re-read on the next frame.
void SettingChanged(const char* section, const char* key);
}
