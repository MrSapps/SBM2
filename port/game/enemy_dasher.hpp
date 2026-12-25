// The walkers that rest: the dasher ($86) and the lurker ($8B).
#pragma once
#include "enemies.hpp"

namespace enemy {

// $86: after 64 frames of standing it dashes up to 4 cells (towards the player in sight), then rests.
class Dasher : public Enemy {
public:
    using Enemy::Enemy;
    // C1:664B  The frame.
    void update() const;
    // C1:6698  Its first 64 frames (+$BC counts them) it stands still with no wait: true while
    // it counts.
    bool warming_up() const;
    // C1:66B1  One step of a dash: it stops (and rests 128 frames, crouching) in front of a wall or
    // a bomb, after 4 cells, or at a cell whose next cell is not free.
    void dash_step() const;
    // C1:6751  Wait out the rest, then pick a direction: towards the player if it sees it (8
    // cells, walls and bombs block), else at random; a picked direction starts a new count of
    // cells. True: picked.
    bool pick_dash_direction() const;
};

// $8B: the generic walker that rests $500 frames wherever a move stopped, crouching for the last $20.
class Lurker : public Enemy {
public:
    using Enemy::Enemy;
    // C1:836E  The frame.
    void update() const;
    // C1:83B0  When its rest is down to $20 frames (and it is not hurt) it crouches.
    void lurk_pose() const;
    // C1:83E0  A step as C1:6366's, but a stop rests $500 frames in the rest pose.
    void lurk_step() const;
};

}  // namespace enemy
