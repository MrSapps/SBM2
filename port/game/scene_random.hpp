// The random numbers of the scenes and the bosses: a table of words and a counter that walks it.
#pragma once
#include <cstdint>

namespace scene_random {

// The next number, 16 bits.
uint16_t next();
// A number below `range` (up to 0x8000).
uint16_t below(uint16_t range);

}  // namespace scene_random
