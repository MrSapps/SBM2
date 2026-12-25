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
// ... of a bomb that bounces off a player or jumps again, and of an item that flies off.
inline uint32_t bounce_path(uint16_t distance, uint16_t direction) {
    return wram::rom24(wram::rom24(0xC5C9B0u + uint16_t(distance * 4u)) + uint16_t(direction * 2u));
}
inline uint32_t item_path(uint16_t distance, uint16_t direction) {
    return wram::rom24(wram::rom24(0xC5C0B6u + distance * 4u) + direction * 2u);
}
// A player thrown off its cell: the animation set of a direction (2 right, 4 left, 8 down, $10 up), the
// speeds and their signs, and where a corner turns it.
struct FlyingOff { uint16_t signs; uint8_t speed_x, speed_y; };
inline uint16_t facing_sprite(uint16_t direction) { return wram::rom16(0xC5EAE5u + direction); }
inline uint16_t turned_in_flight(uint16_t direction) { return wram::rom16(0xC5EAF7u + direction); }
inline FlyingOff flying_off(uint16_t direction) {
    const uint32_t entry = 0xC5EB09u + uint16_t(direction * 4u);
    const uint16_t first = wram::rom16(entry);
    return {uint16_t(first >> 8 & 3), uint8_t(first), wram::rom8(entry + 2)};
}
// A spring: the player's pictures by facing (2 right, 4 left, 8 down, $10 up) as it sinks in, is thrown up
// and turns over in the air; the pictures of the spring itself; the shadow the player casts.
inline uint16_t sinking_sprite(uint16_t facing) { return wram::rom16(0xC5EA3Bu + facing); }
inline uint16_t flying_sprite(uint16_t facing) { return wram::rom16(0xC5EA05u + facing); }
inline uint16_t spinning_sprite(uint16_t facing) { return wram::rom16(0xC5EA17u + facing); }
inline uint16_t spinning_again_sprite(uint16_t facing) { return wram::rom16(0xC5EA29u + facing); }
constexpr uint32_t kSpringFrames = 0xC5E973, kSpringFramesInBattle = 0xC5E8E1;
constexpr uint32_t kShadowRecord = 0xC2017B;
// The arenas: the way a pipe's junction sends a player by a random even number, and the way it came from by
// the one it faces (2 right, 4 left, 8 down, $10 up; so everywhere here).
inline uint16_t pipe_direction(uint16_t random) { return wram::rom16(0xC5EB4Du + random); }
inline uint16_t way_back(uint16_t facing) { return wram::rom16(0xC5EB6Du + facing); }
// ... how a door flings it out: the pad it seems to hold, its pictures, its speeds and brakes, their signs and
// the way it faces then.
struct FlungOut { uint16_t speed_x, brake_x, speed_y, brake_y; };
inline uint16_t flung_out_facing(uint16_t facing) { return wram::rom16(0xC5E40Cu + facing); }
inline uint16_t flung_out_pad(uint16_t facing) { return wram::rom16(0xC5E41Eu + facing); }
inline uint16_t flung_out_sprite(uint16_t facing) { return wram::rom16(0xC5E430u + facing); }
inline uint16_t flung_out_flags(uint16_t facing) { return wram::rom16(0xC5E48Au + facing); }
inline FlungOut flung_out(uint16_t facing) {
    const uint32_t entry = 0xC5E442u + facing * 4u;
    return {wram::rom16(entry), wram::rom16(entry + 2), wram::rom16(entry + 4), wram::rom16(entry + 6)};
}
// ... the teleports: graphics index and the cell one arrives on. The holes' cells by a random even number.
inline uint16_t teleport_gfx(int i) { return wram::rom16(0xC5E881u + i * 2u); }
inline uint16_t teleport_cell(int i) { return wram::rom16(0xC5E8B1u + i * 2u); }
inline uint16_t hole_cell(uint16_t random) { return wram::rom16(0xC5E6C6u + random); }
// ... the speed floor: the speed level each picture stands for (8: it holds the player), and the next picture.
inline uint16_t speed_of_picture(uint16_t picture) {
    uint32_t entry = 0xC5E859;
    while (wram::rom16(entry) != picture) entry += 4;
    return wram::rom16(entry + 2);
}
inline uint16_t speed_floor_picture(uint16_t random) { return wram::rom16(0xC5E871u + random); }
inline uint16_t jumping_sprite(uint16_t facing) { return wram::rom16(0xC5E817u + facing); }
// Stages: the frames the player waits before stage x-7 lets it go, by world; the cell of world 4 where the
// second shuttle appears.
inline uint16_t entrance_frames(uint16_t world) { return wram::rom16(0xC1CEB8u + world * 2u); }
inline uint16_t second_shuttle_cell(uint16_t number) { return wram::rom16(0xC1CEC6u + number * 2u); }
// The disease that presses the bomb button: frames pressed (bit 15) or not.
constexpr uint16_t kRhythmEnd = 0xFFFF, kRhythmPressed = 0x8000, kRhythmFrames = 0x7FFF;
inline uint16_t press_rhythm(uint8_t step) { return wram::rom16(0xC5EE5Du + uint8_t(step * 2u)); }

