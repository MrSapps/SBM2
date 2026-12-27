// The walker core every enemy type builds on: the cells in the object lists, the neighbours, the choice
// of a direction, starting, continuing and ending a move, and the generic walker of the plain types.
// Replaces C1:6554 (cell taken), 6571 (neighbours), 6466 (random direction), 63BB (continue), 63F6 +
// 640A (start a move), 6366 + 6315 (move step), 77AD (stay in the lane) and 62D7 (generic walker).
#include "enemies.hpp"
#include "enemy_fields.hpp"
#include "object_list.hpp"
#include "rom.hpp"
#include "stage.hpp"
#include "tiles.hpp"
#include "shared_constants.hpp"
#include "wram.hpp"
#include "data.hpp"

namespace enemy {
namespace {

constexpr uint16_t kFirstEnemyEntry = 4;      // the first entries of the object lists are the players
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
uint16_t heading_anim(uint16_t h) { return wram::rom16(data::at(data::Name::EnemyWalkHeadingAnim) + h * 4u); }
uint16_t heading_bits(uint16_t h) { return wram::rom16(data::at(data::Name::EnemyWalkHeadingBits) + h * 4u); }
uint16_t heading_step(uint16_t h) { return wram::rom16(data::at(data::Name::EnemyWalkHeadingStep) + h * 4u); }

}  // namespace

bool Enemy::cell_taken(uint16_t cell) {
    for (const object_list::Listed &o : object_list::from(kFirstEnemyEntry))
        if (o.cell() == cell || o.target() == cell) return true;
    return false;
}

void Enemy::note_cells() const {
    uint16_t kind = r_->kind;
    bool hidden = (r_->flags & kHiddenFlag) ||
                  ((kind == uint16_t(EnemyType::Shooter) || kind == uint16_t(EnemyType::Teleporter)) &&
                   (r_->mount_state & kMountHidden));
    for (const object_list::Listed &o : object_list::from(kFirstEnemyEntry)) {
        if (o.ptr() != ptr()) continue;
        o.target() = hidden ? 0 : r_->target;
        o.cell() = hidden ? 0 : r_->cell;
        return;
    }
}

uint16_t Enemy::note_gfx_cell() const {
    uint16_t gfx = stage::Map::gfx_index_at(r_->x, r_->y);
    g_state->objects.last_cell_tested = gfx;
    r_->place = gfx;
    return gfx;
}

void Enemy::read_neighbours() const {
    uint16_t cell = r_->cell;
    if (uint16_t(cell - kTopRowEnd) >= kMapSize) return;   // the top row has no row above
    for (uint16_t h = 0; h < kHeadings; h++) {
        uint16_t next = uint16_t(cell + heading_step(h));
        r_->neighbour_cells[h] = next;
        r_->neighbour_tiles[h] = cells::tile(next);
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

uint16_t Enemy::neighbour_tile(uint16_t h) const { return r_->neighbour_tiles[h]; }

void Enemy::release_own_entry() const {
    for (const object_list::Listed &o : object_list::from(kFirstEnemyEntry)) {
        if (o.ptr() == ptr()) {
            o.cell() = 0;
            o.target() = 0;
            return;
        }
        // (The original compares with the cell tested last, whoever tested it: an enemy that
        // has just picked its target blocks the release of every later one this frame.)
        if (o.target() == g_state->objects.last_cell_tested) return;
    }
}

bool Enemy::count_down_wait() const {
    uint16_t wait = r_->wait;
    // (A wait that runs out is not written back: it stays 1.)
    if (wait && --wait) {
        r_->wait = wait;
        return true;
    }
    return false;
}

bool Enemy::try_pick_direction() const {
    if (count_down_wait()) return false;
    release_own_entry();
    return pick_heading(g_state->random.numbers[0] & 3);
}

bool Enemy::pick_heading(uint16_t h) const {
    uint16_t tile = neighbour_tile(h);
    if ((tile & tile::Solid) || tile == tile::BombTicking) return false;
    return take_heading(h);
}

bool Enemy::take_heading(uint16_t h) const {
    uint16_t cell = r_->neighbour_cells[h];
    g_state->objects.last_cell_tested = cell;
    if (cell_taken(cell)) return false;
    r_->action = 0;
    r_->target = cell;
    r_->animation_number = heading_anim(h);
    r_->step = heading_step(h);
    r_->heading = heading_bits(h);
    return true;
}

void Enemy::start_move() const {
    set_move_flags(move_flags() | Move::Moving);
    r_->animation_flags &= uint16_t(~kRestartAnim);
    set_velocity();
}

void Enemy::set_velocity() const {
    stop_y();
    stop_x();
    r_->state &= ~(RunsLeft | RunsUp);
    if (moves_horizontally()) {
        if (heads(Heading::Left)) r_->state |= RunsLeft;
        r_->x_speed = r_->speed;
        r_->x_speed_fraction = r_->speed_fraction;
    } else {
        if (heads(Heading::Up)) r_->state |= RunsUp;
        r_->y_speed = r_->speed;
        r_->y_speed_fraction = r_->speed_fraction;
    }
}

bool Enemy::try_continue() const {
    uint16_t cell = uint16_t(r_->cell + r_->step);
    g_state->objects.last_cell_tested = cell;
    uint16_t tile = cells::tile(cell);
    if ((tile & tile::Solid) || tile == tile::BombTicking) return false;
    if (cell_taken(cell)) return false;
    r_->target = cell;
    return true;
}

void Enemy::keep_to_lane() const {
    stage::CellCentre at = stage::Map::centre(r_->cell);
    if (moves_horizontally()) r_->y = at.y;
    else r_->x = at.x;
}

Reach Enemy::reach() const {
    keep_to_lane();
    uint16_t target = target_cell();
    uint16_t tile = cells::tile(target);
    if (tile == tile::BombTicking || (tile & tile::Solid)) return Reach::Blocked;
    if (r_->cell != target) return Reach::NotThere;
    if (!near_cell_centre(rom::enemy_centre_tolerance(r_->speed))) return Reach::NotCentred;
    return Reach::Centred;
}

void Enemy::stop_on_cell_centre() const {
    stop_y();
    stop_x();
    stage::CellCentre at = stage::Map::centre(r_->cell);
    r_->x = at.x;
    r_->y = at.y;
}

void Enemy::stop_for_a_while(Move keep, uint16_t rest) const {
    r_->wait = rest;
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
