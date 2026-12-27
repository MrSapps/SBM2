// A game, and its state where the original's memory had it (old_layout.hpp): the bot still reads that. Goes with stage F of
// docs/pc-plan.md.
#pragma once
#include <cstddef>
#include <cstdint>

#include "game/state.hpp"

struct Machine {
    static constexpr size_t kMemory = 0x20000;

    GameState state;
    alignas(8) uint8_t wram[kMemory] = {};
};
