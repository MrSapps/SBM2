// The two arrows beside the arena select's count; they are there from the start of the battle menu.
#pragma once
#include "scene_record.hpp"

namespace arena_select {

// Makes them blink; then the arrows themselves.
void start_blinking(scene::Task t);
void left_arrow(scene::Task t), right_arrow(scene::Task t);

}  // namespace arena_select
