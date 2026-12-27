// The colours of the scenes and the bosses that change slowly: each of the 16 palettes can fade to 16 other
// colours, a step every few frames.
#pragma once
#include <cstdint>

namespace palette_fades {

// No fades running.
void reset();
// `palette` starts to fade to the colours at `to`. Speed 0 is the fastest (done in a frame),
// from 6 on the steps come rarer and rarer.
void start(uint8_t palette, uint32_t to, uint8_t speed);
void start(uint8_t palette, const uint16_t (&to)[16], uint8_t speed);
// Once a frame.
void step();

}  // namespace palette_fades
