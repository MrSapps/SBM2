// The machines of the battle arenas and how a battle starts, as the asset files describe them (docs/assets.md):
// read once, before the game starts.
#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "stage_tables.hpp"

namespace arena_tables {

constexpr int kSteps = 11;              // of a door that moves and of a fire that burns
using Pictures = std::vector<uint16_t>; // one for each place

struct Door {
    std::vector<uint16_t> places;       // in the map of pictures
    std::array<Pictures, kSteps> steps;
};
struct Fire {
    std::vector<stage_tables::Place> places;
    std::array<Pictures, kSteps> steps;
};
// The pictures of a lever as it moves over.
struct Lever {
    std::vector<uint16_t> on, off;
};

struct Point {
    uint16_t x, y;                      // pixels
};
using StartPlaces = std::array<Point, 4>;   // a player each

struct Tables {
    std::array<Door, 4> doors;                      // top, bottom, right, left
    std::array<uint16_t, kSteps> door_frames;       // that each step lasts
    std::array<std::array<Fire, 4>, 2> fires;       // two groups
    Lever direction_lever, speed_lever;
    std::vector<stage_tables::MovingTile> dim_floor, lit_floor;
    std::array<uint16_t, 64> crowds;                // by who touches whom: four bits a player, 0 alone, 1 or 2 its crowd

    StartPlaces start_places, small_arena_start_places, team_start_places, small_arena_team_start_places;
    std::array<uint16_t, 5> minutes;                // on the clock, by the choice in the menu; 0xFFFF: no limit
    std::array<std::array<uint8_t, 2>, 6> prizes;   // the things of a player's kit that each changes
};

// Takes them from the loaded data. False if something in there makes no sense: `why` says what.
bool read(std::string &why);
const Tables &all();

}  // namespace arena_tables
