// The jump pads of world 3 ($A0 / $E0): they catch the player standing on their centre, hold it for a
// moment and throw it 8 cells to the left or the right.
#pragma once
#include "enemies.hpp"

namespace enemy {

class JumpPad : public Enemy {
public:
    using Enemy::Enemy;
    // C1:A4FE  The frame.
    void update() const;
    // C1:A585  The thrown player came down on the landing cell (+$C2): it stands on its centre,
    // still, facing the way it flew; the pad is idle again. True: it landed.
    bool land_player() const;
    // C1:A603  Throw the player 8 cells right ($E0) or left ($A0), with the launch sound.
    void throw_player() const;
};

}  // namespace enemy
