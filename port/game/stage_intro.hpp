// A stage's introduction: its picture slides in from the right, stands in the middle for two seconds
// and slides out on the left.
//
// Replaces C1:0CE6 with C1:0D73, 0DE8, 0E6C and 0EC8.
#pragma once

namespace stage::intro {

// The steps: nothing for a boss's stage, else everything set up behind a dark screen, then the frames until the
// picture is gone and the screen dark again.
void start();
void prepare();
void run_frame();

// C1:0DE8  The picture's object.
void place_picture();
// C1:0EC8  The palette: the picture's colours, all else black.
void load_palette();
// C1:0D73  A frame of the slide; the screen has to be lit first.
void slide_picture();
// C1:0E6C  The picture's animation, and its sprites.
void draw_picture();

}  // namespace stage::intro
