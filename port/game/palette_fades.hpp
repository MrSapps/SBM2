// The colours of the scenes and the bosses that change slowly: each of the 16 palettes can fade to 16 other
// colours, a step every few frames.
//
// Replaces CC:E95E, E998, E7AF, E7D4, E88A, E90F.
#pragma once
#include <cstdint>

namespace palette_fades {

// CC:E95E  No fades running.
void reset();
// CC:E998  `palette` starts to fade to the colours at `to`. Speed 0 is the fastest (done in a frame),
// from 6 on the steps come rarer and rarer.
void start(uint8_t palette, uint32_t to, uint8_t speed);
void start(uint8_t palette, const uint16_t (&to)[16], uint8_t speed);
// CC:E7AF  Once a frame.
void step();

}  // namespace palette_fades
