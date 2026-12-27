// The sprites of a boss's records: an animation is a script (the number of its frames, then for each frame the
// 24-bit address of its pieces and how long it shows), drawn into the sprite buffer at the record's place.
#pragma once
#include <cstdint>

#include "boss_record.hpp"

namespace boss_sprites {

void start_script(BossRecord &r, uint32_t script);
// Draws the frame. True when the script has ended (and starts again).
bool draw(BossRecord &r);
// The same, but behind the player when the record is above it on the screen.
bool draw_around_player(BossRecord &r);

}  // namespace boss_sprites
