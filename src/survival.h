#pragma once
#include <windows.h>

#include <string>

#include "config.h"

namespace survival {
// Called once at startup. `dir` = the plugins folder. `perSaveAvailable` = save hooks installed.
void Init(const Config& cfg, const std::wstring& dir, bool perSaveAvailable);
// Called every frame from the overlay (render thread).
void Frame(float dt, HWND gameWindow);
}
