// Bombs on the move, which the enemy update runs as objects of their own: pulled by a magnet
// ($A9 / $E9), kicked ($AF / $EF) or walking ($B0) for a mini-boss, thrown along a path ($B1 / $F1).
#include "bombs.hpp"
#include "enemies_carried.hpp"
#include "enemy_fields.hpp"
#include "magnet.hpp"
#include "object_list.hpp"
#include "wram.hpp"
#include "stage.hpp"
#include "thrown.hpp"
#include "tiles.hpp"
#include "data.hpp"

// The tables in the ROM that only this file reads.
namespace rom {
// How a bomb shakes once a magnet has it, a frame at a time ($8000 ends it): up / right (C5:D880),
// down / left (C5:D88E).
inline uint16_t magnet_wobble(uint16_t step) { return wram::rom16(data::at(data::Name::EnemiesCarriedMagnetWobble) + uint16_t(step * 2)); }
inline uint16_t magnet_wobble_back(uint16_t step) { return wram::rom16(data::at(data::Name::EnemiesCarriedMagnetWobbleBack) + uint16_t(step * 2)); }
// The flight path of a hop of one cell towards `heading` (bits).
inline uint32_t hop_path(uint16_t heading) { return wram::rom24(wram::rom24(data::at(data::Name::ThrowPaths)) + uint16_t(heading * 4)); }
}  // namespace rom

