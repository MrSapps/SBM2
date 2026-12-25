// The random numbers of the scenes and the bosses (CC bank): a table of words and a counter that walks it.
//
// Replaces CC:5A92 and CC:5A61.
#pragma once
#include <cstdint>

namespace scene_random {

// CC:5A92  The next number, 16 bits.
uint16_t next();
// CC:5A61  A number below `range` (up to $8000).
uint16_t below(uint16_t range);

}  // namespace scene_random
