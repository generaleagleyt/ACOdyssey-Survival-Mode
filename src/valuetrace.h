#pragma once
// Research tool: a hardware "write trace" on one 4-byte value in game memory. When any game code writes it, the
// CPU stops that thread for a moment and we note which code it was (the call chain) and the registers, then let
// it carry on. Used to learn which game routine adds looted leather (animal body vs chest). Off unless
// [Debug] LootTrace=1.
#include <cstdint>
#include <string>
#include <vector>

namespace valuetrace {

constexpr int kSlots = 4;  // the CPU has 4 debug registers for this

// Traces `addr` (4 bytes) in trace slot `slot` (0-3) on every thread of the game; replaces that slot's earlier
// trace (addr 0 = clear the slot). False if it couldn't be set.
bool Arm(int slot, uintptr_t addr);
// Sets every slot again (threads the game started since get the traces too).
void Refresh();
// Stops tracing (all slots).
void Disarm();
// The address traced in `slot` (0 = none).
uintptr_t Armed(int slot);

struct Hit {
    int slot;                        // which trace fired
    int value;                       // the traced value just after the write
    unsigned thread;
    std::vector<std::string> frames; // "exe+0x2BDDE80", innermost first
    std::string regs;                // a few registers, for later digging
};
// Hits noted since the last call (at most 16 are kept between calls).
std::vector<Hit> TakeHits();

}  // namespace valuetrace
