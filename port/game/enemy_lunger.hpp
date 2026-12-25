// The lunger ($92): a walker that lunges every 192 frames; a player 1-3 cells ahead gets a flame.
#pragma once
#include "enemies.hpp"

namespace enemy {

class Lunger : public Enemy {
public:
    using Enemy::Enemy;
    // C1:BDD9  The frame: the lunge; when it is not busy with it, the generic walker.
    void update() const;
    // C1:BE1E  Count 192 frames, then lunge from the centre of a cell. True: it lunges (a frame of
    // it, or the start).
    bool lunge_tick() const;
    // C1:BF59  Start the lunge: the animation and the cell step of its heading, stopped on the
    // cell's centre, immune (its hit points kept in +$BB), the counts cleared.
    void start_lunge() const;
    // C1:BEDF  A frame of the lunge: the strike until the animation is over, then the lunge ends
    // (the hit points back, the walking animation) and the struck cell gets its tile back. True: it
    // ended.
    bool lunge_frame() const;
    // C1:BE71  In frames $3E-$54 of the lunge, a player 1-3 cells ahead gets a flame on its cell
    // (the tile there kept in +$DC, the cell in +$DE; once).
    void strike() const;
};

}  // namespace enemy
