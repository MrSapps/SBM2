// The game's ROM tables, read at run time through named accessors (no ROM data is copied into
// the source). Addresses are those of the original ROM, bank $C5 unless noted.
#pragma once
#include <cstdint>

#include "wram.hpp"

namespace rom {

// Magnets: for each facing (0, 2, 4, 6 = word index) the gfx index, the tile ($5C) and the cell
// step of the scan.
inline uint16_t magnet_gfx(uint16_t facing) { return wram::rom16(0xC5D868u + facing); }
inline uint16_t magnet_tile(uint16_t facing) { return wram::rom16(0xC5D870u + facing); }
inline uint16_t magnet_scan_step(uint16_t facing) { return wram::rom16(0xC5D878u + facing); }

// A bomb's animation: the frame table for an animation set (0-$1F), or the alternate one.
inline uint32_t bomb_anim_table(uint16_t set) { return wram::rom24(0xC5F4E7u + set * 4u); }
constexpr uint32_t kBombAnimAlt = 0xC5F52B;
inline uint16_t anim_frame(uint32_t table, uint8_t frame) { return wram::rom16(table + frame * 2u); }
// Bomb carried by a magnet: its sprite pointer, per animation set.
inline uint16_t carried_bomb_sprite(uint16_t set) { return wram::rom16(0xC5FC29u + set * 2u); }

// Frames a blast animation step lasts ($FF ends it).
inline uint8_t blast_step_length(uint8_t step) { return wram::rom8(0xC5F415u + step); }
constexpr uint8_t kBlastEnd = 0xFF;
// Flame graphics: per segment type a table of graphics codes, indexed by 2 * blast step.
inline uint16_t flame_table(uint16_t segment) { return wram::rom16(0xC5F423u + uint16_t(segment * 2u)); }   // (the index is a word that wraps)
inline uint16_t flame_gfx(uint16_t table, uint16_t step_offset) {
    return wram::rom16(0xC50000u + table + step_offset);   // ([dp],y: the add carries into the bank)
}

// Player speeds per speed level: whole pixels and fraction (the pad speeds), and for the eased
// stage the drive and the step it uses.
inline uint16_t player_speed(uint16_t level) { return wram::rom16(0xC5FB07u + level * 4u); }
inline uint16_t player_speed_frac(uint16_t level) { return wram::rom16(0xC5FB09u + level * 4u); }
inline uint16_t eased_drive(uint16_t level) { return wram::rom16(0xC5FB33u + level * 4u); }
inline uint16_t eased_step(uint16_t level) { return wram::rom16(0xC5FB35u + level * 4u); }

// An object's animation number: the table of frame pointers it plays from, and the table of
// offsets into it per animation set.
inline uint32_t animation_frames(uint16_t anim) { return wram::rom24(0xC201A5u + anim * 4u); }
inline uint32_t animation_sets(uint16_t anim) { return wram::rom24(0xC201CDu + anim * 4u); }

// Thrown bombs: the record they start from, the object flags a flight direction (2 right, 4
// left, 8 down, $10 up) sets, the direction a dying player's bomb flies off in (picked by the
// frame's random number), and the path of a throw by direction and distance in cells.
constexpr uint32_t kThrownRecord = 0xC20151;
inline uint16_t flight_flags(uint16_t direction) { return wram::rom16(0xC5FAE7u + direction); }
inline uint16_t scatter_direction(uint16_t random) { return wram::rom16(0xC5FC6Du + random); }
inline uint32_t throw_path(uint16_t distance, uint16_t direction) {
    return wram::rom24(wram::rom24(0xC5CAA0u + distance * 4u) + direction * 2u);
}
// What a player does with a bomb it throws: its pose by facing, and the one for picking it up.
inline uint16_t throw_pose(uint16_t facing) { return wram::rom16(0xC5EE41u + facing); }
inline uint16_t lift_pose(uint16_t facing) { return wram::rom16(0xC5EE2Fu + facing); }
// The sprite of a bomb of kind `set` (the original doubles it in 8 bits).
inline uint16_t bomb_sprite(uint8_t set) { return wram::rom16(0xC5FC29u + uint8_t(set << 1)); }

// The record a dissolving block's debris starts from, and the ember object's table.
constexpr uint32_t kDebrisRecord = 0xC2015F;
inline uint16_t ember_data(uint16_t i) { return wram::rom16(0xC2DC89u + i * 2u); }

// Stage 5: cells whose flame plays a note ($FFFF ends the list).
inline uint16_t stage5_note_cell(uint16_t i) { return wram::rom16(0xC5E55Cu + i * 2u); }

// Enemies: how close to the middle of a cell an enemy has to be to turn there, per speed (whole
// pixels per frame).
inline uint16_t enemy_centre_tolerance(uint16_t speed) { return wram::rom16(0xC5D900u + uint16_t(speed * 2u)); }
// The score an enemy is worth (C5:D412, in hundreds), the animation of its death (C5:D422) and the
// sound it makes when it falls apart (C5:D54E), each by the kind index in +$44 (or +$41).
inline uint16_t enemy_score(uint16_t kind) { return wram::rom16(0xC5D412u + uint16_t(kind)); }
inline uint16_t enemy_death_anim(uint16_t kind) { return wram::rom16(0xC5D422u + uint16_t(kind)); }
inline uint16_t enemy_death_sound(uint16_t index) { return wram::rom16(0xC5D54Eu + uint16_t(index)); }
// The four headings in the order an enemy's random pick numbers them (0 up, 1 down, 2 left,
// 3 right): where the neighbour's tile and cell are kept in the record (+$D2.. / +$C2..), the
// walking animation, the direction bits (+$6C) and the cell step (+$4A).
inline uint16_t heading_tile_field(uint16_t h) { return wram::rom16(0xC5D910u + h * 4u); }
inline uint16_t heading_cell_field(uint16_t h) { return wram::rom16(0xC5D912u + h * 4u); }
inline uint16_t heading_anim(uint16_t h) { return wram::rom16(0xC5D920u + h * 4u); }
inline uint16_t heading_bits(uint16_t h) { return wram::rom16(0xC5D922u + h * 4u); }
// C5:D8D4  The state bits (+$00 low byte) of a player a jump pad throws: [0] a right pad, [1] a left one.
inline uint16_t jump_pad_throw_state(uint16_t i) { return wram::rom16(0xC5D8D4u + i * 2u); }
// C5:D8D8 / D8E0  ... its motion words: [0] / [1] the speed and fraction along y / x, [2] / [3]
// what changes it each frame.
inline uint16_t jump_pad_throw_y(uint16_t i) { return wram::rom16(0xC5D8D8u + i * 2u); }
inline uint16_t jump_pad_throw_x(uint16_t i) { return wram::rom16(0xC5D8E0u + i * 2u); }
inline uint16_t heading_step(uint16_t h) { return wram::rom16(0xC5D930u + h * 4u); }

// Enemies: the types that never hurt on contact ($FFFF-ended list, C5:D850), and the table of the
// per-type routines (C1:623E, 3 bytes a type, indexed by the type's low 6 bits).
inline uint16_t enemy_never_hurts(uint16_t position) { return wram::rom16(0xC5D850u + position); }
constexpr uint32_t kEnemyRoutineTable = 0xC1623E;
// The kinds a burning exit never lets out ($8000-ended list, C5:D554; `position` in bytes).
inline uint16_t exit_keeps_kind(uint16_t position) { return wram::rom16(0xC5D554u + position); }
// What a carrier carries is dropped with the graphics rows of its heading: C5:C0BA holds the
// pointer to a table of 4 bytes a heading (the first 3 are used).
inline uint32_t carried_tile_table() { return wram::rom24(0xC5C0BAu); }
// ... and what a mini-boss throws, with those of the distance (3-5 cells; any other: 3).
inline uint32_t thrown_tile_table(uint16_t distance) {
    uint16_t entry = distance >= 3 && distance < 6 ? distance : 3;
    return wram::rom24(0xC5C0B6u + entry * 4u);
}

}  // namespace rom
