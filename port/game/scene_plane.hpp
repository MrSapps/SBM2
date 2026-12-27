// The turned and zoomed plane the intro's banner, the lottery's wheel and the ending's wheel and credits are
// drawn on, and the words the scene keeps for its matrix (scene_screen.hpp puts them in the picture).
#pragma once
#include <cstdint>

namespace scene_plane {

// The plane is shown in place of the layers, and nothing is blended.
void enter();
void blend_nothing();
// Sprites of 8 and 16 pixels, or big ones of 16 and 32.
void set_sprites(bool big);

// The matrix as a pure zoom (nothing turned) of `scale` ($100 = as it is) about the point (x, y) of the plane.
void zoom_about(uint16_t scale, uint16_t x, uint16_t y);
// Only the zoom: both diagonal words.
void set_zoom(uint16_t scale);
// The centre of the plane.
void centre_at(uint16_t x, uint16_t y);
// The plane's settings word ($7F4010; bits 6-7: what is beyond its edges) and the scale and angle the matrix was last turned by.
void set_settings(uint16_t settings);
void set_turn(uint16_t scale, uint16_t angle);

}  // namespace scene_plane
