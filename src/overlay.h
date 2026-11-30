#pragma once
#include <windows.h>

#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace overlay {
// Hooks IDXGISwapChain::Present/ResizeBuffers for DirectX 11 and calls `drawFn`
// once per frame inside an ImGui frame. `targetWindow` = the game window to draw on.
// `fontPath` = a .ttf file (empty or missing = ImGui's built-in font).
bool Install(HWND targetWindow, std::function<void(float dt, HWND hwnd)> drawFn, const std::wstring& fontPath);
void Uninstall();

// Reading the game's own picture at a few points (fractions of the screen), before the mod draws on it.
// The colours arrive a frame or two later (no waiting on the GPU). At most 4 points; empty = off.
void SetSamplePoints(const std::vector<std::pair<float, float>>& points);
// The latest colours read (0xRRGGBB, one per point). False = none yet, or the picture format isn't supported.
bool SampledColors(std::vector<unsigned>& out);
}
