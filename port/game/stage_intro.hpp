// A stage's introduction: its picture slides in from the right, stands in the middle for two seconds
// and slides out on the left.
//
// Replaces C1:0CE6 with C1:0D73, 0DE8, 0E6C and 0EC8.
#pragma once

namespace stage::intro {

// C1:0DE8  The picture's object.
void place_picture();
// C1:0EC8  The palette: the picture's colours, all else black.
void load_palette();
// C1:0D73  A frame of the slide; the screen has to be lit first.
void slide_picture();
// C1:0E6C  The picture's animation, and its sprites.
void draw_picture();

}  // namespace stage::intro

extern "C" {
void StageIntro_Step(void);   // C1:0CE6, and where its waits end
void StageIntro_PlacePicture(void);
void StageIntro_LoadPalette(void);
void StageIntro_SlidePicture(void);
void StageIntro_DrawPicture(void);
}
