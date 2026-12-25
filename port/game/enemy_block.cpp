// The block layer $87 and the block passer $8E.
#include "enemy_block.hpp"
#include "enemy_fields.hpp"
#include "rom.hpp"
#include "tiles.hpp"

namespace enemy {
namespace {

// $87.
constexpr uint16_t kMovesCounted = 0xBE;          // the moves it started since the last block ...
constexpr uint16_t kMovesPerBlock = 3;            // ... a block every third
constexpr uint16_t kLaidBlockGfx = 0x0C02;        // the graphics word of the soft block
// $8E: the tiles that stop it.
constexpr uint16_t kPasserWallA = 0xC5, kPasserWallB = 0xC6;
constexpr uint16_t kSetOffCount = 0xBE;           // cleared when it sets off (nothing reads it)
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
    uint16_t count = uint16_t(u16(kMovesCounted) + 1);
    u16(kMovesCounted) = count;
    if (count < kMovesPerBlock) return;
    if (wram::tile(u16(Cell)) != tile::Empty) return;
    wram::tile(u16(Cell)) = tile::SoftBlock;
    wram::tile_gfx(note_gfx_cell()) = kLaidBlockGfx;
    u16(kMovesCounted) = 0;
}

void BlockLayer::update() const {
    if (update_generic() == Walked::Started) lay_block();
}

bool BlockPasser::try_pass_on() const {
    uint16_t cell = uint16_t(u16(Cell) + u16(off_step));
    wram::u16(kLastCellTested) = cell;
    if (stops_passer(wram::tile(cell))) return false;
    if (cell_taken(cell)) return false;
    u16(off_target) = cell;
    return true;
}

void BlockPasser::pass_step() const {
    keep_to_lane();
    if (!stops_passer_target(wram::tile(target_cell()))) {
        if (u16(Cell) != target_cell()) return;
        if (!near_cell_centre(rom::enemy_centre_tolerance(u16(off_speed)))) return;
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
        h = wram::u16(wram::addr::RandomWord) & 3;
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
        u16(kSetOffCount) = 0;
    }
}

}  // namespace enemy
