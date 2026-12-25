// The objects a stage starts with: its enemies, and the exit.
//
// Replaces C1:2B33, 2B7C-2F2E (without 2EC4), C1:2A93-2ABF.
#pragma once

namespace stage {

// C1:2B33  Every object of the stage's list, with its tiles and its palette.
void spawn_level_objects();
// C1:2A93  The exit gate waits under its block.
void place_exit_gate();

}  // namespace stage

extern "C" void Stage_SpawnLevelObjects(void);
extern "C" void Stage_PlaceExitGate(void);
