// The enemies and the things of a stage as the asset files describe them (docs/assets.md): read once, before the
// game starts.
#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <vector>

class Object;

namespace enemy {

struct Speed {
    uint16_t whole, fraction;           // pixels a frame, and 65536ths of one
};

// What the enemies of a kind have in common.
struct Traits {
    uint8_t tile_set, burst_sound, palette, hit_points;
    uint8_t score_class;                // in Tables::deaths
    Speed speed;
    struct {
        uint8_t speeds, bombs, flames, bomb_kind;
        uint16_t interval;              // frames between two bombs
    } bomber;                           // of a mini boss; the others place no bombs
    std::vector<uint32_t> animations;   // where they are, by `ObjectRecord::action`
};

// One thing that stands in a stage, in pixels from the stage's corner.
struct Placed {
    uint16_t x, y, kind;
};

struct Death {
    uint16_t score;                     // in hundreds
    uint16_t animation;
};

// `motion`, here and below: the low bits of `ObjectRecord::state`.
struct PushedBlock {
    uint16_t motion;
    uint16_t x_speed_fraction, y_speed_fraction;
};
struct CartLook {
    uint16_t in_tunnel, in_the_open, player;
};
struct Boarding {
    uint16_t pad;                       // the direction that boards it: against its heading
    uint16_t motion_aboard, motion_ashore;
};
struct Throw {
    Speed speed, change;                // along one axis, and what each frame adds
};
struct RiderFlight {
    Speed x;
    uint16_t y_speed, fall_fraction;    // what each frame adds to the y speed
    uint16_t motion;
};

constexpr int kKinds = 47, kSides = 4, kStageNumbers = 0x60, kTileSets = 39, kWorlds = 6;
constexpr int kHeadingBits = 9;         // by the bit of a heading (1 right, 2 left, 4 down, 8 up)

struct Tables {
    std::array<Traits, kKinds> kinds;
    std::array<std::vector<Placed>, kStageNumbers> stages;
    std::array<uint32_t, kTileSets> tile_sets;
    std::array<uint16_t, kWorlds> gate_animations;

    std::array<Death, 8> deaths;
    std::array<uint16_t, 3> burst_sounds;
    std::vector<uint16_t> harmless;             // the types that never hurt a player
    std::vector<uint16_t> stay_hidden;          // the types a flame on the exit does not let out

    // By side: right, left, down, up.
    std::array<PushedBlock, kSides> pushed_blocks;
    std::array<CartLook, kSides> carts;
    std::array<Boarding, kHeadingBits> shuttle;
    std::array<uint16_t, kHeadingBits> mount_animations;
    std::array<uint16_t, 2> jump_pad_motions;   // off a right pad, off a left one
    Throw jump_across, jump_down;
    std::array<RiderFlight, kSides + 1> rider_flights;      // the last one: to where it is

    std::array<uint16_t, 8> turns_within;       // pixels off the middle of a cell, by speed

    // How a bomb shakes once a magnet has it, in pixels, frame by frame.
    std::vector<int16_t> wobble, wobble_back;
};

// Takes them from the loaded data. False if something in there makes no sense: `why` says what.
bool read_tables(std::string &why);
const Tables &all();
inline const Traits &traits(uint16_t kind) { return all().kinds.at(kind); }
// How far off the middle of a cell an enemy (or a player of the computer's) of a speed may turn.
inline uint16_t turns_within(uint16_t speed) { return all().turns_within.at(speed); }
// Gives them to an object: all but the animations and what a mini boss has. (enemy_shared.cpp)
void set_traits(const Object &o, const Traits &traits);

}  // namespace enemy
