// The blasters 0x88 and 0x89.
#include "enemy_blaster.hpp"
#include "bombs.hpp"
#include "enemy_fields.hpp"
#include "cells.hpp"

namespace enemy {
namespace {

constexpr uint16_t kCrouchAnim = 0x12;
constexpr uint16_t kRestAnim = 0x16;
constexpr uint16_t kNoBlastTile = 0x0040;         // standing on such a tile, a blaster does not attack
constexpr uint16_t kQuickPeriod = 0x0140;         // 0x88: 320 frames between attacks
constexpr uint16_t kPeriod = 0x01C0;              // 0x89: 448 frames
constexpr uint16_t kBlastFuse = 1;                // the blast goes off at once
constexpr uint16_t kBlastOwner = 1;
constexpr uint16_t kShortRange = 3, kFullRange = 9;   // flame reach before world 4 / from world 4 on
constexpr uint16_t kFullRangeWorld = 0x40;
constexpr uint16_t kBlastAttr = 4;                // the bomb's sprite attribute word

}  // namespace

void Blaster::update() const {
    if (!has(Move::Hurt)) {
        if (!has(Move::Attacking)) {
            uint16_t count = uint16_t(r_->attack_count + 1);
            r_->attack_count = count;
            if (count >= (kind_ == BlastKind::Piercing ? kPeriod : kQuickPeriod))
                set_move_flags(move_flags() | Move::Attacking);
        }
        if (has(Move::Attacking)) return attack();
    }
    flame_and_tick();
    if (frozen_by_hurt()) return;
    if (chasing()) {
        face_heading(kChaseAnims);
        return chase_update();
    }
    walk_then_chase();
}

void Blaster::attack() const {
    drift();
    update_tile();
    flash();
    r_->attack_count = 0;          // (0x88 clears it only when it attacks: reset_ai clears it too)
    if (cells::tile(r_->cell) & kNoBlastTile) {
        reset_ai();                 // (the original then keeps the high byte of `move`: it is clear)
        return;
    }
    start_attack();
    spawn_blast(r_->cell);
    wait_after_blast();
}

void Blaster::reset_ai() const {
    r_->clear(&ObjectRecord::move, &ObjectRecord::counted_cell);
    r_->attack_count = 0;
    r_->animation_number = kWalkingAnim;
    r_->target = r_->cell;
}

void Blaster::start_attack() const {
    if (has(Move::Crouching)) return;
    set_move_flags(move_flags() | Move::Crouching);
    r_->animation_flags = r_->animation_flags & ~kRestartAnim;
    r_->timer = 0;
    r_->action = 0;
    r_->animation_number = kCrouchAnim;
    r_->wait = kStandStill;
    stop_at_cell_centre();
}

void Blaster::spawn_blast(uint16_t cell) const {
    if (has(Move::Blasted)) return;
    if (r_->timer != kAnimationOver) return;               // the crouch animation is not over
    set_move_flags(move_flags() | Move::Blasted);
    uint16_t gfx = note_gfx_cell();
    auto bomb = bombs::Bomb::allocate();
    if (!bomb) return;                                      // every bomb slot is in use: no blast
    // A bomb that goes off at once on its cell, owned by player 1, its tile left alone.
    bool full = g_state->stage.number >= kFullRangeWorld;
    bomb->state() = uint16_t(bombs::state::Live | bombs::state::NoTile |
                             (kind_ == BlastKind::Piercing ? bombs::state::Pierce : 0));
    bomb->gfx() = gfx;
    bomb->fuse() = kBlastFuse;
    bomb->serial() = 0;
    bomb->owner() = kBlastOwner;
    bomb->range() = full ? kFullRange : kShortRange;
    bomb->cell() = cell;
    bomb->attributes() = kBlastAttr;
    // The flame sides.
    for (bombs::Side side : {bombs::Side::Up, bombs::Side::Down, bombs::Side::Left, bombs::Side::Right})
        bomb->extend(side);
}

void Blaster::wait_after_blast() const {
    if (!has(Move::Blasted)) return;
    uint16_t left = r_->blast_countdown;
    if (left && --left) {
        r_->blast_countdown = left;
        return;
    }
    if (has(Move::Resting)) {
        if (r_->timer == kAnimationOver) reset_ai();
        return;
    }
    set_move_flags(move_flags() | Move::Resting);
    r_->timer = 0;
    r_->animation_flags = r_->animation_flags & ~kRestartAnim;
    r_->action = 0;
    r_->animation_number = kRestAnim;
}

}  // namespace enemy
