// The hash of all memory (sbm2 --check) and the bot still read the game's state where the original had it: goes with
// stage F of docs/pc-plan.md.
#pragma once
#include "game/state.hpp"

void write_old_layout(const GameState &state, uint8_t *memory);
