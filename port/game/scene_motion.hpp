// How the scenes' tasks speed up (CC:51E6). The winner's bomber and the confetti fly with it.
#pragma once
#include "scene.hpp"

namespace scene {

// The task's own fields: its speed grows by its pull every frame.
constexpr uint16_t kPull = 0x2C, kSpeed = 0x2E;

// CC:51E6  The speed grows by the pull, at most 7 pixels a frame either way.
void accelerate(Task t);

}  // namespace scene

extern "C" void Scene_Accelerate(void);