// Items: what a player gets from a skull (by a random number under 16; other lists for a player with a
// heart and for the battle stage without speed), and a dead player's things: the field that counts
// them (0: none, kReturningEnd: no more) and their picture.
inline uint8_t disease(uint16_t random) { return wram::rom8(0xC5EEB5u + random); }
inline uint8_t disease_without_speed(uint16_t random) { return wram::rom8(0xC5EEC5u + random); }
inline uint8_t disease_with_heart(uint16_t random) { return wram::rom8(0xC5EED5u + random); }
constexpr uint8_t kReturningEnd = 0x80;
inline uint8_t returning_field(uint16_t number) { return wram::rom8(0xC5FF7Du + number); }
inline uint16_t returning_picture(uint16_t number) { return wram::rom16(0xC5F205u + number * 2u); }
// A random distance for them (by a random even number), and the ways back: of a rolling bomb, off a
// player, off a wall that sends things back.
inline uint16_t flight_distance(uint16_t random) { return wram::rom16(0xC5EE0Fu + random); }
inline uint16_t turned_back(uint16_t direction) { return wram::rom16(0xC5ECBFu + uint16_t(direction * 2u)); }
inline uint16_t opposite(uint16_t direction) { return wram::rom16(0xC5FAB5u + direction); }
inline uint16_t sent_back(uint16_t direction) { return wram::rom16(0xC5EAF7u + direction); }
// The animation of a bomb (by its kind) or an item that falls into a pit.
inline uint16_t falling_bomb(uint8_t kind) { return wram::rom16(0xC5FC4Bu + uint8_t(kind << 1)); }
inline uint16_t falling_item() { return wram::rom16(0xC5FC69u); }
// What a player who is knocked down loses: how many things, and the sort (Player::lose_one) a turn takes.
inline uint8_t losses(uint16_t turn) { return wram::rom8(0xC5EDFFu + turn) & 0x0F; }
inline uint16_t loss_sort(uint16_t turn) { return wram::rom16(0xC5EDDDu + turn * 2u) / 4; }
// What a player does with a bomb it throws: its pose by facing, and the one for picking it up.
inline uint16_t throw_pose(uint16_t facing) { return wram::rom16(0xC5EE41u + facing); }
inline uint16_t lift_pose(uint16_t facing) { return wram::rom16(0xC5EE2Fu + facing); }
// The sprite of a bomb of kind `set` (the original doubles it in 8 bits).
inline uint16_t bomb_sprite(uint8_t set) { return wram::rom16(0xC5FC29u + uint8_t(set << 1)); }

// The record a dissolving block's debris starts from, and the ember object's table.
constexpr uint32_t kDebrisRecord = 0xC2015F;
constexpr uint32_t kPushedBlockRecord = 0xC2016D;
// One of the four directions (pad bits), by a random number 0-3.
inline uint16_t random_direction(uint16_t random) { return wram::rom16(0xC5D848u + random * 2u); }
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

