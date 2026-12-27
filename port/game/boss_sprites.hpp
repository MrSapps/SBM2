// The sprites of a boss's records: an animation is a script (the number of its frames, then for each frame the
// 24-bit address of its pieces and how long it shows), drawn into the sprite buffer at the record's place.
//
// Replaces CC:E49E, E4BE, DCA5.
#pragma once
#include <cstdint>

#include "boss_record.hpp"

namespace boss_sprites {

// CC:E49E
void start_script(BossRecord &r, uint32_t script);
// CC:E4BE  Draws the frame. True when the script has ended (and starts again).
bool draw(BossRecord &r);
// CC:DCA5  The same, but behind the player when the record is above it on the screen.
bool draw_around_player(BossRecord &r);

}  // namespace boss_sprites
