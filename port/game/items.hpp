// Things a blast meets on the floor (docs/restructure-plan.md, module "items"): the panels that
// flip when a flame leaves their cell, the bombs a flame sets off, the items and traps it burns.
// Magnets live in magnet.hpp, bombs in bombs.hpp.
#pragma once
#include <cstdint>

namespace bombs {
class Bomb;
enum class Side;
}

namespace items {

// A flame has left `cell`: the switch panel and the gold panels on it flip.
void flame_left_cell(uint16_t cell);

// A flame reaches the bomb standing on graphics cell `gfx`: it goes off in two ticks (chain
// reaction), and its own flame that points back is cut, so that nothing burns twice.
void flame_meets_bomb(uint16_t gfx, bombs::Side opposite);

// A flame reaches an item (tile type 4), a trap (0x0B) or a bomb frame (2) at `cell`, whose
// graphics cell is `gfx`; `source` is the exploding bomb. A trap turns
// into an item first. The cell's burn animation is queued (up to 32 at a time).
void flame_meets_item(uint16_t type, uint16_t cell, uint16_t gfx, bombs::Bomb source);

// A flame reaches a push block on `cell`: it starts sliding one cell on in the flame's
// direction (`dir` 0-3: right, left, down, up; `step` the cell offset of one step), unless the
// cell beyond is taken.
void push_block(uint16_t cell, uint16_t dir, uint16_t step);

// A flame over an ember tile (outside battle): an ember object appears there.
void flame_over_ember(uint16_t cell);

}  // namespace items
