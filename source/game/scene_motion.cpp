#include "scene_motion.hpp"

#include <algorithm>

void scene::accelerate(Flight &flight) {
    constexpr int kFastest = 0x0700;
    const int speed = int16_t(flight.speed + flight.pull);
    flight.speed = uint16_t(std::max(-kFastest, std::min(speed, kFastest)));
}
