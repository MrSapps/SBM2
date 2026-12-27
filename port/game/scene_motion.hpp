// What flies in a scene: the winner's bomber and the confetti.
#pragma once
#include <cstdint>

namespace scene {

// In 256ths of a pixel a frame, with a sign.
struct Flight {
    uint16_t speed;
    uint16_t pull;      // what the speed grows by every frame
};

// The speed grows by the pull, up to 7 pixels a frame either way.
void accelerate(Flight &flight);

}  // namespace scene
