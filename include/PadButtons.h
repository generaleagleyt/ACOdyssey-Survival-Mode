#pragma once
// Gamepad button names <-> button bits. The bits are XInput's (XINPUT_GAMEPAD wButtons), plus two of our own for
// the triggers, which XInput reports as 0-255 (pressed = above 30). Shared by the ACO Mod Menu and Survival Mode:
// keep both copies the same.
#include <cctype>
#include <string>

namespace padbuttons {

constexpr unsigned kLT = 0x10000, kRT = 0x20000;
constexpr int kTriggerPressed = 30;  // XINPUT_GAMEPAD_TRIGGER_THRESHOLD

struct Named {
    const char* name;
    unsigned bit;
};

// The first name of each button is the one written; the others are read too (PlayStation names, other spellings).
inline constexpr Named kNames[] = {
    {"A", 0x1000}, {"B", 0x2000}, {"X", 0x4000}, {"Y", 0x8000},
    {"LB", 0x0100}, {"RB", 0x0200}, {"LT", kLT}, {"RT", kRT},
    {"Back", 0x0020}, {"Start", 0x0010}, {"LS", 0x0040}, {"RS", 0x0080},
    {"DpadUp", 0x0001}, {"DpadDown", 0x0002}, {"DpadLeft", 0x0004}, {"DpadRight", 0x0008},
    {"View", 0x0020}, {"Select", 0x0020}, {"Share", 0x0020}, {"Menu", 0x0010}, {"Options", 0x0010},
    {"L3", 0x0040}, {"R3", 0x0080}, {"L1", 0x0100}, {"R1", 0x0200}, {"L2", kLT}, {"R2", kRT},
    {"Cross", 0x1000}, {"Circle", 0x2000}, {"Square", 0x4000}, {"Triangle", 0x8000},
    {"Up", 0x0001}, {"Down", 0x0002}, {"Left", 0x0004}, {"Right", 0x0008},
    {"PadUp", 0x0001}, {"PadDown", 0x0002}, {"PadLeft", 0x0004}, {"PadRight", 0x0008},
};

// "LB", "lb", "Dpad Down", "dpad-down"... -> its bit. "None" or "" -> 0. False = not a button name.
inline bool Parse(const std::string& text, unsigned& out) {
    std::string s;
    for (char c : text)
        if (c != ' ' && c != '_' && c != '-' && c != '\t') s += static_cast<char>(tolower(static_cast<unsigned char>(c)));
    out = 0;
    if (s.empty() || s == "none") return true;
    for (const Named& n : kNames) {
        std::string name;
        for (const char* p = n.name; *p; ++p) name += static_cast<char>(tolower(static_cast<unsigned char>(*p)));
        if (s == name) {
            out = n.bit;
            return true;
        }
    }
    return false;
}

// The written name of one button bit; 0 = "None".
inline const char* Name(unsigned bit) {
    if (!bit) return "None";
    for (const Named& n : kNames)
        if (n.bit == bit) return n.name;
    return "?";
}

// Button bits from XInput's numbers.
inline unsigned Bits(unsigned short buttons, unsigned char leftTrigger, unsigned char rightTrigger) {
    return buttons | (leftTrigger > kTriggerPressed ? kLT : 0u) | (rightTrigger > kTriggerPressed ? kRT : 0u);
}

}  // namespace padbuttons
