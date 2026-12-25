// The 4-8 boss: its arena, the robot that walks the grid, and the bomb it puts down.
#pragma once
#include <cstdint>

#include "boss.hpp"
#include "boss_blast.hpp"

// The 4-8 arena: the setup of the fight (C:BE05) and the record that stays behind, doing nothing,
// while the robot (its child) fights.
class RobotArena : public Boss {
public:
    using Boss::Boss;
    // The setup spans frames like the sun's: the colours and the tile blocks go to the video memory.
    static constexpr unsigned kTileBlocks = 11;
    static constexpr uint16_t kFirstState = 0xBFCF;
    static uint32_t upload_return(unsigned i);
    void prepare() const;
    void queue_tile_block(unsigned i) const;
    Child begin() const;
    void idle() const {}
};

// The robot of 4-8: walks the grid towards the player two cells at a time, hurt only by a flame
// on the cell under its centre (a bomb there it swallows), and puts down a bomb of its own when
// the player is near.
class Robot : public Boss {
public:
    enum class Phase : uint8_t {
        Arrive,   // set up where it stands
        Enter,    // flickers in while the player is frozen
        Walk,     // the fight
        Dying,    // blinks while the blasts go off
        Fading,   // gone: waits for the stage to end
    };
    using Boss::Boss;
    void arrive() const;
    void enter_arena() const;
    void walk() const;
    void dying() const;
    void fading() const;

private:
    // The direction (0 up, 1 right, 2 down, 3 left), frames to the next step on the grid, frames
    // until it may drop the next bomb.
    wram::Ref<uint16_t> direction() const { return u16(0x36); }
    wram::Ref<uint16_t> step_timer() const { return u16(0x38); }
    wram::Ref<uint16_t> bomb_wait() const { return u16(0x3A); }
    void enter(Phase p) const;
    void step_on_grid() const;
    void move_and_draw() const;
    void sense_flame_under_centre() const;
    void drop_bomb() const;
    void begin_death() const;
};

// The bomb the robot puts down: not on the map while its fuse runs, then it lands on the cell it
// is over and goes off.
class RobotBomb : public Boss {
public:
    enum class Phase : uint8_t { Arm, Fuse };
    using Boss::Boss;
    void arm() const;
    void fuse() const;

private:
    wram::Ref<uint16_t> fuse_timer() const { return u16(0x34); }
    void enter(Phase p) const;
};

// Its white-out.
inline constexpr DeathFlash::Look kRobotFlashLook = {0x0A, 0x08, 0xFACD, 0xFB62, false, {0xC40F, 0xC43A, 0xC467}};
