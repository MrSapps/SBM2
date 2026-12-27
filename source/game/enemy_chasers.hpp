// The walkers that turn into chasers: they walk until they see the player or have been hit, then
// chase it for good (the chase itself is Enemy's, enemy_chase.cpp).
#pragma once
#include "enemies.hpp"

namespace enemy {

// 0x85: walks, looking through walls; once it has seen the player it chases.
class XRayChaser : public Enemy {
public:
    using Enemy::Enemy;
    void update() const;
};

// 0x82: walks; when it gets over a hit it chases at 1 px a frame.
class HurtChaser : public Enemy {
public:
    using Enemy::Enemy;
    void update() const;
};

// 0x93: as 0x85, getting faster as it is hit.
class QuickeningChaser : public Enemy {
public:
    using Enemy::Enemy;
    void update() const;
    // After each of its first three hits it is faster: 1, then 1.5 px a frame.
    void speed_up_after_hit() const;
};

// 0x8A / 0x97: the switch panel's state decides whether it chases or walks.
enum class SwitchParity { Even, Odd };
class SwitchChaser : public Enemy {
public:
    SwitchChaser(uint16_t p, SwitchParity parity) : Enemy(p), parity_(parity) {}
    // The frame.
    void update() const;
    // The panel changed: stop on the cell's centre and start over, at the
    // chaser's speed (1.25 px a frame) when the panel is on its parity, else the walker's (0.5),
    // with the matching look.
    void switch_ways() const;
    // Whether it chases now: the state it noted is on its parity.
    bool chases() const;

private:
    SwitchParity parity_;
};

}  // namespace enemy
