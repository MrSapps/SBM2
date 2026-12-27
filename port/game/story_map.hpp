// The map of the five worlds, each with its castle: at the start of a new game, and after a world is won, when
// its castle burns down and the way to the next one appears.
//
// Replaces CC:2D5F - 37C9.
#pragma once
#include <cstdint>

namespace story_map {

// CC:37B5  The sky behind the map: a line up every other frame.
void scroll_sky();

// The fire's task, while its tiles go up.
void upload_second_blast_tiles(uint16_t record);
void start_fire(uint16_t record);

}  // namespace story_map
