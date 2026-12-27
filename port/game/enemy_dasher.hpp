// The walkers that rest: the dasher (0x86) and the lurker (0x8B).
#pragma once
#include "enemies.hpp"

namespace enemy {

// 0x86: after 64 frames of standing it dashes up to 4 cells (towards the player in sight), then rests.
class Dasher : public Enemy {
public:
    using Enemy::Enemy;
    // The frame.
    void update() const;
    // Its first 64 frames (`dashed_cells` counts them) it stands still with no wait: true while
    // it counts.
    bool warming_up() const;
    // One step of a dash: it stops (and rests 128 frames, crouching) in front of a wall or
    // a bomb, after 4 cells, or at a cell whose next cell is not free.
    void dash_step() const;
    // Wait out the rest, then pick a direction: towards the player if it sees it (8
    // cells, walls and bombs block), else at random; a picked direction starts a new count of
    // cells. True: picked.
    bool pick_dash_direction() const;
};

// 0x8B: the generic walker that rests 0x500 frames wherever a move stopped, crouching for the last 0x20.
class Lurker : public Enemy {
public:
    using Enemy::Enemy;
    // The frame.
    void update() const;
    // When its rest is down to 0x20 frames (and it is not hurt) it crouches.
    void lurk_pose() const;
    // A step as the walker's, but a stop rests 0x500 frames in the rest pose.
    void lurk_step() const;
};

}  // namespace enemy
