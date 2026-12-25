// Bombs on the move, which the enemy update runs as objects of their own: pulled by a magnet
// ($A9 / $E9), kicked ($AF / $EF) or walking ($B0) for a mini-boss, thrown along a path ($B1 / $F1).
#include "bombs.hpp"
#include "enemies_carried.hpp"
#include "enemy_fields.hpp"
#include "magnet.hpp"
#include "wram.hpp"
#include "stage.hpp"
#include "thrown.hpp"
#include "tiles.hpp"

// The tables in the ROM that only this file reads.
namespace rom {
// How a bomb shakes once a magnet has it, a frame at a time ($8000 ends it): up / right (C5:D880),
// down / left (C5:D88E).
inline uint16_t magnet_wobble(uint16_t step) { return wram::rom16(0xC5D880u + uint16_t(step * 2)); }
inline uint16_t magnet_wobble_back(uint16_t step) { return wram::rom16(0xC5D88Eu + uint16_t(step * 2)); }
// The flight path of a hop of one cell towards `heading` (bits).
inline uint32_t hop_path(uint16_t heading) { return wram::rom24(wram::rom24(0xC5C0B6u) + uint16_t(heading * 4)); }
}  // namespace rom

namespace enemy {
namespace {

constexpr uint16_t kMoverBomb = 0xBC;           // the bomb a kicked, walking or thrown one stands for
constexpr uint16_t kPulledBomb = 0xC4;          // ... a magnet pulls
constexpr uint32_t kFrameParity = 0x32;
constexpr uint16_t kListTag = 0x1C;             // the update loop's list position
constexpr uint16_t kLifted = 0x0100;            // bomb state: it has been moved
constexpr uint16_t kOffScreenX = 0x1FF, kOffScreenY = 0xF0;

// Landing.
constexpr uint16_t kLastingThrow = 0x0010;      // Status: in battle its fuse gets $38 ticks at least
constexpr uint8_t kLastingFuse = 0x38;
constexpr uint32_t kPowerSpots = 0x7E2FF0;      // {cell, ?} entries: bombs there reach nine cells
constexpr uint8_t kPowerRange = 9;
constexpr uint16_t kPulledKind = 0xE9;

// The magnet pull (+$C0).
constexpr uint16_t kClaimed = 0x0001, kCaught = 0x8000, kSettled = 0x4000;
constexpr int kMagnets = 4, kMagnetReach = 4;
struct MagnetSide { Heading heading; uint16_t tile, distance_field, magnet_field; };
constexpr MagnetSide kSides[kMagnets] = {
    {Heading::Up, 0xE0, 0xC8, 0xD8},
    {Heading::Right, 0xE1, 0xCA, 0xDA},
    {Heading::Down, 0xD2, 0xCC, 0xDC},
    {Heading::Left, 0xD5, 0xCE, 0xDE},
};
constexpr uint16_t kNoMagnet = 0xFFFF;
constexpr uint16_t kCaughtBy = 0xD0, kWobbleStep = 0xD2;
constexpr uint16_t kWobbleEnd = 0x8000;
constexpr uint16_t kPullSpeed = 2;
constexpr uint16_t kPullTolerance = 2;

// The walking bomb.
constexpr uint16_t kWalkingBombAnim = 0x14;
// The thrown one.
constexpr uint16_t kLanding = 0x0001;           // +$C0
constexpr uint16_t kFlightPath = 0xAC;          // 24-bit pointer: {state bits, x speed, y speed} a frame
constexpr uint16_t kPathEnd = 0xFFFF;
constexpr uint16_t kPathEntry = 6;
constexpr uint16_t kInvisible = 0x0040;         // Flags

uint8_t type_of(uint16_t tile) { return tile & tile::TypeMask; }

}  // namespace

// ---------------------------------------------------------------------------------------------
// Landing

void MovingBomb::vanish_off_screen() const {
    u16(State) = 0;
    u16(player::off::Mode) = 0;
    stop_x();
    stop_y();
    u16(X) = kOffScreenX;
    u16(Y) = kOffScreenY;
}

void MovingBomb::put_down_bomb(bombs::Bomb bomb) const {
    uint16_t cell = u16(Cell);
    bomb.cell() = cell;
    wram::tile(cell) = tile::BombTicking;
    bomb.gfx() = u16(field::GfxCell);
    bomb.state() &= uint16_t(~bombs::state::Frozen);
}

void MovingBomb::work_out_blast(bombs::Bomb bomb) {
    for (bombs::Side side : {bombs::Side::Up, bombs::Side::Down, bombs::Side::Left, bombs::Side::Right})
        bomb.extend(side);
}

void MovingBomb::reset_range(bombs::Bomb bomb) const {
    uint16_t stage = wram::u16(wram::addr::CurrentStage);
    if (stage != 6 && (stage & 0xF0) != 0x10) return;
    for (uint32_t spot = kPowerSpots; !(wram::u16(spot) & 0x8000); spot += 4)
        if (wram::u16(spot) == u16(Cell)) {
            bomb.range() = kPowerRange;
            return;
        }
    if (u16(Kind) == kPulledKind) bomb.range() = first_player().u8(player::off::Range);
}

void MovingBomb::land_bomb(bombs::Bomb bomb) const {
    vanish_off_screen();
    put_down_bomb(bomb);
    bool battle = wram::u16(wram::addr::GameModeFlags) & game_mode::Battle;
    if (battle && (u16(Status) & kLastingThrow) && bomb.fuse() < kLastingFuse) bomb.fuse() = kLastingFuse;
    reset_range(bomb);
    work_out_blast(bomb);
    if (type_of(wram::u16(thrown::kTileUnderMovingBomb)) == tile::Flame) {
        bomb.state() |= bombs::state::TicksAlways;
        bomb.fuse() = 1;
    }
}

// ---------------------------------------------------------------------------------------------
// $A9 / $E9: a bomb a magnet pulls

bool MovingBomb::reached_pull_cell() const {
    if (target_cell() != u16(Cell) || !near_cell_centre(kPullTolerance)) return false;
    stop_on_cell_centre();
    return true;
}

void MovingBomb::look_for_magnets() const {
    for (const MagnetSide &side : kSides) {
        uint16_t cell = u16(Cell);
        u16(side.distance_field) = kNoMagnet;
        for (uint16_t between = 0; between < kMagnetReach; between++) {
            cell = uint16_t(cell + step_towards(side.heading));
            if (side.heading == Heading::Up && (cell & 0x8000)) break;
            uint16_t tile = wram::tile(cell);
            if (tile == side.tile) {
                u16(side.magnet_field) = cell;
                u16(side.distance_field) = between;
                break;
            }
            if (tile & (tile::Solid | tile::Occupied)) break;
        }
    }
}

void MovingBomb::wobble() const {
    if (u16(off_move) & kSettled) return;
    uint16_t by = u16(kCaughtBy), step = u16(kWobbleStep);
    u16(kWobbleStep) = uint16_t(step + 1);
    bool forward = by == 0 || by == 1;                      // towards the magnet above / at the right
    uint16_t offset = forward ? rom::magnet_wobble(step) : rom::magnet_wobble_back(step);
    if (offset == kWobbleEnd) u16(off_move) |= kSettled;
    else u16(by == 0 || by == 2 ? Y : X) += offset;
}

bool MovingBomb::caught_by_magnet() const {
    for (uint16_t i = 0; i < kMagnets; i++) {
        if (u16(kSides[i].distance_field) != 0) continue;
        u16(kCaughtBy) = i;
        u16(kWobbleStep) = 0;
        u16(off_move) |= kCaught;
        wram::tile(u16(Cell)) = wram::tile(u16(Cell)) | tile::Occupied;
        return true;
    }
    return false;
}

void MovingBomb::pull_towards(int side) const {
    if (!(u16(off_move) & kClaimed) && !Magnet::claim(u16(kSides[side].magnet_field))) return;
    Heading heading = kSides[side].heading;
    bool along_x = heading == Heading::Right || heading == Heading::Left;
    bool back = heading == Heading::Left || heading == Heading::Up;
    u16(off_target) += step_towards(heading);
    u16(State) = uint16_t((u16(State) & ~(RunsLeft | RunsUp)) | (back ? along_x ? RunsLeft : RunsUp : 0));
    u16(XSpeed) = along_x ? kPullSpeed : 0;
    u16(YSpeed) = along_x ? 0 : kPullSpeed;
    u16(off_move) |= kClaimed;
}

void MovingBomb::pull_tick_by_magnets() const {
    if (!reached_pull_cell()) return;
    look_for_magnets();
    if (u16(off_move) & kCaught) {
        wobble();
        return;
    }
    if (caught_by_magnet()) return;
    // The nearest magnet pulls; two equally near ones hold it where it is.
    for (uint16_t between = 1; between < kMagnetReach; between++) {
        int nearest = -1, count = 0;
        for (int i = kMagnets - 1; i >= 0; i--)
            if (u16(kSides[i].distance_field) == between) nearest = i, count++;
        if (!count) continue;
        if (count == 1) pull_towards(nearest);
        return;
    }
}

void MovingBomb::pulled_bomb_tick() const {
    bombs::Bomb bomb(u16(kPulledBomb));
    bool counts = (wram::u16(kFrameParity) & 1) && !(wram::u16(wram::addr::GameModeFlags) & game_mode::BombsWait);
    if (counts && bomb.fuse() != 1) bomb.fuse() = uint8_t(bomb.fuse() - 1);
    uint16_t cell = u16(Cell), gfx = u16(field::GfxCell);
    uint8_t type = type_of(wram::tile(cell));
    if (type == tile::Flame) {
        bomb.fuse() = 1;
        land_bomb(bomb);
        return;
    }
    if (type == tile_type::Item) {                          // it runs over an item: that is gone
        if (wram::tile_gfx(gfx) == item_picture::Skull) thrown::Thrown::debris_of(cell, gfx, wram::u16(kListTag));
        else stage::Map::restore(cell, gfx);
    }
    if (!bomb.held() && bomb.fuse() == 1) land_bomb(bomb);
}

void MovingBomb::update_pulled_bomb() const {
    move_and_tile();
    note_gfx_cell();
    pull_tick_by_magnets();
    pulled_bomb_tick();
}

// ---------------------------------------------------------------------------------------------
// $AF / $EF: a kicked bomb, and $B0: a walking one

void MovingBomb::stop_bomb() const {
    bombs::Bomb bomb(u16(kMoverBomb));
    bomb.state() |= kLifted;
    note_gfx_cell();
    land_bomb(bomb);
}

bool MovingBomb::moving_bomb_fuse() const {
    if (wram::u16(kFrameParity) & 1) return false;
    bombs::Bomb bomb(u16(kMoverBomb));
    if (bomb.fuse() > 1) {
        bomb.fuse() = uint8_t(bomb.fuse() - 1);
        return false;
    }
    stop_bomb();
    return true;
}

bool MovingBomb::lit_by_flame() const {
    if (wram::tile(u16(Cell)) != tile::Flame) return false;
    bombs::Bomb(u16(kMoverBomb)).fuse() = 1;
    stop_bomb();
    return true;
}

bool MovingBomb::kicked_bomb_blocked() const {
    uint16_t next = uint16_t(u16(Cell) + u16(off_step));
    wram::u16(wram::addr::LastCellTested) = next;
    uint16_t tile = wram::tile(next);
    if ((tile & tile::Solid) || tile == tile::BombTicking) return true;
    // Any object on the cell or heading for it, the players too.
    for (uint16_t i = 0; !(wram::u16(wram::addr::ObjectCells + i) & 0x8000); i += 2)
        if (wram::u16(wram::addr::ObjectCells + i) == next || wram::u16(wram::addr::ObjectTargetCells + i) == next)
            return true;
    return false;
}

void MovingBomb::update_kicked_bomb() const {
    common_tick();
    wram::u16(thrown::kTileUnderMovingBomb) = wram::tile(u16(Cell));
    if (moving_bomb_fuse() || lit_by_flame()) return;
    if (kicked_bomb_blocked()) stop_bomb();
}

void MovingBomb::update_walking_bomb() const {
    common_tick();
    wram::u16(thrown::kTileUnderMovingBomb) = wram::tile(u16(Cell));
    if (moving_bomb_fuse() || lit_by_flame()) return;
    if (u16(field::Chase) & kChases) {
        chase_update();
        return;
    }
    if (look_through_walls()) u16(field::Chase) |= kChases;
    if (walk() != Walked::Stepped) u16(AnimNumber) = kWalkingBombAnim;
}

// ---------------------------------------------------------------------------------------------
// $B1 / $F1: a bomb a mini-boss threw

void MovingBomb::follow_flight_path() const {
    if (u16(off_move) & kLanding) return;
    uint32_t path = wram::ptr24(base() + kFlightPath);
    u16(Flags) &= uint16_t(~kInvisible);
    uint16_t bits = wram::rom16(path);
    if (bits == kPathEnd) {
        come_down();
        return;
    }
    u16(State) = uint16_t((u16(State) & 0xFFF0) | bits);
    u16(XSpeed) = wram::rom16(path + 2);
    u16(YSpeed) = wram::rom16(path + 4);
    u16(kFlightPath) += kPathEntry;
}

void MovingBomb::come_down() const {
    u16(off_move) |= kLanding;
    update_tile();
    uint16_t cell = u16(Cell);
    if (!(wram::tile(cell) & tile::Occupied)) {
        if (first_player().u16(Cell) != cell) {
            u16(State) = 0;
            note_gfx_cell();
            if (!u16(kMoverBomb)) return;
            bombs::Bomb bomb(u16(kMoverBomb));
            put_down_bomb(bomb);
            work_out_blast(bomb);
            return;
        }
        thrown::Thrown(*this).hits_players();
    }
    // Something is there (a bomb, an item, a player): it hops one cell on.
    u16(off_move) &= uint16_t(~kLanding);
    stop_x();
    stop_y();
    uint32_t hop = rom::hop_path(u16(off_heading));
    for (int i = 0; i < 3; i++) u8(kFlightPath + i) = uint8_t(hop >> (8 * i));
}

void MovingBomb::update_thrown_bomb() const {
    if (!(u16(State) & 0x8000)) return;
    follow_flight_path();
    common_tick();
    wram::u16(thrown::kTileUnderMovingBomb) = wram::tile(u16(Cell));
}

}  // namespace enemy
