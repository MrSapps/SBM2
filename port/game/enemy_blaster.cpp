// The blasters $88 and $89.
#include "enemy_blaster.hpp"
#include "bombs.hpp"
#include "enemy_fields.hpp"

namespace enemy {
namespace {

constexpr uint16_t kAttackCount = 0xBE;           // frames counted towards the next attack
constexpr uint16_t kBlastCountdown = 0xBC;        // frames the blast still holds it (nothing sets it)
constexpr uint16_t kTypeStateFirst = 0xC0;        // +$C0-$DF: the type's state, cleared by reset_ai
constexpr uint16_t kTypeStateEnd = 0xE0;
constexpr uint16_t kCrouchAnim = 0x12;
constexpr uint16_t kRestAnim = 0x16;
constexpr uint16_t kNoBlastTile = 0x0040;         // standing on such a tile, a blaster does not attack
constexpr uint16_t kQuickPeriod = 0x0140;         // $88: 320 frames between attacks
constexpr uint16_t kPeriod = 0x01C0;              // $89: 448 frames
constexpr uint16_t kBlastFuse = 1;                // the blast goes off at once
constexpr uint16_t kBlastOwner = 1;
constexpr uint16_t kShortRange = 3, kFullRange = 9;   // flame reach before world 4 / from world 4 on
constexpr uint16_t kFullRangeWorld = 0x40;
constexpr uint16_t kBlastAttr = 4;                // the bomb's sprite attribute word

}  // namespace

void Blaster::update() const {
    if (!has(Move::Hurt)) {
        if (!has(Move::Attacking)) {
            uint16_t count = uint16_t(u16(kAttackCount) + 1);
            u16(kAttackCount) = count;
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
    u16(kAttackCount) = 0;          // ($88 clears it only when it attacks: reset_ai clears it too)
    if (wram::tile(u16(Cell)) & kNoBlastTile) {
        reset_ai();                 // (the original then keeps the high byte of +$C0: it is clear)
        return;
    }
    start_attack();
    spawn_blast(u16(Cell));
    wait_after_blast();
}

void Blaster::reset_ai() const {
    for (uint16_t f = kTypeStateFirst; f < kTypeStateEnd; f += 2) u16(f) = 0;
    u16(kAttackCount) = 0;
    u16(AnimNumber) = kWalkingAnim;
    u16(off_target) = u16(Cell);
}

void Blaster::start_attack() const {
    if (has(Move::Crouching)) return;
    set_move_flags(move_flags() | Move::Crouching);
    u16(AnimFlags) = u16(AnimFlags) & ~kRestartAnim;
    u16(Timer) = 0;
    u16(off_action) = 0;
    u16(AnimNumber) = kCrouchAnim;
    u16(off_wait) = kStandStill;
    stop_at_cell_centre();
}

void Blaster::spawn_blast(uint16_t cell) const {
    if (has(Move::Blasted)) return;
    if (u16(Timer) != kAnimationOver) return;               // the crouch animation is not over
    set_move_flags(move_flags() | Move::Blasted);
    uint16_t gfx = note_gfx_cell();
    auto bomb = bombs::Bomb::allocate();
    if (!bomb) return;                                      // every bomb slot is in use: no blast
    // A bomb that goes off at once on its cell, owned by player 1, its tile left alone.
    bool full = wram::u16(wram::addr::CurrentStage) >= kFullRangeWorld;
    uint32_t base = bomb->base();
    bomb->state() = uint16_t(bombs::state::Live | bombs::state::NoTile |
                             (kind_ == BlastKind::Piercing ? bombs::state::Pierce : 0));
    bomb->gfx() = gfx;
    wram::u16(base + bombs::off::Fuse) = kBlastFuse;            // (the byte after it cleared too)
    wram::u16(base + bombs::off::Owner) = uint16_t(kBlastOwner | (full ? kFullRange : kShortRange) << 8);
    bomb->cell() = cell;
    wram::u16(base + bombs::off::Attr) = kBlastAttr;
    // The flame sides.
    for (bombs::Side side : {bombs::Side::Up, bombs::Side::Down, bombs::Side::Left, bombs::Side::Right})
        bomb->extend(side);
}

void Blaster::wait_after_blast() const {
    if (!has(Move::Blasted)) return;
    uint16_t left = u16(kBlastCountdown);
    if (left && --left) {
        u16(kBlastCountdown) = left;
        return;
    }
    if (has(Move::Resting)) {
        if (u16(Timer) == kAnimationOver) reset_ai();
        return;
    }
    set_move_flags(move_flags() | Move::Resting);
    u16(Timer) = 0;
    u16(AnimFlags) = u16(AnimFlags) & ~kRestartAnim;
    u16(off_action) = 0;
    u16(AnimNumber) = kRestAnim;
}

}  // namespace enemy
