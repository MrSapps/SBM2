// What the champion screen shows: see champion_crowd.cpp.
#pragma once
#include "scene_record.hpp"

namespace champion {

using scene::Task;

// The sounds of the crowd.
void cheer(Task t);
// The bomber of player `n` + 1.
template <unsigned n> void bomber(Task t);
void confetti(Task t);

}  // namespace champion
