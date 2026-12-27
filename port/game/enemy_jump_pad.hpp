// The jump pads of world 3 (0xA0 / 0xE0): they catch the player standing on their centre, hold it for a
// moment and throw it 8 cells to the left or the right.
#pragma once
#include "enemies.hpp"

namespace enemy {

class JumpPad : public Enemy {
public:
    using Enemy::Enemy;
    // The frame.
    void update() const;
    // The thrown player came down on the landing cell (`landing_cell`): it stands on its centre,
    // still, facing the way it flew; the pad is idle again. True: it landed.
    bool land_player() const;
    // Throw the player 8 cells right (0xE0) or left (0xA0), with the launch sound.
    void throw_player() const;
};

}  // namespace enemy
