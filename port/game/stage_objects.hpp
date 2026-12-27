// The objects a stage starts with: its enemies, and the exit.
#pragma once

namespace stage {

// Every object of the stage's list, with its tiles and its palette.
void spawn_level_objects();
// The exit gate waits under its block.
void place_exit_gate();

}  // namespace stage
