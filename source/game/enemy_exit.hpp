// The exit (0x80) and the shot of a Shooter (0xB2).
#pragma once
#include "enemies.hpp"

namespace enemy {

// The exit: the drift, the flash and the tile update, then its work.
class Exit : public Enemy {
public:
    using Enemy::Enemy;
    void update() const;
    // Opened, once its animation is over its cell gets back the tile under it.
    void finish_opening() const;
    // The first player, on a tile of code 1 and pressing up with the exit's cell 8 px
    // above it, is held on the centre of its own cell.
    void hold_player() const;
    // The exit opens: sound 0x4B once, then (not in worlds 1 and 3) 0x40 frames and sound
    // 0x71; then the move flags' bit 15 and the gate object's next animation.
    void open() const;
    // After the hold: an enemy that counts is alive: the opening starts over; a flame on
    // the exit (not on a boss stage) makes the gate flash and lets out the first hidden enemy.
    void release_hidden() const;
};

// A Shooter's shot: the tick, then a wall or tile 0x43 on its cell ends it
//; otherwise each object on its cell from the first enemy on: an awake one
// of a Kind with bits 8-11 ends it; an enemy that is not a gadget ends it (not a hidden
// Teleporter) and, unless hurt already, is struck if its type is below 0x1A or 0x24-0x28.
class Shot : public Enemy {
public:
    using Enemy::Enemy;
    void update() const;
};

}  // namespace enemy
