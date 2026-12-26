// The end of a boss: the death blast with its sparks, and the white-out after it.
#pragma once
#include <cstdint>

#include "boss.hpp"

// The death blast every boss starts when it is beaten: for a while it makes sparks at random
// spots round the body, within the area its +$30 pointer names (four words: the range and the
// offset of x, then of y).
class Explosion : public Boss {
public:
    enum class Phase : uint8_t { Start, Burst };
    using Boss::Boss;
    void start() const;
    void burst() const;
    // C:A920  The final boss breaks up while it moves: the blast stays with it.
    void follow() const;

private:
    void enter(Phase p) const;
};

// One spark of the blast: a short animation, then gone.
class ExplosionSpark : public Boss {
public:
    enum class Phase : uint8_t { Appear, Burn };
    using Boss::Boss;
    void appear() const;
    void burn() const;

private:
    void enter(Phase p) const;
};

// The white-out after a boss is gone: plays two animations, blinks, and ends the boss music. Each
// boss has its own look (the dropper's flash places itself where the head died; the robot's is
// placed by the robot).
class DeathFlash : public Boss {
public:
    enum class Phase : uint8_t { Appear, First, Second };
    struct Look {
        uint8_t layer, sheet;                 // the sprite layer and sheet
        uint16_t first_script, second_script; // the animations (bank $C7)
        bool at_rest_position;                // starts where the controller's body died ($1A)
        uint16_t states[3];                   // the three routines (the phases)
        bool ends_music = true;               // the fight's music is replaced at the end (not on 3-8)
    };
    DeathFlash(uint16_t record, const Look &look) : Boss(record), look_(look) {}
    void appear() const;
    void first() const;
    void second() const;

private:
    wram::Ref<uint16_t> blink_timer() const { return u16(0x22); }
    void enter(Phase p) const;
    const Look &look_;
};
