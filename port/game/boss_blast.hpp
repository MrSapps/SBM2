// The end of a boss: the death blast with its sparks, and the white-out after it.
#pragma once
#include <cstdint>

#include "boss.hpp"
#include "data.hpp"

// The death blast every boss starts when it is beaten: for a while it makes sparks at random
// spots round the body, within the area its +$30 pointer names (four words: the range and the
// offset of x, then of y).
class Explosion : public Boss {
public:
    using Boss::Boss;
    void start() const;
    void burst() const;
    // C:A920  The final boss breaks up while it moves: the blast stays with it.
    void follow() const;
};

// One spark of the blast: a short animation, then gone.
class ExplosionSpark : public Boss {
public:
    using Boss::Boss;
    void appear() const;
    void burn() const;
};

// The white-out after a boss is gone: plays two animations, blinks, and ends the boss music. Each
// boss has its own look (the dropper's flash places itself where the head died; the robot's is
// placed by the robot).
struct DeathFlashLook {
    uint8_t layer, sheet;
    data::Ref first_script, second_script;    // the animations
    bool at_rest_position;                    // starts where the body died
    bool ends_music = true;                   // the fight's music is replaced at the end (not on 3-8)
};
class DeathFlash : public Boss {
public:
    using Boss::Boss;
    void appear() const;
    void first() const;
    void second() const;
};
