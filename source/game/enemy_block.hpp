// The walkers that deal with soft blocks: the block layer (0x87) and the block passer (0x8E).
#pragma once
#include "enemies.hpp"

namespace enemy {

// 0x87: the generic walker; every third move it starts leaves a soft block behind.
class BlockLayer : public Enemy {
public:
    using Enemy::Enemy;
    // The frame: the generic walker, and lay_block() when it starts a move.
    void update() const;
    // Count the move it starts; on the third, an empty cell it stands in gets a soft block
    // (its graphics too) and the count starts over.
    void lay_block() const;
};

// 0x8E: only 0xC5 / 0xC6 and bombs stop it (and flames and other enemies the cell on); it heads for the
// player in sight.
class BlockPasser : public Enemy {
public:
    using Enemy::Enemy;
    // The frame.
    void update() const;
    // Aim at the next cell on unless one of those is there. True: it did.
    bool try_pass_on() const;
    // One step of a move, as the walker's step, with those blockers.
    void pass_step() const;
    // Pick a direction: towards the player in sight (8 cells, walls and bombs block),
    // else, once the wait is over, at random; a picked direction is noted at once.
    // True: picked.
    bool pick_pass_direction() const;
};

}  // namespace enemy
