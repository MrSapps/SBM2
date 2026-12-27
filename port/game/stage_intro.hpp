// A stage's introduction: its picture slides in from the right, stands in the middle for two seconds
// and slides out on the left.
#pragma once

namespace stage::intro {

// The steps: nothing for a boss's stage, else everything set up behind a dark screen, then the frames until the
// picture is gone and the screen dark again.
void start();
void prepare();
void run_frame();

// The picture's object.
void place_picture();
// The palette: the picture's colours, all else black.
void load_palette();
// A frame of the slide; the screen has to be lit first.
void slide_picture();
// The picture's animation, and its sprites.
void draw_picture();

}  // namespace stage::intro
