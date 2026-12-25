// A frame of a stage (docs/restructure-plan.md): so far the part of the player.
//
// Replaces C1:3CE7 with C1:3C7F and 3D54.
#pragma once

namespace stage_frame {

// C1:3CE7  The lists for this frame are made, and the player acts: first it waits for the stage's entrance
// to be over, then the floor, the world's machinery, its motion and its bombs.
void update_player();

}  // namespace stage_frame

// Hook-table adapter (game.c).
extern "C" void StageFrame_UpdatePlayer(void);
