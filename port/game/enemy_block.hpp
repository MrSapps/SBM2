// The walkers that deal with soft blocks: the block layer ($87) and the block passer ($8E).
#pragma once
#include "enemies.hpp"

namespace enemy {

// $87: the generic walker; every third move it starts leaves a soft block behind.
class BlockLayer : public Enemy {
public:
    using Enemy::Enemy;
    // C1:CD70  The frame: the generic walker, and lay_block() when it starts a move.
    void update() const;
    // C1:CDB2  Count the move it starts; on the third, an empty cell it stands in gets a soft block
    // (its graphics too) and the count starts over.
    void lay_block() const;
};

// $8E: only $C5 / $C6 and bombs stop it (and flames and other enemies the cell on); it heads for the
// player in sight.
class BlockPasser : public Enemy {
public:
    using Enemy::Enemy;
    // C1:CBE7  The frame.
    void update() const;
    // C1:CD39  Aim at the next cell on unless one of those is there. True: it did.
    bool try_pass_on() const;
    // C1:CC2D  One step of a move, as C1:6366 with those blockers.
    void pass_step() const;
    // C1:CC87  Pick a direction: towards the player in sight (8 cells, walls and bombs block),
    // else, once the wait is over, at random; a picked direction is noted at once (C1:64FE).
    // True: picked.
    bool pick_pass_direction() const;
};

}  // namespace enemy
