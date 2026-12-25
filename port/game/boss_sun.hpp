// The sun (stages 1-7 and 3-7): its body, the sparks it throws, its glow and flare, arms and hands.
#pragma once
#include <cstdint>

#include "boss.hpp"

// The sun: floats along a fixed beat, stops to strike when the player stands beside it, throws
// sparks once it is hurt, and goes down in a flash. Its hands (CC:A1A2...) are separate records.
class SunBoss : public Boss {
public:
    enum class Phase : uint8_t {
        Intro,      // flickers in while the player is frozen
        Walk,       // 1 px/frame along the facing for a while
        TurnPause,  // stands still, then turns around
        Strike,     // stops for the hands to strike the player beside it
        Hurt,       // took a hit: the hurt flash
        Dying,      // blinks and throws sparks
        Fading,     // gone: waits for the stage to end
    };

    using Boss::Boss;

    // One state routine each (hooked at the address the game stores for the phase).
    void intro() const;
    void walk() const;
    void turn_pause() const;
    void strike() const;
    void hurt() const;
    void dying() const;
    void fading() const;

    // What the parts of the sun follow: the side the player was seen on (a Side bit) and the
    // frames of the strike left.
    // C:97F0  The fight starts (the stage gives the body this as its first state): the player is
    // frozen, the colours and the picture the parts need are set up, and the tile blocks go to
    // the video memory one by one (the ROM routine that does it waits for a vertical blank, so
    // the setup spans frames: `prepare`, then `queue_tile_block(i)` + the upload for each
    // block, then `begin`).
    static constexpr unsigned kTileBlocks = 9;
    static constexpr uint16_t kFirstState = 0x9A85;
    static uint32_t upload_return(unsigned i);
    void prepare() const;
    void queue_tile_block(unsigned i) const;
    // Makes the glow, the flare, the hands and the arms and starts the intro; returns the last
    // child made.
    Child begin() const;

    wram::Ref<uint16_t> seen_side() const { return u16(0x32); }
    wram::Ref<uint16_t> strike_timer() const { return u16(0x36); }
    bool in_phase(Phase p) const;

private:
    // Frames left of: the walk, the strike, the cooldown before the next strike; and the
    // pause / intro / death countdown. `seen_side`: the player was seen left (1) / right (2).
    wram::Ref<uint16_t> walk_timer() const { return u16(0x34); }
    wram::Ref<uint16_t> strike_cooldown() const { return u16(0x38); }
    wram::Ref<uint16_t> phase_timer() const { return u16(0x3A); }

    void enter(Phase p) const;
    // The checks every phase but the intro runs; true when the body was hit.
    bool checks() const;
    void take_hit() const;
    void start_dying() const;
    void watch_for_player() const;
    bool sees_player() const;
    void spawn_sparks() const;
};

// A spark the sun throws around itself: appears at a random spot near it, burns, vanishes.
class SunSpark : public Boss {
public:
    enum class Phase : uint8_t { Appear, Burn };
    using Boss::Boss;
    void appear() const;
    void burn() const;

private:
    void enter(Phase p) const;
};

// Hook adapters (game.c); X = the boss record.
// The records the sun's intro makes beside the sun (C:97F0): they follow its position and are
// drawn from animation scripts.
class SunPart : public Boss {
public:
    using Boss::Boss;

protected:
    // C:9F44  Take the sun's position.
    void follow_sun() const { follow_controller(); }
};

// The glow of the sun's intro: it follows the sun until the sun has left its intro, then puts the
// palette back and is gone.
class SunGlow : public SunPart {
public:
    enum class Phase : uint8_t { Appear, Follow, Fade };
    using SunPart::SunPart;
    void appear() const;
    void follow() const;
    void fade() const;

private:
    void enter(Phase p) const;
};

// The flare in front of the sun: waits, bursts (sound) and stays lit.
class SunFlare : public SunPart {
public:
    enum class Phase : uint8_t { Appear, Charge, Burst, Hold };
    using SunPart::SunPart;
    void appear() const;
    void charge() const;
    void burst() const;
    void hold() const;

private:
    wram::Ref<uint16_t> charge_timer() const { return u16(0x34); }
    void enter(Phase p) const;
};

// The side a limb of the sun is on, as the sun notes where it saw the player.
enum class SunSide : uint8_t { Left = 1, Right = 2 };

// A limb swings with the sun's strike (C:A118): the further out, the further it moves.
class SunLimb : public SunPart {
public:
    using SunPart::SunPart;

protected:
    void swing() const;
    wram::Ref<uint16_t> side() const { return u16(0x34); }
    wram::Ref<uint16_t> reach() const { return u16(0x32); }
};

// The three segments of an arm on each side (the sun's intro makes six).
class SunArm : public SunLimb {
public:
    enum class Phase : uint8_t { Sway };
    using SunLimb::SunLimb;
    static constexpr uint8_t kSegments = 3;
    // Set up arm `index` (side * 3 + segment, right side first); the states are the six starts.
    void appear(uint8_t index) const;
    void sway() const;
};

// The hands strike the player: they swing, and touching one is deadly.
class SunHand : public SunLimb {
public:
    enum class Phase : uint8_t { Right, Left, Strike };
    using SunLimb::SunLimb;
    void appear(SunSide side) const;
    void strike() const;

private:
    wram::Ref<uint16_t> offset_x() const { return u16(0x22); }   // the contact box lies this far off
    wram::Ref<uint16_t> offset_y() const { return u16(0x24); }
};