// A mount's walking animation by the way its rider faces (C5:D952).
inline uint16_t mount_anim(uint16_t facing) { return wram::rom16(0xC5D952u + facing); }
// The rider thrown off a mount, by the side it lands on (0 right, 1 left, 2 down, 3 up, 4 where it
// is): C5:D964 its x speed and fraction, y speed, and the fraction added to the y speed each frame;
// C5:D98C its State bits.
inline uint16_t rider_flight(uint16_t side, uint16_t i) { return wram::rom16(0xC5D964u + uint16_t(side * 8 + i * 2)); }
inline uint16_t rider_flight_state(uint16_t side) { return wram::rom16(0xC5D98Cu + uint16_t(side * 2)); }
// A track cart, by the side it came from: its picture in the open (C5:D8F0) and on tile $66
// (C5:D8E8), and the player's on it (C5:D8F8).
inline uint16_t cart_tunnel_anim(uint16_t side) { return wram::rom16(0xC5D8E8u + uint16_t(side * 2)); }
inline uint16_t cart_anim(uint16_t side) { return wram::rom16(0xC5D8F0u + uint16_t(side * 2)); }
inline uint16_t cart_player_sprite(uint16_t side) { return wram::rom16(0xC5D8F8u + uint16_t(side * 2)); }
// The shuttle platform, by the heading (bits) it came with: the pad direction that boards it (the
// way back; C5:E41E), the player's State bits on the way aboard (C5:E3B6) and ashore (C5:E3C8).
inline uint16_t boarding_direction(uint16_t heading) { return wram::rom16(0xC5E41Eu + uint16_t(heading * 2)); }
inline uint16_t boarding_state(uint16_t heading) { return wram::rom16(0xC5E3B6u + uint16_t(heading * 2)); }
inline uint16_t leaving_state(uint16_t heading) { return wram::rom16(0xC5E3C8u + uint16_t(heading * 2)); }
// A pushed block, by the side it goes to (0 right, 1 left, 2 down, 3 up): State bits, speeds.
inline uint16_t push_state(uint16_t side) { return wram::rom16(0xC5D8CCu + uint16_t(side * 2)); }
inline uint16_t push_speed_x(uint16_t side) { return wram::rom16(0xC5D8BCu + uint16_t(side * 4)); }
inline uint16_t push_speed_y(uint16_t side) { return wram::rom16(0xC5D8BEu + uint16_t(side * 4)); }
// How a bomb shakes once a magnet has it, a frame at a time ($8000 ends it): up / right (C5:D880),
// down / left (C5:D88E).
inline uint16_t magnet_wobble(uint16_t step) { return wram::rom16(0xC5D880u + uint16_t(step * 2)); }
inline uint16_t magnet_wobble_back(uint16_t step) { return wram::rom16(0xC5D88Eu + uint16_t(step * 2)); }
// The flight path of a hop of one cell towards `heading` (bits).
inline uint32_t hop_path(uint16_t heading) { return wram::rom24(wram::rom24(0xC5C0B6u) + uint16_t(heading * 4)); }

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

// Dissolving blocks: the pictures of a type, by byte offset; kDissolved ends them.
constexpr uint16_t kDissolved = 0xFFFF;
inline uint16_t dissolving_block_gfx(uint8_t type, uint8_t offset) {
    return wram::rom16(0xC50000u + wram::rom16(0xC5F3EDu + uint8_t(type << 1)) + offset);
}
// The picture of an item lying on the floor.
inline uint16_t item_gfx(uint16_t item) { return wram::rom16(0xC5F205u + uint16_t(item << 1)); }

// Soft blocks that grow back: whether a stage has them, the pictures by byte offset (kGrown: the last
// one was shown), and the frames to the next block by a random even number.
constexpr uint16_t kGrown = 0x8000;
inline bool blocks_grow_back(uint16_t stage) { return wram::rom16(0xC5E2A6u + uint16_t(stage << 1)); }
inline uint16_t growing_block_gfx(uint16_t offset) { return wram::rom16(0xC5E386u + offset); }
inline uint16_t regrowth_delay(uint16_t random) { return wram::rom16(0xC5E366u + random); }

