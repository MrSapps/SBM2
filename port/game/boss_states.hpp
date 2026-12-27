// The bosses' states: which function runs for the code that a record of the boss list holds (boss_engine.hpp).
#pragma once
#include <cstdint>

namespace boss_states {

void run(uint16_t code, uint16_t record);
// The setup of the record's boss goes on with its tile block number `block`.
void set_up(uint16_t record, unsigned block);

}  // namespace boss_states
