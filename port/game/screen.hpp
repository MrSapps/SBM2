// What the PPU is told about the screen (docs/restructure-plan.md, "Core module plan"): which layers
// show and how they mix, the windows, the scroll positions, the brightness.
//
// Replaces C0:0000 / 0072 / 0104 with C0:01A4 / 01C9 (the scene of a play frame), C0:159E (scroll
// registers), C0:0940 / 096C / 0E88 (the round window), C0:F02A (the screen modes), C0:0C36 and
// C0:0BD6 (the fades).
#pragma once
#include <cstdint>

namespace core {

// The layers on the main and the sub screen and how the two are mixed ($212C, 212D, 2130-2132).
struct LayerMix { uint8_t main, sub, window, math, fixed_colour; };

class Screen {
public:
    // C0:F02A  One of the screen's modes: the values of ten PPU registers, from ROM.
    static void set_mode(uint16_t mode);
    // C0:0000  Every play frame: the layers of the world. Worlds 2 and 5 have two backgrounds and show
    // the second while the furnace burns / the light is off.
    static void show_world();
    // C0:159E  Every frame's NMI: the scroll positions, unless the game mode holds the map. Returns
    // whether it wrote them.
    static bool write_scroll();
    // C0:096C  The window a stage starts and ends behind (its edges come from a table, line by line).
    static void open_window();
    // C0:0940  No windows, no colour math, all layers off.
    static void close_window();
    // C0:0C36  A play frame of the fade-up: every third frame a step brighter.
    static void fade_up_step();
    // At full brightness.
    static bool is_lit();
};

}  // namespace core
