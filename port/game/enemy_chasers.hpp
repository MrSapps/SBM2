// The walkers that turn into chasers: they walk until they see the player or have been hit, then
// chase it for good (the chase itself is Enemy's, enemy_chase.cpp).
#pragma once
#include "enemies.hpp"

namespace enemy {

// $85: walks, looking through walls; once it has seen the player it chases (C1:8A8F).
class XRayChaser : public Enemy {
public:
    using Enemy::Enemy;
    void update() const;
};

// $82: walks; when it gets over a hit it chases at 1 px a frame (C1:8B35).
class HurtChaser : public Enemy {
public:
    using Enemy::Enemy;
    void update() const;
};

// $93: as $85, getting faster as it is hit (C1:CAEF).
class QuickeningChaser : public Enemy {
public:
    using Enemy::Enemy;
    void update() const;
    // C1:CB92  After each of its first three hits it is faster: 1, then 1.5 px a frame.
    void speed_up_after_hit() const;
};

// $8A / $97: the switch panel's state ($7E5AAC) decides whether it chases or walks.
enum class SwitchParity { Even, Odd };
class SwitchChaser : public Enemy {
public:
    SwitchChaser(uint16_t p, SwitchParity parity) : Enemy(p), parity_(parity) {}
    // C1:B85A / B81B  The frame.
    void update() const;
    // C1:B9D1 / B937  The panel changed: stop on the cell's centre and start over, at the
    // chaser's speed (1.25 px a frame) when the panel is on its parity, else the walker's (0.5),
    // with the matching palette bytes (+$93-95 / +$96-98 to +$90-92).
    void switch_ways() const;
    // Whether it chases now: the state it noted is on its parity.
    bool chases() const;

private:
    SwitchParity parity_;
};

}  // namespace enemy
