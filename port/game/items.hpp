// Things a blast meets on the floor (docs/restructure-plan.md, module "items"): the panels that
// flip when a flame leaves their cell, the bombs a flame sets off, the items and traps it burns.
// Magnets live in magnet.hpp, bombs in bombs.hpp.
//
// Replaces C1:2282 (gold panels), C1:22F3 (the switch panel), C0:EFD3 (flame meets a bomb) and
// C0:EF44 (flame meets an item / trap).
#pragma once
#include <cstdint>

namespace bombs { class Bomb; }


namespace items {

// A flame has left `cell`: the switch panel and the gold panels on it flip (C1:22F3, C1:2282).
void flame_left_cell(uint16_t cell);

// A flame reaches the bomb standing on graphics cell `gfx`: it goes off in two ticks (chain
// reaction), and the bomb's flame list `opposite_list` (offset in the bomb object; the one that
// points back at the flame) is cut so it does not burn twice. C0:EFD3.
void flame_meets_bomb(uint16_t gfx, uint16_t opposite_list);

// A flame reaches an item (tile type 4), a trap (0x0B) or a bomb frame (2) at `cell`, whose
// graphics cell is `gfx`; `source` is the exploding bomb. A trap turns
// into an item first. The cell's burn animation is queued (up to 32 at a time). C0:EF44.
void flame_meets_item(uint16_t type, uint16_t cell, uint16_t gfx, bombs::Bomb source);

// C1:2811  A flame reaches a push block on `cell`: it starts sliding one cell on in the flame's
// direction (`dir` 0-3: right, left, down, up; `step` the cell offset of one step), unless the
// cell beyond is taken (C1:27D5).
void push_block(uint16_t cell, uint16_t dir, uint16_t step);

// C1:28CD  A flame over an ember tile (outside battle): an ember object appears there.
void flame_over_ember(uint16_t cell);

}  // namespace items
