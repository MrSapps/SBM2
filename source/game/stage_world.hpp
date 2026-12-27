// What is special about the stages of a world, each frame: the magnets of world 1, the furnace of world 2,
// the belts of world 3, the second shuttle of world 4, the traps and the crumbling floor of world 5, and
// the colours that move in the background.
#pragma once
#include <cstdint>

namespace stage_world {

// One frame.
void update();

// World 5: the player stands on floor that crumbles once it has left it.
void step_on_crumbling_floor(uint16_t cell);
// World 5: the trap on `cell` has gone off.
void trap_has_sprung(uint16_t cell);

}  // namespace stage_world
