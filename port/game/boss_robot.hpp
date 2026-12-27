// The 4-8 boss: its arena, the robot that walks the grid, and the bomb it puts down.
#pragma once
#include "data.hpp"
#include <cstdint>

#include "boss.hpp"
#include "boss_shared.hpp"
#include "boss_blast.hpp"

// The 4-8 arena: the setup of the fight (C:BE05) and the record that stays behind, doing nothing,
// while the robot (its child) fights.
class RobotArena : public Boss {
public:
    using Boss::Boss;
    // The setup spans frames like the sun's: the colours and the tile blocks go to the video memory.
    static constexpr unsigned kTileBlocks = 11;
    void prepare() const;
    static boss_shared::TileBlock tile_block(unsigned i);
    void begin() const;
    void idle() const {}
};

// The robot of 4-8: walks the grid towards the player two cells at a time, hurt only by a flame
// on the cell under its centre (a bomb there it swallows), and puts down a bomb of its own when
// the player is near.
class Robot : public Boss {
public:
    using Boss::Boss;
    void arrive() const;            // set up where it stands
    void enter_arena() const;       // flickers in while the player is frozen
    void walk() const;              // the fight
    void dying() const;             // blinks while the blasts go off
    void fading() const;            // gone: waits for the stage to end

private:
    // The direction (0 up, 1 right, 2 down, 3 left), frames to the next step on the grid, frames
    // until it may drop the next bomb.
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
    using Boss::Boss;
    void arm() const;
    void fuse() const;
};

// Its white-out.
inline constexpr DeathFlashLook kRobotFlashLook = {0x0A, 0x08, data::Name::BossRobotFlashScript1, data::Name::BossRobotFlashScript2, false};