namespace enemy {
namespace {

constexpr uint16_t kLifted = 0x0100;            // bomb state: it has been moved
constexpr uint16_t kOffScreenX = 0x1FF, kOffScreenY = 0xF0;

// Landing.
constexpr uint16_t kLastingThrow = 0x0010;      // Status: in battle its fuse gets $38 ticks at least
constexpr uint8_t kLastingFuse = 0x38;
constexpr uint8_t kPowerRange = 9;
constexpr uint16_t kPulledKind = 0xE9;

// The magnet pull (+$C0).
constexpr uint16_t kClaimed = 0x0001, kCaught = 0x8000, kSettled = 0x4000;
constexpr int kMagnets = 4, kMagnetReach = 4;
struct MagnetSide { Heading heading; uint16_t tile; };
constexpr MagnetSide kSides[kMagnets] = {
    {Heading::Up, 0xE0},
    {Heading::Right, 0xE1},
    {Heading::Down, 0xD2},
    {Heading::Left, 0xD5},
};
constexpr uint16_t kNoMagnet = 0xFFFF;
constexpr uint16_t kWobbleEnd = 0x8000;
constexpr uint16_t kPullSpeed = 2;
constexpr uint16_t kPullTolerance = 2;

// The walking bomb.
constexpr uint16_t kWalkingBombAnim = 0x14;
// The thrown one.
constexpr uint16_t kLanding = 0x0001;           // +$C0
constexpr uint16_t kPathEnd = 0xFFFF;
constexpr uint16_t kPathEntry = 6;
constexpr uint16_t kInvisible = 0x0040;         // Flags

uint8_t type_of(uint16_t tile) { return tile & tile::TypeMask; }

}  // namespace

// ---------------------------------------------------------------------------------------------
// Landing

void MovingBomb::vanish_off_screen() const {
    r_->state = 0;
    r_->mode = 0;
    stop_x();
    stop_y();
    r_->x = kOffScreenX;
    r_->y = kOffScreenY;
}

void MovingBomb::put_down_bomb(bombs::Bomb bomb) const {
    uint16_t cell = r_->cell;
    bomb.cell() = cell;
    cells::tile(cell) = tile::BombTicking;
    bomb.gfx() = r_->place;
    bomb.state() &= uint16_t(~bombs::state::Frozen);
}

void MovingBomb::work_out_blast(bombs::Bomb bomb) {
    for (bombs::Side side : {bombs::Side::Up, bombs::Side::Down, bombs::Side::Left, bombs::Side::Right})
        bomb.extend(side);
}

void MovingBomb::reset_range(bombs::Bomb bomb) const {
    uint16_t stage = g_state->stage.number;
    if (stage != 6 && (stage & 0xF0) != 0x10) return;
    for (const CellPlace &spot : g_state->field.special)
        if (spot.cell == r_->cell) {
            bomb.range() = kPowerRange;
            return;
        }
    if (r_->kind == kPulledKind) bomb.range() = first_player()->kit.range;
}

void MovingBomb::land_bomb(bombs::Bomb bomb) const {
    vanish_off_screen();
    put_down_bomb(bomb);
    bool battle = g_state->mode.flags & game_mode::Battle;
    if (battle && (r_->status & kLastingThrow) && bomb.fuse() < kLastingFuse) bomb.fuse() = kLastingFuse;
    reset_range(bomb);
    work_out_blast(bomb);
    if (type_of(g_state->bombs.tile_under) == tile::Flame) {
        bomb.state() |= bombs::state::TicksAlways;
        bomb.fuse() = 1;
    }
}

// ---------------------------------------------------------------------------------------------
// $A9 / $E9: a bomb a magnet pulls

bool MovingBomb::reached_pull_cell() const {
    if (target_cell() != r_->cell || !near_cell_centre(kPullTolerance)) return false;
    stop_on_cell_centre();
    return true;
}

void MovingBomb::look_for_magnets() const {
    for (int i = 0; i < kMagnets; i++) {
        const MagnetSide &side = kSides[i];
        uint16_t cell = r_->cell;
        r_->magnet_distances[i] = kNoMagnet;
        for (uint16_t between = 0; between < kMagnetReach; between++) {
            cell = uint16_t(cell + step_towards(side.heading));
            if (side.heading == Heading::Up && (cell & 0x8000)) break;
            uint16_t tile = cells::tile(cell);
            if (tile == side.tile) {
                r_->magnet_cells[i] = cell;
                r_->magnet_distances[i] = between;
                break;
            }
            if (tile & (tile::Solid | tile::Occupied)) break;
        }
    }
}

void MovingBomb::wobble() const {
    if (r_->move & kSettled) return;
    uint16_t by = r_->caught_by, step = r_->wobble_step;
    r_->wobble_step = uint16_t(step + 1);
    bool forward = by == 0 || by == 1;                      // towards the magnet above / at the right
    uint16_t offset = forward ? rom::magnet_wobble(step) : rom::magnet_wobble_back(step);
    if (offset == kWobbleEnd) r_->move |= kSettled;
    else (by == 0 || by == 2 ? r_->y : r_->x) += offset;
}

bool MovingBomb::caught_by_magnet() const {
    for (uint16_t i = 0; i < kMagnets; i++) {
        if (r_->magnet_distances[i] != 0) continue;
        r_->caught_by = i;
        r_->wobble_step = 0;
        r_->move |= kCaught;
        cells::tile(r_->cell) = cells::tile(r_->cell) | tile::Occupied;
        return true;
    }
    return false;
}

void MovingBomb::pull_towards(int side) const {
    if (!(r_->move & kClaimed) && !Magnet::claim(r_->magnet_cells[side])) return;
    Heading heading = kSides[side].heading;
    bool along_x = heading == Heading::Right || heading == Heading::Left;
    bool back = heading == Heading::Left || heading == Heading::Up;
    r_->target += step_towards(heading);
    r_->state = uint16_t((r_->state & ~(RunsLeft | RunsUp)) | (back ? along_x ? RunsLeft : RunsUp : 0));
    r_->x_speed = along_x ? kPullSpeed : 0;
    r_->y_speed = along_x ? 0 : kPullSpeed;
    r_->move |= kClaimed;
}

void MovingBomb::pull_tick_by_magnets() const {
    if (!reached_pull_cell()) return;
    look_for_magnets();
    if (r_->move & kCaught) {
        wobble();
        return;
    }
    if (caught_by_magnet()) return;
    // The nearest magnet pulls; two equally near ones hold it where it is.
    for (uint16_t between = 1; between < kMagnetReach; between++) {
        int nearest = -1, count = 0;
        for (int i = kMagnets - 1; i >= 0; i--)
            if (r_->magnet_distances[i] == between) nearest = i, count++;
        if (!count) continue;
        if (count == 1) pull_towards(nearest);
        return;
    }
}

void MovingBomb::pulled_bomb_tick() const {
    bombs::Bomb bomb(r_->pulled_bomb);
    bool counts = (g_state->frame.shown & 1) && !(g_state->mode.flags & game_mode::BombsWait);
    if (counts && bomb.fuse() != 1) bomb.fuse() = uint8_t(bomb.fuse() - 1);
    uint16_t cell = r_->cell, gfx = r_->place;
    uint8_t type = type_of(cells::tile(cell));
    if (type == tile::Flame) {
        bomb.fuse() = 1;
        land_bomb(bomb);
        return;
    }
    if (type == tile_type::Item) {                          // it runs over an item: that is gone
        if (cells::picture(gfx) == item_picture::Skull) thrown::Thrown::debris_of(cell, gfx);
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
    bombs::Bomb bomb(r_->carried);
    bomb.state() |= kLifted;
    note_gfx_cell();
    land_bomb(bomb);
}

bool MovingBomb::moving_bomb_fuse() const {
    if (g_state->frame.shown & 1) return false;
    bombs::Bomb bomb(r_->carried);
    if (bomb.fuse() > 1) {
        bomb.fuse() = uint8_t(bomb.fuse() - 1);
        return false;
    }
    stop_bomb();
    return true;
}

bool MovingBomb::lit_by_flame() const {
    if (cells::tile(r_->cell) != tile::Flame) return false;
    bombs::Bomb(r_->carried).fuse() = 1;
    stop_bomb();
    return true;
}

bool MovingBomb::kicked_bomb_blocked() const {
    uint16_t next = uint16_t(r_->cell + r_->step);
    g_state->objects.last_cell_tested = next;
    uint16_t tile = cells::tile(next);
    if ((tile & tile::Solid) || tile == tile::BombTicking) return true;
    // Any object on the cell or heading for it, the players too.
    for (const object_list::Listed &o : object_list::all())
        if (o.cell() == next || o.target() == next) return true;
    return false;
}

void MovingBomb::update_kicked_bomb() const {
    common_tick();
    g_state->bombs.tile_under = cells::tile(r_->cell);
    if (moving_bomb_fuse() || lit_by_flame()) return;
    if (kicked_bomb_blocked()) stop_bomb();
}

void MovingBomb::update_walking_bomb() const {
    common_tick();
    g_state->bombs.tile_under = cells::tile(r_->cell);
    if (moving_bomb_fuse() || lit_by_flame()) return;
    if (r_->chase & kChases) {
        chase_update();
        return;
    }
    if (look_through_walls()) r_->chase |= kChases;
    if (walk() != Walked::Stepped) r_->animation_number = kWalkingBombAnim;
}

// ---------------------------------------------------------------------------------------------
// $B1 / $F1: a bomb a mini-boss threw

void MovingBomb::follow_flight_path() const {
    if (r_->move & kLanding) return;
    uint32_t path = r_->flight;
    r_->flags &= uint16_t(~kInvisible);
    uint16_t bits = wram::rom16(path);
    if (bits == kPathEnd) {
        come_down();
        return;
    }
    r_->state = uint16_t((r_->state & 0xFFF0) | bits);
    r_->x_speed = wram::rom16(path + 2);
    r_->y_speed = wram::rom16(path + 4);
    r_->flight.skip(kPathEntry);
}

void MovingBomb::come_down() const {
    r_->move |= kLanding;
    update_tile();
    uint16_t cell = r_->cell;
    if (!(cells::tile(cell) & tile::Occupied)) {
        if (first_player()->cell != cell) {
            r_->state = 0;
            note_gfx_cell();
            if (!r_->carried) return;
            bombs::Bomb bomb(r_->carried);
            put_down_bomb(bomb);
            work_out_blast(bomb);
            return;
        }
        thrown::Thrown(*this).hits_players();
    }
    // Something is there (a bomb, an item, a player): it hops one cell on.
    r_->move &= uint16_t(~kLanding);
    stop_x();
    stop_y();
    r_->flight = rom::hop_path(r_->heading);
}

void MovingBomb::update_thrown_bomb() const {
    if (!(r_->state & 0x8000)) return;
    follow_flight_path();
    common_tick();
    g_state->bombs.tile_under = cells::tile(r_->cell);
}

}  // namespace enemy
