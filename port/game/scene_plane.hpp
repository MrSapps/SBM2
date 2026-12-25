// The turned and zoomed plane (mode 7) the intro's banner, the lottery's wheel and the ending's wheel and credits are
// drawn on: the screen modes they switch to, and the words the scene keeps for the matrix (scene_screen.hpp sends them).
#pragma once
#include <cstdint>

namespace scene_plane {

// The screen is in mode 7, no colour math, no sub screen.
void enter();
// The colour math off, as the title and the plane's screens want it.
void colour_math_off();
// The sprites' sizes and tile base ($2101).
void set_sprite_sizes(uint8_t value);

// The matrix as a pure zoom (nothing turned) of `scale` ($100 = as it is) about the point (x, y) of the plane.
void zoom_about(uint16_t scale, uint16_t x, uint16_t y);
// Only the zoom: both diagonal words.
void set_zoom(uint16_t scale);
// The centre of the plane.
void centre_at(uint16_t x, uint16_t y);
// The plane's settings word ($7F4010; its low byte goes to $211A) and the scale and angle the matrix was last turned by.
void set_settings(uint16_t settings);
void set_turn(uint16_t scale, uint16_t angle);

}  // namespace scene_plane
