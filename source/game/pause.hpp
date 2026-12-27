// The pause of a stage or a battle: any pad's start button holds the game until start is pressed again.
#pragma once

namespace pause {

// Looks at the pads, once a frame. While the game is held the frame does not go on: it waits here.
void check();
// A frame of the pause.
void go_on();

}  // namespace pause
