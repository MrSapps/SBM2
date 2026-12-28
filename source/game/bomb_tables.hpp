// Bombs as the asset files describe them (docs/assets.md): how they look, burn and fly, and the magnets that catch them.
// Read once, before the game starts.
#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "by_direction.hpp"

namespace bomb_tables {

using thrown::ByDirection;

struct Kind {
    std::vector<uint16_t> pictures;     // on the floor, over and over
    uint16_t sprite, falling_sprite;    // in the air, and into a pit
};

// A frame of a flight.
struct FlightStep {
    uint16_t motion;                    // the low bits of `ObjectRecord::state`, or kLanded
    uint16_t x_speed, y_speed;
};
constexpr uint16_t kLanded = 0xFFFF;
constexpr int kDistances = 6;           // cells: 0 to 5
using Flights = std::array<ByDirection<uint32_t>, kDistances>;      // where they start in Tables::flight_steps

struct MagnetLook {
    uint16_t picture, tile;
    uint16_t step;                      // to the next cell it looks at
};

constexpr int kKinds = 17, kFlamePieces = 7, kChances = 16;

struct Tables {
    std::array<Kind, kKinds> kinds;     // by the bits of a bomb's kind (bomb_kind)
    std::vector<uint16_t> throwers_pictures;    // of a bomb of the enemy that throws them
    uint16_t falling_item;              // its sprite

    std::vector<uint8_t> blast_frames;  // how long each step of a blast lasts
    std::array<std::vector<uint16_t>, kFlamePieces> flames;     // the pictures of a piece, by step
    std::vector<uint16_t> note_cells;   // arena 6: where a flame plays a note

    std::vector<FlightStep> flight_steps;       // all flights, one after the other
    Flights throws, bounces, item_flights;
    ByDirection<uint16_t> flight_motions;
    std::array<uint16_t, kChances> scatter_directions, scatter_distances;   // one is picked by a random number

    std::array<MagnetLook, 4> magnets;  // facing up first, then clockwise
};

// Takes them from the loaded data. False if something in there makes no sense: `why` says what.
bool read(std::string &why);
const Tables &all();

inline const Kind &kind(uint16_t bits) { return all().kinds[bits < kKinds ? bits : 0]; }

}  // namespace bomb_tables
