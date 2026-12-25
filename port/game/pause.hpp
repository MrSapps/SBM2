// The pause of a stage or a battle: any pad's start button holds the game until start is pressed again.
//
// Replaces C1:0971 with C1:09C3, 0A04, 0A4E, 0A98, 0AE2 and 0B2C. The pause is a loop inside the
// frame: a frame's wait, the pads, and the question again.
#pragma once

namespace pause {

// C1:0971 up to its wait: looks at the pads, once a frame. True while the game is held.
bool update();

}  // namespace pause
