// The exit ($80) and the shot of a Shooter ($B2).
#pragma once
#include "enemies.hpp"

namespace enemy {

// C1:947F  The exit: the drift, the flash and the tile update, then its work (C1:94F6).
class Exit : public Enemy {
public:
    using Enemy::Enemy;
    void update() const;
    // C1:9490  Opened, once its animation is over its cell gets back the tile under it.
    void finish_opening() const;
    // C1:94B1  The first player, on a tile of code 1 and pressing up with the exit's cell 8 px
    // above it, is held on the centre of its own cell.
    void hold_player() const;
    // C1:9601  The exit opens: sound $4B once, then (not in worlds 1 and 3) $40 frames and sound
    // $71; then the move flags' bit 15 and the gate object's next animation.
    void open() const;
    // C1:9518 (after the hold)  An enemy that counts is alive: the opening starts over; a flame on
    // the exit (not on a boss stage) makes the gate flash and lets out the first hidden enemy.
    void release_hidden() const;
};

// C1:BFD5  Type $B2, a Shooter's shot: the tick, then a wall or tile $43 on its cell ends it
// (C1:BFDE); otherwise each object on its cell from the first enemy on (C1:BFFD): an awake one
// of a Kind with bits 8-11 ends it; an enemy that is not a gadget ends it (not a hidden
// Teleporter) and, unless hurt already, is struck if its type is below $1A or $24-$28.
class Shot : public Enemy {
public:
    using Enemy::Enemy;
    void update() const;
};

}  // namespace enemy