// The closing arena: the order its places are filled in, the pictures of a falling block (kLanded: the
// last one was shown), and the floor cells of arena 3 that change.
constexpr uint8_t kLastPlace = 0xFF, kPlayersOnly = 0xFE;
constexpr uint16_t kLanded = 0x8000;
inline uint8_t closing_place(uint16_t i) { return wram::rom8(0xC5E1C9u + i); }
inline uint16_t falling_block_gfx(uint16_t i) { return wram::rom16(0xC5E25Au + uint16_t(i << 1)); }
// Every cell of the arena, by byte offset (bit 15 ends the list).
inline uint16_t arena_cell(uint16_t offset) { return wram::rom16(0xC5D46Au + offset); }
constexpr uint32_t kClosingFloorFrames = 0xC5E264;
inline uint16_t closing_floor_cell(uint16_t i) { return wram::rom16(0xC5E286u + i * 2u); }
inline uint16_t closing_floor_gfx(uint16_t i) { return wram::rom16(0xC5E296u + i * 2u); }

// The status bar's digits: the map word (tile in the low byte, attributes above) that shows a digit
// 0-9 (C5:D432; the original indexes it by the digit doubled in 16 bits, so a larger value reads on
// into the ROM).
inline uint16_t hud_digit(uint16_t digit) { return wram::rom16(0xC5D432u + uint16_t(digit * 2u)); }

// The menus and scenes (bank CC unless noted): the tile words their pictures are made of, by tile number
// (CC:9575 for the menus, C7:C89A for the continue screen and the others).
inline uint16_t menu_tile(uint8_t index) { return wram::rom16(0xCC9575u + 2u * index); }
inline uint16_t scene_tile(uint8_t index) { return wram::rom16(0xC7C89Au + 2u * index); }
// The four pointers of a menu or a list: the VRAM word of each row's cell (CC:6B96, CC:6CBA), and the two tile
// numbers of the pointer's picture (CC:6B9E: pictures 0-3 animate, 4 is the pointer at rest).
inline uint16_t menu_pointer_cell(unsigned row) { return wram::rom16(0xCC6B96u + 2u * row); }
inline uint16_t list_pointer_cell(unsigned row) { return wram::rom16(0xCC6CBAu + 2u * row); }
inline uint8_t pointer_tile(uint8_t picture, unsigned half) { return wram::rom8(0xCC6B9Eu + 2u * picture + half); }
// The count screen: the count's tile by its value (CC:6D6B), the cells of its two arrows (CC:6D5F) and the
// tile of each arrow by the picture it is in (CC:6D63).
inline uint8_t count_tile(uint8_t count) { return wram::rom8(0xCC6D6Bu + count); }
inline uint16_t count_arrow_cell(unsigned arrow) { return wram::rom16(0xCC6D5Fu + 2u * arrow); }
inline uint8_t count_arrow_tile(uint16_t index) { return wram::rom8(0xCC6D63u + index); }
// The option rows: the VRAM word of each row's cell on the first and second screen (CC:6816, CC:6A82).
inline uint16_t option_cell(unsigned row) { return wram::rom16(0xCC6816u + 2u * row); }
inline uint16_t option_cell_shifted(unsigned row) { return wram::rom16(0xCC6A82u + 2u * row); }
// The continue screen: the VRAM word of each choice (CC:4564), its tile by row and picture (CC:4568, 8 to a
// row), and the countdown's tiles by the pair the seconds pick (CC:4455).
inline uint16_t choice_cell(unsigned row) { return wram::rom16(0xCC4564u + 2u * row); }
inline uint8_t choice_tile(unsigned row, uint8_t picture) { return wram::rom8(0xCC4568u + 8u * row + picture); }
inline uint8_t countdown_tile(uint16_t index) { return wram::rom8(0xCC4455u + index); }
// The address of the buttons newly pressed on the pad of player n (CC:7725, 3 bytes each).
inline uint32_t pad_pressed_address(unsigned player) { return wram::rom24(0xCC7725u + 3u * player); }

// The scene sprites' high OAM bits: which bits of the byte (the x's ninth bit and the size, per sprite) to keep
// and which to set, by the sprite's slot in its group of four and its two bits (CC:75CB, CC:75DB).
inline uint8_t oam_high_keep(uint16_t index) { return wram::rom8(0xCC75CBu + index); }
inline uint8_t oam_high_set(uint16_t index) { return wram::rom8(0xCC75DBu + index); }

}  // namespace rom
