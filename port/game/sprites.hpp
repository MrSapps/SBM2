// Drawing the objects: each frame the objects are put in order of their feet (the lowest on the
// screen is drawn first, in front), and the pieces of each one's picture go into the sprite buffer
// that the NMI copies to the PPU.
//
// Replaces C0:20FA, C0:209F, C0:28A7, C0:2821 with 2869, C1:0F10, C1:4DBB with 4DCF / 4E1E, and C0:9C7B with
// everything it calls (C0:9CBC-9F8D, 9F8E, 9F9A, 9FFB-A0B8).
#pragma once
#include "objects.hpp"

namespace sprites {

// C0:20FA  Every sprite off the screen, every slot free.
void clear();
// C0:209F  The sprite buffer to the PPU's sprite memory (in the NMI; the scenes have a channel of their own).
void upload(unsigned dma_channel = 4);
// C1:0F10  All live objects, the front ones first.
void draw_all();
// C1:4DBB  An enemy or an effect that is in use and not hidden: tiles from its own base tile.
void draw_enemy(const Object &o);
// C0:9C7B  A player or a carried thing. A player's tiles are copied to VRAM as its picture changes.
void draw_player(const Object &o);
// C0:2821  Battle: the player in front gets the first of the four blocks of sprite slots.
void share_out_player_slots();
// C0:28A7  Sorts the draw list by its low bytes, the largest first.
void sort_draw_list();

}  // namespace sprites
