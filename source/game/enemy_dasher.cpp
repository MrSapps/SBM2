// The dasher 0x86 and the lurker 0x8B.
#include "enemy_dasher.hpp"
#include "enemy_fields.hpp"
#include "tables.hpp"
#include "tiles.hpp"
#include "cells.hpp"

namespace enemy {
namespace {

// 0x86.
constexpr uint16_t kWarmFrames = 0x40;            // ... up to 64
constexpr uint16_t kDashCells = 4;                // ... at most
constexpr uint16_t kDashRest = 0x80;              // frames it rests after a dash
constexpr uint16_t kDashRestAnim = 0x12;
constexpr uint16_t kDashSightRange = 8;
constexpr Move kKeepAfterStop = Move(0x7F00);     // only the type's own bits stay when a move stops
// 0x8B.
constexpr uint16_t kLurkRest = 0x500;             // frames it rests where a move stopped
constexpr uint16_t kLurkCrouchAt = 0x20;          // ... crouching for the last of them
constexpr uint16_t kLurkCrouchAnim = 0x16;
constexpr uint16_t kLurkRestAnim = 0x12;

bool blocked_tile(uint16_t tile) { return tile == tile::BombTicking || (tile & tile::Solid); }

// Start the animation `anim` from its first frame (the timer and the restart flag cleared).
void start_pose(const Enemy &e, uint16_t anim) {
    e->timer = 0;
    e->animation_flags &= uint16_t(~kRestartAnim);
    e->animation_number = anim;
}

}  // namespace

bool Dasher::warming_up() const {
    uint16_t n = r_->warm_count;
    if (n >= kWarmFrames) return false;
    r_->warm_count = uint16_t(n + 1);
    r_->wait = 0;
    return true;
}

void Dasher::dash_step() const {
    keep_to_lane();
    // The cell on from its own and the target cell must be free; then it counts the cells it has dashed.
    bool stops = blocked_tile(cells::tile(uint16_t(r_->cell + r_->step))) || blocked_tile(cells::tile(target_cell()));
    if (!stops) {
        if (r_->cell != target_cell()) return;
        if (!near_cell_centre(tables::enemy_centre_tolerance(r_->speed))) return;
        uint16_t cells = uint16_t(r_->dashed_cells + 1);
        r_->dashed_cells = cells;
        if (cells < kDashCells && try_continue()) return;
    }
    stop_for_a_while(kKeepAfterStop, kDashRest);
    start_pose(*this, kDashRestAnim);
}

bool Dasher::pick_dash_direction() const {
    if (count_down_wait()) return false;
    release_own_entry();
    auto sight = look_around(kDashSightRange);
    uint16_t h = sight ? heading_index(sight->way) : uint16_t(g_state->random.numbers[0] & 3);
    if (!pick_heading(h)) return false;
    r_->dashed_cells = 0;
    return true;
}

void Dasher::update() const {
    flame_and_tick();
    if (warming_up()) return;
    if (frozen_by_hurt()) return;
    if (moving()) return dash_step();
    read_neighbours();
    if (pick_dash_direction()) start_move();
}

void Lurker::lurk_pose() const {
    if (has(Move::Hurt)) return;
    if (r_->wait == kLurkCrouchAt) start_pose(*this, kLurkCrouchAnim);
}

void Lurker::lurk_step() const {
    if (step_or_rest(kLurkRest) == StepResult::Stopped) start_pose(*this, kLurkRestAnim);
}

void Lurker::update() const {
    flame_and_tick();
    lurk_pose();
    if (frozen_by_hurt()) return;
    if (moving()) lurk_step();
    else wander();
}

}  // namespace enemy
