// The 2-8 boss: a head that travels and throws bombs out of its mouth; the bombs, their markers and puffs, its face.
#pragma once
#include <cstdint>

#include "boss.hpp"

// The 2-8 boss: a head that floats between spots on the screen and, every time it settles, lets
// its mouth play a picture animation in which it throws bombs to the four sides. The bombs rise
// out of sight and come down again beside the player, ready to go off.
class BombDropper : public Boss {
public:
    enum class Phase : uint8_t {
        Intro,    // flickers in while the player is frozen
        Travel,   // floats towards the next spot
        Drop,     // the mouth animation; throws a bomb at four of its frames
        Hurt,     // the hurt flash
        Dying,    // blinks and throws blasts
        Fading,   // gone: waits for the stage to end
    };
    using Boss::Boss;

    // C:A9EE  The fight starts: like the sun's, the setup spans frames while the tile blocks
    // go to the video memory.
    static constexpr unsigned kTileBlocks = 6;
    static constexpr uint16_t kFirstState = 0xAB9C;
    static uint32_t upload_return(unsigned i);
    void prepare() const;
    void queue_tile_block(unsigned i) const;
    Child begin() const;

    void intro() const;
    void travel() const;
    void drop() const;
    void hurt() const;
    void dying() const;
    void fading() const;

private:
    // Velocity (8.8 pixels per frame), frames left of the move, the mouth animation (step and
    // frames left of it).
    wram::Ref<uint16_t> speed_x() const { return u16(0x28); }
    wram::Ref<uint16_t> speed_y() const { return u16(0x2A); }
    wram::Ref<uint16_t> travel_timer() const { return u16(0x34); }

    void enter(Phase p) const;
    void pick_spot() const;
    bool checks() const;
    void animate_mouth() const;
    void throw_bomb() const;
};

// A bomb the head throws: rises off the screen, waits there, comes down on a cell round the
// player (a marker shows where) and goes off at once.
class DroppedBomb : public Boss {
public:
    enum class Phase : uint8_t { Launch, Rise, Climb, Wait, Fall };
    using Boss::Boss;
    void launch() const;
    void rise() const;
    void climb() const;
    void wait() const;
    void fall() const;

private:
    // The wait before it comes down and the cell it picks (index into the offsets round the
    // player), both given by the head.
    wram::Ref<uint16_t> wait_extra() const { return u16(0x36); }
    wram::Ref<uint16_t> offset_pick() const { return u16(0x38); }
    wram::Ref<uint16_t> fall_timer() const { return u16(0x34); }
    wram::Ref<uint16_t> tries() const { return u16(0x3A); }
    void enter(Phase p) const;
    void pick_cell() const;
    void land() const;
};

// The marker where a dropped bomb will land, blinking until it has.
class DropMarker : public Boss {
public:
    enum class Phase : uint8_t { Appear, Blink };
    using Boss::Boss;
    void appear() const;
    void blink() const;

private:
    void enter(Phase p) const;
};

// The puff where a bomb is thrown from.
class LaunchPuff : public Boss {
public:
    enum class Phase : uint8_t { Appear, Burn };
    using Boss::Boss;
    void appear() const;
    void burn() const;

private:
    void enter(Phase p) const;
};

// The part of the head's picture that follows the controller.
class DropperFace : public Boss {
public:
    enum class Phase : uint8_t { Appear, Follow };
    using Boss::Boss;
    void appear() const;
    void follow() const;

private:
    void enter(Phase p) const;
};
