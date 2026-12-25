// The record fields and shared values the per-type enemy files use (enemies_*.cpp). The walker core
// keeps its own in enemies.cpp.
#pragma once
#include <cstdint>

#include "enemies.hpp"
#include "player.hpp"
#include "wram.hpp"

namespace enemy {

constexpr uint16_t kPlayerOne = 0x8000;         // the first player's object
constexpr uint16_t kNoEntry = 0xFFFF;           // the end of BombList / ObjectList

namespace field {
constexpr uint16_t Palette = 0x06, NormalPalette = 0x2A;
constexpr uint16_t HitPoints = 0x43;            // byte
constexpr uint16_t FrameCount = 0x88, FrameCountStart = 0x8A;
constexpr uint16_t GfxCell = 0xAA;              // graphics index of its cell
constexpr uint16_t FlashTime = 0xB9;            // byte: frames of flashing left ($FF: until stopped)
constexpr uint16_t KeptHitPoints = 0xBB;        // byte: the hit points while it cannot be hurt
constexpr uint16_t Mount = 0xBE;                // a Shooter or Teleporter: the bits of mount::
constexpr uint16_t Chase = 0xD0;                // bit 7: it chases for good
constexpr uint16_t FacingShown = 0xDA;          // the heading its animation was last set for
constexpr uint16_t SavedAnim = 0x66;            // the walking animation, kept while it is hurt or lifts
constexpr uint16_t CarriedWord = 0xBC;          // what a carrier holds (a bomb), or what a dropped object came from
}  // namespace field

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
constexpr uint32_t kLastCellTested = wram::addr::LastCellTested;
// The stage's sight words: the range of a look and (bit 15) whether it goes through walls; the
// looks that set them leave them there.
constexpr uint32_t kSightRangeWord = 0x7E5D96;
constexpr uint32_t kSightFlagsWord = 0x7E5D98;
constexpr uint16_t kSightThroughWalls = 0x8000;

constexpr uint8_t kImmune = 0xFF;               // hit points: flames do nothing
constexpr uint16_t kAnimationOver = 0x0FFF;     // Timer: the animation has ended
constexpr uint16_t kChases = 0x0080;            // field::Chase
constexpr uint16_t kStandStill = 0x20;          // frames a blocked walker waits
constexpr uint16_t kMapEnd = 0x2000;            // cells from here on lie off the map
constexpr uint16_t kNewObject = 0x9000;         // State of an object just made
constexpr uint32_t kYMask = 0x7E5D3C;           // the mask the stage keeps for object y positions

constexpr uint16_t kLaunched = 1;                // +$08 of an object just made
constexpr uint16_t kLaunchedAt = 0x08;
constexpr uint16_t kLaunchedAnim = 0x10;
constexpr uint16_t kLaunchedFlags = 0x0C00;

// The first player as an object.
inline Object first_player() { return Object(kPlayerOne); }
constexpr uint16_t kRides = 0x8000;             // player::off::Mount: it rides something
constexpr uint16_t kPlayerBusyBits = 0x0003;    // player::off::Status: it cannot be picked up
// The first player shows `pose` from its start, standing still, its pad ignored this frame.
inline void hold_player_in_pose(uint16_t pose_field, uint16_t pose) {
    Object p = first_player();
    p.u16(pose_field) = pose;
    p.u16(player::off::Ctrl) = uint16_t((p.u16(player::off::Ctrl) | 0x3000) & 0x3FFF);
    p.u16(Object::Timer) = kAnimationOver;
    p.u16(player::off::Pad) = 0;
}
inline void stop_speeds(const Object &o) {
    o.u16(Object::XSpeed) = 0;
    o.u16(Object::XSpeedFrac) = 0;
    o.u16(Object::YSpeed) = 0;
    o.u16(Object::YSpeedFrac) = 0;
}

// The cell offset of one step.
constexpr uint16_t step_towards(Heading h) {
    return h == Heading::Right ? 2 : h == Heading::Left ? 0xFFFE : h == Heading::Down ? 0x80 : 0xFF80;
}

}  // namespace enemy
