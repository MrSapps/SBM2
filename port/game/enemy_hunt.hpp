// The hunt of a mini-boss (C1:7755 and under it): from the centre of each cell it heads for the player
// along the axis it is further away on, flees along a corridor out of blasts, and lays its bombs on the
// way. The state of the hunt is the stage's (one mini-boss at a time).
#pragma once
#include "enemies.hpp"

namespace enemy {

class Hunt : public Enemy {
public:
    using Enemy::Enemy;
    // C1:7755  Keep to the lane; at the centre of its target cell (or with a bomb or solid tile on
    // it) decide where to go, then count down to the next bomb while the way ahead is free.
    void step() const;
    // C1:6B4D  Forget the move and the hunt: +$4A-$4E, +$6C/$6E, +$AC/$AE, +$BA-$BE, +$C0-$DF.
    void reset() const;
    // C1:80F1  Lay a bomb on its cell (C1:8184): not while it carries, with no bombs left, on a
    // tile with bit 6 or with an item or a type $29 object on the cell (C1:813D).
    void lay_bomb() const;

private:
    // C1:77D0  Unless cornered or fleeing, aim at the player; then escape (cornered), flee, go on
    // (the same heading) or turn to the heading it picked. A cornered one may lay a bomb first.
    void decide() const;
    // C1:7850  The headings towards the player along x and y; the one of the further axis (ties: y).
    void aim() const;
    // C1:78A4  Towards the player on the further axis when that cell is free, else on the other;
    // neither: cornered (it stands), or fleeing when its cell is a bomb or in a blast.
    void pick_way() const;
    // C1:79E2  Stop on the cell's centre in the standing animation of its heading.
    void stand_still() const;
    // C1:8290 / 82E1 / 8310 / 833F  Head one cell on: its animation, step and target, on its
    // cell's centre (C1:82BF), the speed along the heading (C1:640A).
    void head(Heading heading) const;
    // C1:7973  Walled in on three sides (solid tiles, bombs): it lays a bomb.
    void corner_check() const;
    // C1:7A1F  Cornered: in a blast or on a bomb it flees; else it heads for the player along x,
    // or y, when that cell is free (its bomb count set to 1).
    void escape() const;
    // C1:7B0D  Fleeing: find a corridor out, or at the end of the one it walked take its side exit.
    void flee() const;
    // C1:7B67  The corridors right, left, up and down; it walks the first that leads out (right,
    // left, down, up), else it stands, cornered.
    void find_corridor() const;
    // C1:7B34  Turn into the side exit at the corridor's end.
    void take_side_exit() const;
    // C1:8098  Whether the next two cells ahead are blocked (a bomb, flame, solid tile or blast).
    bool way_blocked() const;
    // C1:80D0  With the way ahead free, count down to the next bomb (+$EC; reloaded from +$EA).
    void count_to_bomb() const;
};

}  // namespace enemy
