// Players as the asset files describe them (docs/assets.md): how they move, pose and fall ill, what the floor of an arena
// does to them, and how the computer plays. Read once, before the game starts.
#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "by_direction.hpp"

namespace player_tables {

using thrown::ByDirection;

struct Speed {
    uint16_t whole, fraction;           // pixels a frame, and 65536ths of one
};

// The numbers of a player's sprites (`ObjectRecord::animation_set`), by the way it faces.
struct Poses {
    ByDirection<uint16_t> lifts, throws, pushed_off, jumps, sinks_into_spring, flies_off_spring, spins, spins_again;
};

// `motion`, here and below: the low bits of `ObjectRecord::state`.
struct PushedOff {
    uint16_t motion;
    uint8_t x_speed, y_speed;
};
struct FlungOut {                       // of a pipe
    uint16_t pad, pose, motion;
    uint16_t x_speed, x_brake, y_speed, y_brake;
};

struct Teleport {
    uint16_t place, cell;               // in the map of pictures, and in that of cells
};
struct SpeedFloor {
    uint16_t picture, level;            // the speed level it gives
};
// The disease that presses the bomb button.
struct Press {
    uint16_t frames;
    bool pressed;
};

struct ComputerLevel {
    uint16_t patience;                  // frames on one cell before it gives its route up
    uint16_t holds_bomb;                // frames
    uint16_t closes_in_to;              // pixels between it and a rival
    uint16_t bombs_within;
};

constexpr int kSpeedLevels = 11, kComputerLevels = 9, kChances = 16;
template <class T> using ByChance = std::array<T, kChances>;    // one of them is picked by a random number

struct Tables {
    std::array<Speed, kSpeedLevels> speeds;
    uint16_t ice_drive, ice_step;               // how the speed builds up on ice, in 65536ths
    Poses poses;
    ByDirection<PushedOff> pushed_off;
    std::array<uint16_t, 4> spring_directions;  // (of the pad)

    // The arenas.
    ByDirection<FlungOut> flung_out;
    ByChance<uint16_t> pipe_directions;
    std::array<Teleport, 4> teleports;
    std::array<uint16_t, 5> holes;              // cells
    std::vector<SpeedFloor> speed_floors;
    std::array<uint16_t, 8> next_speed_floors;  // pictures

    // Skulls, and what a player loses who is knocked down.
    ByChance<uint8_t> diseases, diseases_without_speed, diseases_with_heart;
    std::vector<Press> press_rhythm;
    ByChance<uint8_t> losses;                   // how many things
    ByChance<uint8_t> loss_sorts;               // and which first (Collector::lose_one)

    std::array<ComputerLevel, kComputerLevels> computer_levels;     // the best first
    ByChance<uint16_t> wander_directions;       // (of the pad)
    ByChance<uint16_t> wander_cells, short_wander_cells;
};

// Takes them from the loaded data. False if something in there makes no sense: `why` says what.
bool read(std::string &why);
const Tables &all();

}  // namespace player_tables
