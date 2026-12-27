#include "scene_steps.hpp"
#include "scene_motion.hpp"

namespace scene {

namespace {
constexpr uint16_t kSpeedMax = 0x0700, kSpeedMin = 0xF900;   // (signed 8.8 pixels a frame)
}

void accelerate(Task t) {
    const uint16_t speed = uint16_t(t.u16(kSpeed) + t.u16(kPull));
    const bool falling = speed & 0x8000;
    if (falling && speed < kSpeedMin) t.u16(kSpeed) = kSpeedMin;
    else if (!falling && speed >= kSpeedMax) t.u16(kSpeed) = kSpeedMax;
    else t.u16(kSpeed) = speed;
}

}  // namespace scene

namespace {
constexpr scene::Step kSteps[] = {
    {0x51E6, scene::accelerate},
};
}  // namespace
const scene::Steps scene::steps::kSceneMotion(kSteps);
