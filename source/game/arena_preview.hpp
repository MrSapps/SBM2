// The arena select's picture of the arena, which changes with the count.
#pragma once
#include <cstdint>

#include "scene_record.hpp"

namespace arena_preview {

// The task changes the picture; then it goes on with what it has kept.
void change(scene::Task t);

// Where the preview's scroll goes for arena `arena`: its place in the table and `base` more.
void aim_scroll(uint16_t arena, uint16_t base);

// The task that sends the new arena's map up has sent a block.
void block_sent(uint16_t task);

}  // namespace arena_preview
