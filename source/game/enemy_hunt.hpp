// The hunt of a mini-boss (the update and what it calls): from the centre of each cell it heads for the player
// along the axis it is further away on, flees along a corridor out of blasts, and lays its bombs on the
// way. The state of the hunt is the stage's (one mini-boss at a time).
#pragma once
#include "enemies.hpp"

namespace enemy {

class Hunt : public Enemy {
public:
    using Enemy::Enemy;
    // Keep to the lane; at the centre of its target cell (or with a bomb or solid tile on
    // it) decide where to go, then count down to the next bomb while the way ahead is free.
    void step() const;
    // Forget the move and the hunt: the step, target and wait,
    // heading and pad, the cell words and the fields of its own.
    void reset() const;
    // Lay a bomb on its cell: not while it carries, with no bombs left, on a
    // tile with bit 6 or with an item or an object that occupies the cell.
    void lay_bomb() const;

private:
    // Unless cornered or fleeing, aim at the player; then escape (cornered), flee, go on
    // (the same heading) or turn to the heading it picked. A cornered one may lay a bomb first.
    void decide() const;
    // The headings towards the player along x and y; the one of the further axis (ties: y).
    void aim() const;
    // Towards the player on the further axis when that cell is free, else on the other;
    // neither: cornered (it stands), or fleeing when its cell is a bomb or in a blast.
    void pick_way() const;
    // Stop on the cell's centre in the standing animation of its heading.
    void stand_still() const;
    // Head one cell on: its animation, step and target, on its
    // cell's centre, the speed along the heading.
    void head(Heading heading) const;
    // Walled in on three sides (solid tiles, bombs): it lays a bomb.
    void corner_check() const;
    // Cornered: in a blast or on a bomb it flees; else it heads for the player along x,
    // or y, when that cell is free (its bomb count set to 1).
    void escape() const;
    // Fleeing: find a corridor out, or at the end of the one it walked take its side exit.
    void flee() const;
    // The corridors right, left, up and down; it walks the first that leads out (right,
    // left, down, up), else it stands, cornered.
    void find_corridor() const;
    // Turn into the side exit at the corridor's end.
    void take_side_exit() const;
    // Whether the next two cells ahead are blocked (a bomb, flame, solid tile or blast).
    bool way_blocked() const;
    // With the way ahead free, count down to the next bomb (`bomb_countdown`; reloaded from `bomb_interval`).
    void count_to_bomb() const;
};

}  // namespace enemy
