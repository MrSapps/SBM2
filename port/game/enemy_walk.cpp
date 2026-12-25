// The walker core every enemy type builds on: the cells in the object lists, the neighbours, the choice
// of a direction, starting, continuing and ending a move, and the generic walker of the plain types.
// Replaces C1:6554 (cell taken), 6571 (neighbours), 6466 (random direction), 63BB (continue), 63F6 +
// 640A (start a move), 6366 + 6315 (move step), 77AD (stay in the lane) and 62D7 (generic walker).
#include "enemies.hpp"
#include "enemy_fields.hpp"
#include "rom.hpp"
#include "stage.hpp"
#include "tiles.hpp"

namespace enemy {
namespace {

constexpr uint16_t kFirstEnemyEntry = 8;      // the first entries of the object lists are the players
constexpr uint16_t kListEnd = 0xFFFF;
constexpr uint16_t kTopRowEnd = 0x80;         // cells below this offset have no row above them
constexpr uint16_t kMapSize = 0x2000;         // the cell maps are 32 rows of $80 bytes
constexpr uint16_t kHeadings = 4;             // up, down, left, right
constexpr uint16_t kHiddenFlag = 0x0040;      // Flags: hidden: no cell, no contact
constexpr uint16_t kMountHidden = 0x4000;     // +$BE bit 14: a Teleporter that is away
// What stays of the move flags when a move ends: all but Moving (a finished step), or only the
// type's own bits (bits 8-14: a stopped walker forgets its low byte too).
constexpr Move kKeepAfterFinish = Move(0x7FFF);
constexpr Move kKeepAfterStop = Move(0x7F00);
constexpr Move kKeepOnResume = Move(0xC000);  // Moving and the type bit 14: what a hurt enemy keeps

// The four headings in the order an enemy's random pick numbers them (0 up, 1 down, 2 left, 3
// right): where the neighbour's tile and cell are kept in the record (+$D2.. / +$C2..), the
// walking animation, the direction bits (+$6C) and the cell step (+$4A).
uint16_t heading_tile_field(uint16_t h) { return wram::rom16(0xC5D910u + h * 4u); }
uint16_t heading_cell_field(uint16_t h) { return wram::rom16(0xC5D912u + h * 4u); }
uint16_t heading_anim(uint16_t h) { return wram::rom16(0xC5D920u + h * 4u); }
uint16_t heading_bits(uint16_t h) { return wram::rom16(0xC5D922u + h * 4u); }
uint16_t heading_step(uint16_t h) { return wram::rom16(0xC5D930u + h * 4u); }

// The end of a list scan is marked by bit 15 of the entry.
struct CellScan { bool taken; uint16_t index; };
CellScan scan_cells(uint16_t cell) {
    for (uint16_t i = kFirstEnemyEntry;; i += 2) {
        uint16_t there = wram::u16(wram::addr::ObjectCells + i);
        if (there & 0x8000) return {false, i};
        if (there == cell) return {true, i};
        if (wram::u16(wram::addr::ObjectTargetCells + i) == cell) return {true, i};
    }
}

}  // namespace

bool Enemy::cell_taken(uint16_t cell) { return scan_cells(cell).taken; }

void Enemy::note_cells() const {
    uint16_t index = kFirstEnemyEntry;
    while (wram::u16(wram::addr::ObjectList + index) != kListEnd && wram::u16(wram::addr::ObjectList + index) != ptr())
        index += 2;
    if (wram::u16(wram::addr::ObjectList + index) == kListEnd) return;
    uint16_t kind = u16(Kind);
    bool hidden = (u16(Flags) & kHiddenFlag) ||
                  ((kind == uint16_t(EnemyType::Shooter) || kind == uint16_t(EnemyType::Teleporter)) &&
                   (u16(field::Mount) & kMountHidden));
    wram::u16(wram::addr::ObjectTargetCells + index) = hidden ? 0 : uint16_t(u16(off_target));
    wram::u16(wram::addr::ObjectCells + index) = hidden ? 0 : uint16_t(u16(Cell));
}

uint16_t Enemy::note_gfx_cell() const {
    uint16_t gfx = stage::Map::gfx_index_at(u16(X), u16(Y));
    wram::u16(kLastCellTested) = gfx;
    u16(field::GfxCell) = gfx;
    return gfx;
}

void Enemy::read_neighbours() const {
    uint16_t cell = u16(Cell);
    if (uint16_t(cell - kTopRowEnd) >= kMapSize) return;   // the top row has no row above
    for (uint16_t h = 0; h < kHeadings; h++) {
        uint16_t next = uint16_t(cell + heading_step(h));
        u16(heading_cell_field(h)) = next;
        u16(heading_tile_field(h)) = wram::tile(next);
    }
}

uint16_t Enemy::heading_index(Heading h) {
    switch (h) {
    case Heading::Up: return 0;
    case Heading::Down: return 1;
    case Heading::Left: return 2;
    case Heading::Right: return 3;
    }
    return 3;
}

uint16_t Enemy::neighbour_tile(uint16_t h) const { return u16(heading_tile_field(h)); }

void Enemy::release_own_entry() const {
    for (uint16_t i = kFirstEnemyEntry;; i += 2) {
        uint16_t object = wram::u16(wram::addr::ObjectList + i);
        if (object == kListEnd) return;
        if (object == ptr()) {
            wram::u16(wram::addr::ObjectCells + i) = 0;
            wram::u16(wram::addr::ObjectTargetCells + i) = 0;
            return;
        }
        // (The original compares with the cell tested last, whoever tested it: an enemy that
        // has just picked its target blocks the release of every later one this frame.)
        if (wram::u16(wram::addr::ObjectTargetCells + i) == wram::u16(kLastCellTested)) return;
    }
}

bool Enemy::count_down_wait() const {
    uint16_t wait = u16(off_wait);
    // (A wait that runs out is not written back: it stays 1.)
    if (wait && --wait) {
        u16(off_wait) = wait;
        return true;
    }
    return false;
}

bool Enemy::try_pick_direction() const {
    if (count_down_wait()) return false;
    release_own_entry();
    return pick_heading(wram::u16(wram::addr::RandomWord) & 3);
}

bool Enemy::pick_heading(uint16_t h) const {
    uint16_t tile = neighbour_tile(h);
    if ((tile & tile::Solid) || tile == tile::BombTicking) return false;
    return take_heading(h);
}

bool Enemy::take_heading(uint16_t h) const {
    uint16_t cell = u16(heading_cell_field(h));
    wram::u16(kLastCellTested) = cell;
    if (scan_cells(cell).taken) return false;
    u16(off_action) = 0;
    u16(off_target) = cell;
    u16(AnimNumber) = heading_anim(h);
    u16(off_step) = heading_step(h);
    u16(off_heading) = heading_bits(h);
    return true;
}

void Enemy::start_move() const {
    set_move_flags(move_flags() | Move::Moving);
    u16(AnimFlags) &= uint16_t(~kRestartAnim);
    set_velocity();
}

void Enemy::set_velocity() const {
    stop_y();
    stop_x();
    u16(State) &= ~(RunsLeft | RunsUp);
    if (moves_horizontally()) {
        if (heads(Heading::Left)) u16(State) |= RunsLeft;
        u16(XSpeed) = u16(off_speed);
        u16(XSpeedFrac) = u16(off_speed_frac);
    } else {
        if (heads(Heading::Up)) u16(State) |= RunsUp;
        u16(YSpeed) = u16(off_speed);
        u16(YSpeedFrac) = u16(off_speed_frac);
    }
}

bool Enemy::try_continue() const {
    uint16_t cell = uint16_t(u16(Cell) + u16(off_step));
    wram::u16(kLastCellTested) = cell;
    uint16_t tile = wram::tile(cell);
    if ((tile & tile::Solid) || tile == tile::BombTicking) return false;
    if (scan_cells(cell).taken) return false;
    u16(off_target) = cell;
    return true;
}

void Enemy::keep_to_lane() const {
    stage::CellCentre at = stage::Map::centre(u16(Cell));
    if (moves_horizontally()) u16(Y) = at.y;
    else u16(X) = at.x;
}

Reach Enemy::reach() const {
    keep_to_lane();
    uint16_t target = target_cell();
    uint16_t tile = wram::tile(target);
    if (tile == tile::BombTicking || (tile & tile::Solid)) return Reach::Blocked;
    if (u16(Cell) != target) return Reach::NotThere;
    if (!near_cell_centre(rom::enemy_centre_tolerance(u16(off_speed)))) return Reach::NotCentred;
    return Reach::Centred;
}

void Enemy::stop_on_cell_centre() const {
    stop_y();
    stop_x();
    stage::CellCentre at = stage::Map::centre(u16(Cell));
    u16(X) = at.x;
    u16(Y) = at.y;
}

void Enemy::stop_for_a_while(Move keep, uint16_t rest) const {
    u16(off_wait) = rest;
    stop_at_cell_centre();
    set_move_flags(move_flags() & keep);
}

StepResult Enemy::move_step() const { return step_or_rest(kStandStill); }

StepResult Enemy::step_or_rest(uint16_t rest) const {
    Reach r = reach();
    if (r == Reach::NotThere || r == Reach::NotCentred) return StepResult::Walking;
    if (r == Reach::Centred && try_continue()) return StepResult::Walking;
    stop_for_a_while(kKeepAfterStop, rest);
    return StepResult::Stopped;
}

StepResult Enemy::finish_step() const {
    Reach r = reach();
    if (r == Reach::NotThere || r == Reach::NotCentred) return StepResult::Walking;
    stop_for_a_while(kKeepAfterFinish, kStandStill);
    return StepResult::Stopped;
}

Resume Enemy::hurt_check() const {
    if (!has(Move::Hurt)) return Resume::NotHurt;
    return has(Move::Recovered) ? Resume::Resumed : Resume::Frozen;
}

void Enemy::forget_hurt() const { set_move_flags(move_flags() & kKeepOnResume); }

bool Enemy::frozen_by_hurt() const {
    Resume r = hurt_check();
    if (r == Resume::Resumed) {
        forget_hurt();
        start_move();
    }
    return r == Resume::Frozen;
}

Walked Enemy::walk() const {
    if (moving()) {
        move_step();
        return Walked::Stepped;
    }
    return wander() ? Walked::Started : Walked::Idle;
}

bool Enemy::wander() const {
    read_neighbours();
    if (!try_pick_direction()) return false;
    start_move();
    return true;
}

Walked Enemy::update_generic() const {
    flame_and_tick();
    if (frozen_by_hurt()) return Walked::Idle;
    return walk();
}

}  // namespace enemy
