// The arena select's picture of the arena, which changes with the count (CC:6295-6489).
#pragma once
#include <cstdint>

namespace arena_preview {

constexpr uint16_t kChange = 0x6295;   // the code that starts the change

// Where the preview's scroll goes for arena `arena`: its place in the table (CC:6523) and `base` more (the select's
// own look is $3E0, the change's $3E8).
void aim_scroll(uint16_t arena, uint16_t base);

// The task that sends the new arena's map up has sent a block.
void block_sent(uint16_t record);

}  // namespace arena_preview
