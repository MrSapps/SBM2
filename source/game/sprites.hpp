// Drawing the objects: each frame the objects are put in order of their feet (the lowest on the
// screen is drawn first, in front), and the pieces of each one's picture become sprites.
#pragma once
#include "objects.hpp"

namespace sprites {

// No sprites, every slot free.
void clear();
// The sprites go in the picture.
void send();
// All live objects, the front ones first.
void draw_all();
// An enemy or an effect that is in use and not hidden: tiles from its own base tile.
void draw_enemy(const Object &o);
// A player or a carried thing. A player's tiles are copied to tile memory as its picture changes.
void draw_player(const Object &o);
// Battle: the player in front gets the first of the four blocks of sprite slots.
void share_out_player_slots();
// Sorts a list that ends with 0xFFFF by its low bytes, the largest first.
void sort_by_low_byte(uint16_t *list);

// A sprite in the picture. `attributes`: bit 0 is the tile's ninth, 1-3 the palette, 4-5 the priority, 6-7 mirrored.
void put(video::Sprite &sprite, uint16_t x, uint16_t y, uint8_t tile, uint8_t attributes, bool large);

}  // namespace sprites
