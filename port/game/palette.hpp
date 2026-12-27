// The colours (docs/restructure-plan.md, "Core module plan"): a copy of the PPU's 256 colours in
// WRAM ($7E2420) that the stage setup fills, that a few effects change, and that every NMI sends
// up. It is 16 rows of 16 colours: rows 0-7 for the backgrounds, 8-15 for the sprites.
//
//   row 0        text                       row 8 + n     player n
//   row 1 + n    player n's status panel    rows 12-15    the stage's sprites
//   rows 2-7     the stage (battle: 6-7)
//   row 5        the status bar
//
// Replaces C0:0F2C (upload), C0:1582 (clear), C0:1446 with everything under it (C0:0F5E, 0FB0,
// 101C-12BE, 131C, 139E, 13D8, 140D, 1498 and the row copies C0:14DD / 14F4) and C0:0617 with the
// players' colours under it (C0:0676-08CF), C0:01A4 / 01C9 (the light of world 5).
#pragma once
#include <cstdint>

namespace core {

class Palette {
public:
    // The 16 colours at `source` go in a row.
    static void set_row(int row, uint32_t source);
    // C0:0F2C  Sends the 256 colours to the PPU (DMA channel 5; every NMI).
    static void send();
    // C0:1582  Makes all of the PPU's colours black (the copy in WRAM stays).
    static void blacken_screen();
    // C0:1446  Fills the copy for the stage that starts.
    static void load_stage();
    // C0:0617  Every other frame: the open exit's colour blinks, and so does a player with a disease.
    static void animate();
    // C0:01A4 / 01C9  The stage's colours with the light on or off (world 5); nothing when they are in
    // place already.
    static void set_light(bool on);
};

}  // namespace core
