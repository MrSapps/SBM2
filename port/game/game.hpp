// The game as a whole, for the programs that run it (the PC version, the bot).
#pragma once

extern "C" {
#include "snes.h"
}
#include "input.hpp"
#include "video/picture.hpp"

namespace game {

// The game's state is in `machine` from now on, and it sets up `picture`: a program may run several copies, one at a
// time. (The picture does not decide anything: a copy of the state is complete without it.)
void use(Snes &machine, video::Picture &picture);
// Power on.
void start();
// The logic of a frame, up to where it waits for the picture.
void run_logic();
// The end of the frame: `input` is what the next one sees, and the picture is ready.
void end_frame(const core::Input &input);

}  // namespace game
