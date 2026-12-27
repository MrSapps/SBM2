// The game's tables, read at run time from the loaded data through named accessors (no table data is
// copied into the source).
#pragma once
#include <cstdint>

#include "data.hpp"

namespace tables {

// Bomb carried by a magnet: its sprite pointer, per animation set.
inline uint16_t carried_bomb_sprite(uint16_t set) { return data::word(data::Name::BombSprites, set * 2u); }

// Thrown bombs: the record they start from, the object flags a flight direction (2 right, 4
// left, 8 down, 0x10 up) sets, the direction a dying player's bomb flies off in (picked by the
// frame's random number), and the path of a throw by direction and distance in cells.
inline uint16_t flight_flags(uint16_t direction) { return data::word(data::Name::FlightFlags, direction); }
inline uint16_t scatter_direction(uint16_t random) { return data::word(data::Name::ScatterDirection, random); }
inline uint32_t throw_path(uint16_t distance, uint16_t direction) {
    return data::place(data::place(data::Name::BombThrowPaths, distance * 4u) + direction * 2u);
}

// The sprite of a bomb of kind `set` (the original doubles it in 8 bits).
inline uint16_t bomb_sprite(uint8_t set) { return data::word(data::Name::BombSprites, uint8_t(set << 1)); }

// The record a dissolving block's debris starts from, and the ember object's table.
constexpr data::Ref kDebrisRecord = data::Name::DebrisRecord;

// Enemies: how close to the middle of a cell an enemy has to be to turn there, per speed (whole
// pixels per frame).
inline uint16_t enemy_centre_tolerance(uint16_t speed) { return data::word(data::Name::CentreTolerances, uint16_t(speed * 2u)); }

// The four pointers of a menu or a list: the tile memory word of each row's cell, and the two tile
// numbers of the pointer's picture (pictures 0-3 animate, 4 is the pointer at rest).
inline uint16_t menu_pointer_cell(unsigned row) { return data::word(data::Name::MenuPointerCell, 2u * row); }
inline uint16_t list_pointer_cell(unsigned row) { return data::word(data::Name::ListPointerCell, 2u * row); }

}  // namespace tables
