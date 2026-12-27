// What a scene puts in the picture each frame: the turned and zoomed plane, where the layers are, the sprites, the
// brightness of its fades.
#pragma once
#include <cstdint>

namespace scene_screen {

// The screen black, also at the end of this frame.
void turn_off();
// The screen at the brightness its fade has come to.
void apply_fade();
// The matrix, the centre and the settings of the plane.
void write_plane();
// The plane's matrix: turned by `degrees` (below 360), and `scale` times as many of its points in a pixel (0x100 = as it
// is).
void turn_plane(uint16_t scale, uint16_t degrees);
// Where the two backgrounds are.
void write_scroll();
// Every sprite of the buffer off the screen.
void clear_sprites();

}  // namespace scene_screen
