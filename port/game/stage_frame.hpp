// A frame of a stage (docs/restructure-plan.md): so far the part of the player.
#pragma once

namespace stage_frame {

// The lists for this frame are made, and the player acts: first it waits for the stage's entrance
// to be over, then the floor, the world's machinery, its motion and its bombs.
void update_player();

}  // namespace stage_frame

// Hook-table adapter (game.c).
