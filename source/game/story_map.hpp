// The map of the five worlds, each with its castle: at the start of a new game, and after a world is won, when
// its castle burns down and the way to the next one appears.
#pragma once
#include <cstdint>

#include "scene_record.hpp"

namespace story_map {

// The sky behind the map: a line up every other frame.
void scroll_sky();

// Parts of the map that the intro and the ending show too: the blinking lights of three castles, the last castle.
void castle1_lights(scene::Task t), castle2_lights(scene::Task t), castle5_lights(scene::Task t);
void last_castle_burns(scene::Task t);

// The fire's task, while its tiles go up.
void upload_second_blast_tiles(uint16_t task);
void start_fire(uint16_t task);

}  // namespace story_map
