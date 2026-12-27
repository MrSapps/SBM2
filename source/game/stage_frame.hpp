// The player's part of a stage's frame.
#pragma once

namespace stage_frame {

// The lists for this frame are made, and the player acts: first it waits for the stage's entrance
// to be over, then the floor, the world's machinery, its motion and its bombs.
void update_player();

}  // namespace stage_frame

// Hook-table adapter (game.c).
