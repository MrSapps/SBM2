// The mini-bosses 0xA4-0xA8: the walk out of the gate while the intro runs, and the frame round the hunt.
#include <algorithm>

#include "bombs.hpp"
#include "enemy_mini_boss.hpp"
#include <algorithm>

#include "bombs.hpp"
#include "enemy_fields.hpp"
#include <algorithm>

#include "bombs.hpp"
#include "enemy_hunt.hpp"
#include <algorithm>

#include "bombs.hpp"
#include "stage.hpp"
#include "cells.hpp"

namespace enemy {
namespace {

constexpr uint16_t kWalkInStarted = 0x0001;
constexpr uint16_t kAsideOver = 0x0002;
constexpr uint16_t kAcrossOver = 0x0004;
constexpr uint16_t kAcrossPosed = 0x0200;       // the animation of a leg was set
constexpr uint16_t kAsidePosed = 0x0400;
constexpr uint16_t kUpPosed = 0x0800;
constexpr uint16_t kRightQuarter = 1, kBottomQuarter = 2;
constexpr uint16_t kRightHalfX = 0x90, kBottomHalfY = 0x88;
constexpr uint16_t kMiddleX = 0x82;             // the column it walks across to
constexpr uint16_t kIntroGate = 0x8400;         // the gate object: its cell solid, the boss waits
constexpr uint16_t kFirstSpawned = 0x8500;      // the first spawned object (the intro ends it)
constexpr uint16_t kGateSideOpen = 0xC2;        // a cell beside the column of this tile is open
constexpr uint16_t kSolid = 0x0080;
constexpr uint16_t kTileCode = 0x003F, kArrivalCode = 0x09;
// The frame round the hunt.
constexpr uint16_t kLingerLimit = 0xC0;
constexpr uint16_t kMarked = 0xFFFF;            // BlastMap: a blast reaches it
constexpr int16_t kBorderReach = 6;             // px the border looks reach
constexpr uint16_t kBorderTile = 0xC6;
constexpr uint16_t kTouchCleared[] = {0xD0, 0xC0, 0x68, 0xDA};

}  // namespace

void MiniBoss::start_walk_in() const {
    g_state->stage.walk_in = g_state->stage.walk_in | kWalkInStarted;
    for (const Object &o : {Object(ptr()), first_player()}) {
        o->flags = uint16_t(o->flags & ~kFlashing);
        o->palette = o->own_palette;
    }
    stop_on_cell_centre();
    uint16_t quarter = r_->x >= kRightHalfX ? kRightQuarter : 0;
    if (r_->y >= kBottomHalfY) quarter |= kBottomQuarter;
    g_state->stage.walk_in_quarter = quarter;
}

void MiniBoss::walk_in() const {
    if (!(g_state->stage.walk_in & kWalkInStarted)) start_walk_in();
    if (cells::tile(Object(kIntroGate)->cell) & kSolid) return;      // the gate is shut: it waits
    // The quarters: 0 top left, 1 top right, 2 bottom left, any other bottom right.
    uint16_t quarter = g_state->stage.walk_in_quarter;
    bool right = quarter != 0 && quarter != kBottomQuarter;
    bool bottom = quarter >= kBottomQuarter;
    uint16_t &state = g_state->stage.walk_in;
    if (!(state & kAsideOver)) {                            // along the gate's column until the way to the middle is open
        uint16_t tile = cells::tile(uint16_t(r_->cell + (right ? 0xFFFE : 2)));
        if (tile == kGateSideOpen || !(tile & kSolid)) {
            state = state | kAsideOver;
            stop_on_cell_centre();
            return;
        }
        if (!(state & kAsidePosed)) {
            state = state | kAsidePosed;
            r_->animation_flags = 0;
            r_->animation_number = bottom ? kChaseAnims.up : kChaseAnims.down;
        }
        r_->y = uint16_t(r_->y + (bottom ? 0xFFFF : 1));
        return;
    }
    if (!(state & kAcrossOver)) {                           // along the row to the middle column
        bool there = right ? r_->x <= kMiddleX : r_->x >= kMiddleX;
        if (there) {
            state = state | kAcrossOver;
            stop_on_cell_centre();
            return;
        }
        if (!(state & kAcrossPosed)) {
            state = state | kAcrossPosed;
            r_->animation_flags = 0;
            r_->animation_number = right ? kChaseAnims.left : kChaseAnims.right;
        }
        r_->x = uint16_t(r_->x + (right ? 0xFFFF : 1));
        return;
    }
    if (!(state & kUpPosed)) {                              // up until it stands on a tile of code 9: the intro is over
        state = state | kUpPosed;
        r_->animation_flags = 0;
        r_->animation_number = kChaseAnims.up;
    }
    r_->y = uint16_t(r_->y - 1);
    if ((cells::tile(r_->cell) & kTileCode) == kArrivalCode) {
        Object(kFirstSpawned)->state = 0;
        g_state->stage.intro_runs = 0;
    }
}

bool MiniBoss::intro_tick() const {
    if (!g_state->stage.intro_runs) return false;
    update_tile();
    flash();
    walk_in();
    return true;
}

void MiniBoss::linger() const {
    if (has(Move::Hurt)) return;
    const uint16_t cell = r_->cell;
    if (cell != g_state->enemies.linger_cell) {                   // on another cell: the count starts again
        g_state->enemies.linger_cell = cell;
        g_state->enemies.linger_count = 0;
        uint16_t mark = g_state->enemies.linger_mark;
        if (mark) cells::blast(mark) = 0;                // the old mark goes
        return;
    }
    uint16_t count = uint16_t(g_state->enemies.linger_count + 1);
    g_state->enemies.linger_count = count;
    if (count < kLingerLimit) {
        g_state->enemies.linger_mark = 0;
        return;
    }
    if (g_state->enemies.linger_mark) return;                     // already marked
    g_state->enemies.linger_mark = cell;
    cells::blast(cell) = kMarked;
}

void MiniBoss::look_for_border() const {
    struct Look { int16_t dx, dy; };
    bool touched = false;
    for (Look l : {Look{kBorderReach, 0}, Look{int16_t(-kBorderReach), 0}, Look{0, int16_t(-kBorderReach)},
                   Look{0, kBorderReach}}) {
        if (stage::Map::tile_under(uint16_t(r_->x + l.dx), uint16_t(r_->y + l.dy)).tile == kBorderTile) {
            touched = true;
            break;
        }
    }
    if (!touched) return;
    stop_on_cell_centre();
    r_->chase = r_->move = r_->animation_flags = r_->facing_shown = 0;
    r_->target = r_->cell;
    // (The original means to clear its own fields here, but clears the ends of the flames of the bomb it looked at.)
    if (!g_state->bombs.looked_at) return;
    auto &flames = g_state->bombs.record(g_state->bombs.looked_at).flames;
    Flame *const left = flames[int(bombs::Side::Left)], *const right = flames[int(bombs::Side::Right)];
    left[8] = {left[8].picture, 0, 0};
    left[9] = {};
    std::fill_n(right, 4, Flame{});
    right[4] = {0, 0, right[4].segment};
}

void MiniBoss::update() const {
    if (intro_tick()) return;
    flame_and_tick();
    if (kind_ == MiniBossKind::Lifter) lift_contact();
    else play_bombs();
    linger();
    look_for_border();
    if (kind_ == MiniBossKind::Lifter && r_->action) return;       // the lifter carries
    if (has(Move::Hurt)) {
        if (!has(Move::Recovered)) return;
        set_move_flags(Move::None);         // (the original keeps bits 14-15 first, then clears all)
        stop_on_cell_centre();
        Hunt(ptr()).reset();
    }
    if (has(Move::Moving)) return Hunt(ptr()).step();
    wander();
}

}  // namespace enemy
