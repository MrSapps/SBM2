// The lunger 0x92.
#include "enemy_lunger.hpp"
#include "enemy_fields.hpp"
#include "tables.hpp"
#include "tiles.hpp"
#include "cells.hpp"

namespace enemy {
namespace {

constexpr uint16_t kLungePeriod = 0xC0;           // ... 192
constexpr uint16_t kLunging = 0x0001;             // it lunges
constexpr uint16_t kStruck = 0x0002;              // ... and struck the player
constexpr uint16_t kStrikeFirst = 0x3E, kStrikeEnd = 0x55;   // the frames it strikes in
constexpr uint16_t kStrikeReach = 3;              // cells ahead
constexpr uint8_t kLungeImmune = 0xFF;
constexpr uint16_t kLungeWalkAnim = 0x08;

// The lunge animation and the cell step of each heading.
struct LungeHeading { uint16_t anim, step; };
LungeHeading lunge_heading(uint16_t heading) {
    if (heading & uint16_t(Heading::Right)) return {0x14, 0x0002};
    if (heading & uint16_t(Heading::Left)) return {0x18, 0xFFFE};
    if (heading & uint16_t(Heading::Down)) return {0x16, 0x0080};
    return {0x12, 0xFF80};
}

}  // namespace

void Lunger::start_lunge() const {
    LungeHeading h = lunge_heading(r_->heading);
    r_->animation_number = h.anim;
    r_->lunge_step = h.step;
    stop_on_cell_centre();
    r_->action = 0;
    r_->timer = 0;
    r_->animation_flags = 0;
    r_->kept_hit_points = r_->hit_points;
    r_->hit_points = kLungeImmune;
    r_->lunge_count = 0;
    r_->lunge_frames = 0;
}

void Lunger::strike() const {
    if (r_->lunge_state & kStruck) return;
    uint16_t frames = r_->lunge_frames;
    if (frames < kStrikeFirst || frames >= kStrikeEnd) return;
    uint16_t step = r_->lunge_step;
    const uint16_t player_cell = first_player()->cell;
    uint16_t cell = r_->cell;
    for (uint16_t n = kStrikeReach; n; --n) {
        cell = uint16_t(cell + step);
        if (cell == player_cell) {
            r_->struck_cell = cell;
            r_->struck_tile = cells::tile(cell);
            cells::tile(cell) = tile::Flame;
            r_->lunge_state = uint16_t(r_->lunge_state | kStruck);
            return;
        }
    }
    r_->struck_cell = 0;
}

bool Lunger::lunge_frame() const {
    if (r_->timer != kAnimationOver) {
        strike();
        return false;
    }
    r_->move = 0;
    r_->lunge_state = 0;
    r_->lunge_count = 0;
    r_->target = r_->cell;
    r_->hit_points = r_->kept_hit_points;
    r_->action = 0;
    r_->timer = 0;
    r_->animation_flags = 0;
    r_->animation_number = kLungeWalkAnim;
    uint16_t struck = r_->struck_cell;
    if (!struck) return true;
    // The cell gets back the tile it had, or (when that changed meanwhile) its floor.
    uint16_t saved = r_->struck_tile, floor = cells::under(struck);
    cells::tile(struck) = saved == floor ? saved : floor;
    return true;
}

bool Lunger::lunge_tick() const {
    if (has(Move::Hurt)) return false;
    if (r_->lunge_state & kLunging) {
        r_->lunge_frames = uint16_t(r_->lunge_frames + 1);
        return !lunge_frame();
    }
    uint16_t count = r_->lunge_count;
    if (count < kLungePeriod) {
        r_->lunge_count = uint16_t(count + 1);
        return false;
    }
    if (!near_cell_centre(tables::enemy_centre_tolerance(r_->speed))) return false;
    start_lunge();
    r_->lunge_state = uint16_t(r_->lunge_state | kLunging);
    return true;
}

void Lunger::update() const {
    flame_and_tick();
    if (lunge_tick()) return;
    if (frozen_by_hurt()) return;
    walk();
}

}  // namespace enemy
