// The block layer 0x87 and the block passer 0x8E.
#include "enemy_block.hpp"
#include "enemy_fields.hpp"
#include "tables.hpp"
#include "tiles.hpp"
#include "cells.hpp"

namespace enemy {
namespace {

// 0x87.
constexpr uint16_t kMovesPerBlock = 3;            // ... a block every third
constexpr uint16_t kLaidBlockGfx = 0x0C02;        // the graphics word of the soft block
// 0x8E: the tiles that stop it.
constexpr uint16_t kPasserWallA = 0xC5, kPasserWallB = 0xC6;
constexpr uint16_t kSightRange = 8;
constexpr Move kKeepAfterStop = Move(0x7F00);     // only the type's own bits stay when a move stops

bool stops_passer_target(uint16_t tile) {        // (the target cell of a move)
    return tile == tile::BombTicking || tile == kPasserWallB || tile == kPasserWallA;
}
bool stops_passer(uint16_t tile) {               // (a cell it is to go into)
    return tile == kPasserWallB || tile == kPasserWallA || tile == tile::BombTicking || tile == tile::Flame;
}

}  // namespace

void BlockLayer::lay_block() const {
    uint16_t count = uint16_t(r_->moves_counted + 1);
    r_->moves_counted = count;
    if (count < kMovesPerBlock) return;
    if (cells::tile(r_->cell) != tile::Empty) return;
    cells::tile(r_->cell) = tile::SoftBlock;
    cells::picture(note_gfx_cell()) = kLaidBlockGfx;
    r_->moves_counted = 0;
}

void BlockLayer::update() const {
    if (update_generic() == Walked::Started) lay_block();
}

bool BlockPasser::try_pass_on() const {
    uint16_t cell = uint16_t(r_->cell + r_->step);
    g_state->objects.last_cell_tested = cell;
    if (stops_passer(cells::tile(cell))) return false;
    if (cell_taken(cell)) return false;
    r_->target = cell;
    return true;
}

void BlockPasser::pass_step() const {
    keep_to_lane();
    if (!stops_passer_target(cells::tile(target_cell()))) {
        if (r_->cell != target_cell()) return;
        if (!near_cell_centre(tables::enemy_centre_tolerance(r_->speed))) return;
        if (try_pass_on()) return;
    }
    stop_for_a_while(kKeepAfterStop, kStandStill);
}

bool BlockPasser::pick_pass_direction() const {
    uint16_t h;
    if (auto sight = look_around(kSightRange)) {
        h = heading_index(sight->way);
    } else {
        if (count_down_wait()) return false;
        release_own_entry();
        h = g_state->random.numbers[0] & 3;
    }
    if (stops_passer(neighbour_tile(h))) return false;
    if (!take_heading(h)) return false;
    note_cells();
    return true;
}

void BlockPasser::update() const {
    flame_and_tick();
    if (frozen_by_hurt()) return;
    if (moving()) return pass_step();
    read_neighbours();
    if (pick_pass_direction()) {
        start_move();
        r_->moves_counted = 0;
    }
}

}  // namespace enemy
