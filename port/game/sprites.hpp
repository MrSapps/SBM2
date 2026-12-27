// Drawing the objects: each frame the objects are put in order of their feet (the lowest on the
// screen is drawn first, in front), and the pieces of each one's picture become sprites.
//
// Replaces C0:20FA, C0:209F, C0:28A7, C0:2821 with 2869, C1:0F10, C1:4DBB with 4DCF / 4E1E, and C0:9C7B with
// everything it calls (C0:9CBC-9F8D, 9F8E, 9F9A, 9FFB-A0B8).
#pragma once
#include "objects.hpp"

namespace sprites {

// No sprites, every slot free.
void clear();
// The sprites go in the picture.
void send();
// C1:0F10  All live objects, the front ones first.
void draw_all();
// C1:4DBB  An enemy or an effect that is in use and not hidden: tiles from its own base tile.
void draw_enemy(const Object &o);
// C0:9C7B  A player or a carried thing. A player's tiles are copied to VRAM as its picture changes.
void draw_player(const Object &o);
// C0:2821  Battle: the player in front gets the first of the four blocks of sprite slots.
void share_out_player_slots();
// C0:28A7  Sorts a list that ends with 0xFFFF by its low bytes, the largest first.
void sort_by_low_byte(uint16_t *list);

// A sprite in the picture. `attributes`: bit 0 is the tile's ninth, 1-3 the palette, 4-5 the priority, 6-7 mirrored.
void put(video::Sprite &sprite, uint16_t x, uint16_t y, uint8_t tile, uint8_t attributes, bool large);

}  // namespace sprites
