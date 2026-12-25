// What a scene sends to the picture chip each frame, while the screen is off: the turned and zoomed plane, the
// scroll positions, the sprites, the brightness of its fades.
//
// Replaces CC:7235, 7241, 7731, 779A, 77CF, 7F0B with 7F33 - 814D and the plane's part of CC:0054.
#pragma once
#include <cstdint>

namespace scene_screen {

// CC:7235  The screen off, also for the vertical blank that comes in between.
void turn_off();
// CC:7241  The screen at the brightness its fade has come to.
void apply_fade();
// The matrix, the centre and the settings of the plane (mode 7).
void write_plane();
// CC:7F0B  The plane's matrix: turned by `degrees` (below 360), and `scale` times as many of its points in a
// pixel ($100 = as it is).
void turn_plane(uint16_t scale, uint16_t degrees);
// CC:7731  The scroll positions of the two backgrounds.
void write_scroll();
// CC:779A  The sprite buffer to the sprite memory.
void upload_sprites();
// CC:77CF  Every sprite of the buffer off the screen.
void clear_sprites();

}  // namespace scene_screen

// For the screens that are not converted yet: with the registers the originals leave.
extern "C" {
void SceneScreen_TurnOff(void);
void SceneScreen_ApplyFade(void);
void SceneScreen_WriteScroll(void);
void SceneScreen_UploadSprites(void);
void SceneScreen_ClearSprites(void);
}
