#include "input.h"

#include <windows.h>
#include <MinHook.h>

#include <atomic>
#include <cstdint>

#include "log.h"

namespace input {
namespace {

using GetRawInputDataFn = UINT(WINAPI*)(HRAWINPUT, UINT, LPVOID, PUINT, UINT);
GetRawInputDataFn g_orig = nullptr;

std::atomic<uint64_t> g_blocked[4];  // one bit per virtual-key code (256)
std::atomic<int> g_keyboard{0}, g_mouse{0}, g_dropped{0};

bool Blocked(unsigned vk) {
    return vk < 256 && (g_blocked[vk >> 6].load(std::memory_order_relaxed) >> (vk & 63) & 1) != 0;
}

// Mouse buttons: the raw-input "pressed" flag for each virtual-key code.
struct MouseButton {
    unsigned vk;
    USHORT down;
};
constexpr MouseButton kMouseButtons[] = {
    {VK_LBUTTON, RI_MOUSE_LEFT_BUTTON_DOWN},   {VK_RBUTTON, RI_MOUSE_RIGHT_BUTTON_DOWN},
    {VK_MBUTTON, RI_MOUSE_MIDDLE_BUTTON_DOWN}, {VK_XBUTTON1, RI_MOUSE_BUTTON_4_DOWN},
    {VK_XBUTTON2, RI_MOUSE_BUTTON_5_DOWN},
};

UINT WINAPI DetourGetRawInputData(HRAWINPUT h, UINT cmd, LPVOID data, PUINT size, UINT headerSize) {
    const UINT r = g_orig(h, cmd, data, size, headerSize);
    if (cmd != RID_INPUT || !data || r == static_cast<UINT>(-1) || r < sizeof(RAWINPUTHEADER)) return r;
    auto* ri = static_cast<RAWINPUT*>(data);
    if (ri->header.dwType == RIM_TYPEKEYBOARD && r >= sizeof(RAWINPUTHEADER) + sizeof(RAWKEYBOARD)) {
        g_keyboard.fetch_add(1, std::memory_order_relaxed);
        RAWKEYBOARD& k = ri->data.keyboard;
        if (!(k.Flags & RI_KEY_BREAK) && Blocked(k.VKey)) {
            // The game sees the key being released instead of pressed.
            k.Flags |= RI_KEY_BREAK;
            if (k.Message == WM_KEYDOWN) k.Message = WM_KEYUP;
            else if (k.Message == WM_SYSKEYDOWN) k.Message = WM_SYSKEYUP;
            g_dropped.fetch_add(1, std::memory_order_relaxed);
        }
    } else if (ri->header.dwType == RIM_TYPEMOUSE && r >= sizeof(RAWINPUTHEADER) + sizeof(RAWMOUSE)) {
        g_mouse.fetch_add(1, std::memory_order_relaxed);
        RAWMOUSE& m = ri->data.mouse;
        for (const MouseButton& b : kMouseButtons)
            if ((m.usButtonFlags & b.down) && Blocked(b.vk)) {
                m.usButtonFlags = static_cast<USHORT>(m.usButtonFlags & ~b.down);
                g_dropped.fetch_add(1, std::memory_order_relaxed);
            }
    }
    return r;
}

}  // namespace

bool Install() {
    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    void* target = user32 ? reinterpret_cast<void*>(GetProcAddress(user32, "GetRawInputData")) : nullptr;
    MH_STATUS st = MH_Initialize();
    if (!target || (st != MH_OK && st != MH_ERROR_ALREADY_INITIALIZED) ||
        MH_CreateHook(target, reinterpret_cast<void*>(&DetourGetRawInputData), reinterpret_cast<void**>(&g_orig)) != MH_OK ||
        MH_EnableHook(target) != MH_OK) {
        g_orig = nullptr;
        LOG("input: GetRawInputData could not be hooked; Energy can't block keys");
        return false;
    }
    LOG("input: GetRawInputData hooked (keys can be kept from the game)");
    return true;
}

void SetBlocked(const std::vector<int>& vks) {
    uint64_t bits[4] = {};
    for (int vk : vks)
        if (vk > 0 && vk < 256) bits[vk >> 6] |= uint64_t(1) << (vk & 63);
    for (int i = 0; i < 4; ++i) g_blocked[i].store(bits[i], std::memory_order_relaxed);
}

Stats TakeStats() {
    Stats s;
    s.keyboard = g_keyboard.exchange(0);
    s.mouse = g_mouse.exchange(0);
    s.blocked = g_dropped.exchange(0);
    return s;
}

}  // namespace input
