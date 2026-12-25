// What is special about the stages of a world, each frame: the magnets of world 1, the furnace of world 2,
// the belts of world 3, the second shuttle of world 4, the traps and the crumbling floor of world 5, and
// the colours that move in the background.
//
// Replaces C1:4281 with the routines of its table (C1:4474, 486A, 4A02, 4A16, 4B06) and everything they
// call: C1:42A5-4467 (colours), 44A1-44F5, 4897-4A01, 4A1F-4B05, 4B43-4DBA, and C0:3761 for a stage.
#pragma once
#include <cstdint>

namespace stage_world {

// C1:4281  One frame.
void update();

// C1:408C  World 5: the player stands on floor that crumbles once it has left it.
void step_on_crumbling_floor(uint16_t cell);
// C1:4134  World 5: the trap on `cell` has gone off.
void trap_has_sprung(uint16_t cell);

}  // namespace stage_world
