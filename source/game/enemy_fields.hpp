// The record fields and shared values the per-type enemy files use (enemies_*.cpp). The walker core
// keeps its own in enemies.cpp.
#pragma once
#include <cstdint>

#include "enemies.hpp"
#include "player.hpp"
#include "shared_constants.hpp"

namespace enemy {

constexpr uint16_t kPlayerOne = 0x8000;         // the first player's object

namespace mount {
constexpr uint16_t Turned = 0x8000;             // shot down: a mount
constexpr uint16_t Ridden = 0x4000;             // ... the player sits on it
constexpr uint16_t Stunned = 0x0001;            // a flame has just reached it
}  // namespace mount

constexpr uint16_t kFlashing = 0x0020;          // Flags: it is flashing (just hit): immune for now
constexpr uint16_t kRestartAnim = uint16_t(AnimFlag::Restart);
constexpr uint16_t kWalkingAnim = 0x0C;         // the animation of a walker
constexpr uint16_t kRowStep = 2;                // the cell offset of one column to the right
constexpr uint16_t kColumnStep = 0x80;          // ... and of one row down
constexpr uint16_t kBand = 0x01F8;              // positions compare in 8-pixel bands
// The cell an enemy tested last for other enemies (cell_taken / try_continue / try_pick_direction).
// This is real game state, not scratch: an earlier enemy's test changes what a later one may pick.
// The stage's sight words: the range of a look and (bit 15) whether it goes through walls; the
// looks that set them leave them there.
constexpr uint16_t kSightThroughWalls = 0x8000;

constexpr uint8_t kImmune = 0xFF;               // hit points: flames do nothing
constexpr uint16_t kChases = 0x0080;            // ObjectRecord::chase
constexpr uint16_t kStandStill = 0x20;          // frames a blocked walker waits
constexpr uint16_t kMapEnd = 0x2000;            // cells from here on lie off the map
constexpr uint16_t kNewObject = 0x9000;         // State of an object just made

constexpr uint16_t kLaunched = 1;                // `started` of an object just made
constexpr uint16_t kLaunchedAnim = 0x10;
constexpr uint16_t kLaunchedFlags = 0x0C00;

// The first player as an object.
inline Object first_player() { return Object(kPlayerOne); }
constexpr uint16_t kRides = 0x8000;             // ObjectRecord::mount: it rides something
constexpr uint16_t kPlayerBusyBits = 0x0003;    // ObjectRecord::status: it cannot be picked up
// The first player shows `pose` from its start, standing still, its pad ignored this frame.
inline void hold_player_in_pose(ObjectRecord::Word pose_field, uint16_t pose) {
    Object p = first_player();
    (*p).*pose_field = pose;
    p->control = uint16_t((p->control | player::ctrl::NewAnimation) & player::ctrl::Mask);
    p->timer = kAnimationOver;
    p->pad = 0;
}
inline void stop_speeds(const Object &o) {
    o->x_speed = 0;
    o->x_speed_fraction = 0;
    o->y_speed = 0;
    o->y_speed_fraction = 0;
}

// The cell offset of one step.
constexpr uint16_t step_towards(Heading h) {
    return h == Heading::Right ? 2 : h == Heading::Left ? 0xFFFE : h == Heading::Down ? 0x80 : 0xFF80;
}

}  // namespace enemy
