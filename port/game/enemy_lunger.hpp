// The lunger (0x92): a walker that lunges every 192 frames; a player 1-3 cells ahead gets a flame.
#pragma once
#include "enemies.hpp"

namespace enemy {

class Lunger : public Enemy {
public:
    using Enemy::Enemy;
    // The frame: the lunge; when it is not busy with it, the generic walker.
    void update() const;
    // Count 192 frames, then lunge from the centre of a cell. True: it lunges (a frame of
    // it, or the start).
    bool lunge_tick() const;
    // Start the lunge: the animation and the cell step of its heading, stopped on the
    // cell's centre, immune (its hit points kept in `kept_hit_points`), the counts cleared.
    void start_lunge() const;
    // A frame of the lunge: the strike until the animation is over, then the lunge ends
    // (the hit points back, the walking animation) and the struck cell gets its tile back. True: it
    // ended.
    bool lunge_frame() const;
    // In frames 0x3E-0x54 of the lunge, a player 1-3 cells ahead gets a flame on its cell
    // (the tile there kept in `struck_tile`, the cell in `struck_cell`; once).
    void strike() const;
};

}  // namespace enemy
