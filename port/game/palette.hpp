// The colours (docs/restructure-plan.md, "Core module plan"): a copy of the picture chip's 256 colours in
// the work area that the stage setup fills, that a few effects change, and that every frame sends
// up. It is 16 rows of 16 colours: rows 0-7 for the backgrounds, 8-15 for the sprites.
//
//   row 0        text                       row 8 + n     player n
//   row 1 + n    player n's status panel    rows 12-15    the stage's sprites
//   rows 2-7     the stage (battle: 6-7)
//   row 5        the status bar
#pragma once
#include <cstdint>

namespace core {

class Palette {
public:
    // The 16 colours at `source` go in a row.
    static void set_row(int row, uint32_t source);
    // Sends the 256 colours to the picture chip (every frame).
    static void send();
    // Makes all of the picture chip's colours black (the copy stays).
    static void blacken_screen();
    // Fills the copy for the stage that starts.
    static void load_stage();
    // Every other frame: the open exit's colour blinks, and so does a player with a disease.
    static void animate();
    // The stage's colours with the light on or off (world 5); nothing when they are in
    // place already.
    static void set_light(bool on);
};

}  // namespace core
