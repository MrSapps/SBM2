// The 3-8 boss: a ball that bounces about the screen; the shots and seekers it lets out, and its eye.
#pragma once
#include <cstdint>

#include "boss.hpp"
#include "boss_blast.hpp"

// The 3-8 boss (stage $37, spawned by the type $AC object; docs/enemies.md 8.1). Its body is a
// picture in the scene buffer that comes down from above the screen and bounces round the arena
// diagonally. Between bounces it stops and either lets out a ring of eight shots or a seeker; a
// seeker that runs into a flame makes it chase the player for a while.
class Bouncer : public Boss {
public:
    enum class Phase : uint8_t {
        Descend,    // comes down into the arena while the player is frozen
        Bounce,     // drifts diagonally, bouncing off the arena's edges
        Seeker,     // stops and lets a seeker out
        Ring,       // stops and lets out a ring of eight shots
        Hold,       // stands for a while
        Chase,      // a seeker found a flame: goes for the player
        Hurt,       // took a hit: the hurt flash
        Dying,      // blinks while the blasts go off
        Fading,     // gone: waits for the stage to end
    };
    using Boss::Boss;

    // C:B33F  The fight starts (the type $AC spawner gives the controller this as its first
    // state): like the sun's, the setup spans frames while the tile blocks go to the video memory.
    static constexpr unsigned kTileBlocks = 6;
    static constexpr uint16_t kFirstState = 0xB4E9;
    static uint32_t upload_return(unsigned i);
    void prepare() const;
    void queue_tile_block(unsigned i) const;
    // Makes the eye and starts the descent; returns the eye.
    Child begin() const;

    void descend() const;
    void bounce() const;
    void let_out_seeker() const;
    void let_out_ring() const;
    void hold() const;
    void chase() const;
    void hurt() const;
    void dying() const;
    void fading() const;

    // Frames left of the chase a seeker started (C:BC03 sets it; from $100 down it moves).
    wram::Ref<uint16_t> chase_timer() const { return u16(0x3C); }
    bool in_phase(Phase p) const;

private:
    // Frames of the bounce / of the stop; the frames to the next turn of the chase.
    wram::Ref<uint16_t> bounce_timer() const { return u16(0x34); }
    wram::Ref<uint16_t> hold_timer() const { return u16(0x36); }
    wram::Ref<uint16_t> turn_timer() const { return u16(0x28); }
    void enter(Phase p) const;
    // C:E776  Move down along the facing's vertical bit (+$0F bit 6: up).
    void move_along_vertical_facing(uint16_t speed) const;
    void show_picture(uint32_t map) const;
    // The checks the moving phases share: the sprites anchored, thrown bombs, flames, contact.
    void checks() const;
    void keep_inside_arena() const;
    void start_chase() const;
    void take_hit() const;
    void head_for_player() const;
};

// What the 3-8 boss lets out flies until it has left the screen (C:BC90: x and y within -$10..$FF).
class BouncerPart : public Boss {
public:
    using Boss::Boss;

protected:
    bool left_screen() const;
};

// A shot of the ring: flies straight on at the speed the body gave it (+$34, +$36); touching it
// kills.
class BouncerShot : public BouncerPart {
public:
    enum class Phase : uint8_t { Appear, Fly };
    using BouncerPart::BouncerPart;
    void appear() const;
    void fly() const;

private:
    void enter(Phase p) const;
};

// A seeker: flies at the player, turning towards it every 16 frames for a while, then straight on.
// When it flies into a flame it bursts, and the body chases the player (unless it does already).
class BouncerSeeker : public BouncerPart {
public:
    enum class Phase : uint8_t { Appear, Seek, Burst };
    using BouncerPart::BouncerPart;
    void appear() const;
    void seek() const;
    void burst() const;

private:
    // Frames to the next turn; frames it still turns (then it flies until it is off the screen).
    wram::Ref<uint16_t> turn_timer() const { return u16(0x34); }
    wram::Ref<uint16_t> life() const { return u16(0x36); }
    void enter(Phase p) const;
};

// The eye of the 3-8 boss: it opens while the body comes down, then looks towards the player (with
// a wilder look while the body chases) and winces while the body is hurt.
class BouncerEye : public Boss {
public:
    enum class Phase : uint8_t { Appear, Open, Watch };
    using Boss::Boss;
    void appear() const;
    void open() const;
    void watch() const;

private:
    wram::Ref<uint16_t> open_timer() const { return u16(0x32); }
    void enter(Phase p) const;
};

// Its white-out.
inline constexpr DeathFlash::Look kBouncerFlashLook = {0x0A, 0x1E, 0x732B, 0x7330, true, {0xBA9D, 0xBAD0, 0xBAFD}, false};
