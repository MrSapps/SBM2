// The walkers that turn into chasers: 0x85, 0x82, 0x93 and the switch chasers 0x8A / 0x97.
#include "enemy_chasers.hpp"
#include "enemy_fields.hpp"
#include "tables.hpp"

namespace enemy {
namespace {

constexpr uint16_t kHurtChaseSpeed = 1;           // 0x82 chases at 1 px a frame
// 0x93.
constexpr uint16_t kSpeedUps = 3;
constexpr uint16_t kFirstSpeedUp = 1, kNextSpeedUp = 2;   // what it notes in its action word
constexpr uint16_t kHalfPixel = 0x8000;
// 0x8A / 0x97.
constexpr uint16_t kNoSwitch = 0xFFFF;
constexpr uint16_t kChaserSpeed = 1, kChaserSpeedFrac = 0x4000;   // 1.25 px a frame
constexpr uint16_t kWalkerSpeed = 0, kWalkerSpeedFrac = 0x8000;   // 0.5
constexpr uint16_t kChaserLook = 1, kWalkerLook = 2;   // in its list of animations

bool noted_odd(uint16_t noted) { return noted != kNoSwitch && (noted & 1); }

}  // namespace

void XRayChaser::update() const {
    flame_and_tick();
    if (frozen_by_hurt()) return;
    if (chasing()) return chase_update();
    if (look_through_walls()) chase_for_good();
    walk();
}

void HurtChaser::update() const {
    flame_and_tick();
    Resume resume = hurt_check();
    if (resume == Resume::Frozen) return;
    if (resume == Resume::Resumed) {                       // got over the hit: a chaser from now on
        forget_hurt();
        chase_for_good();
        r_->speed = kHurtChaseSpeed;
        r_->speed_fraction = 0;
        start_move();
    }
    if (chasing()) {
        face_heading(kHurtChaseAnims);
        return chase_update();
    }
    walk();
}

void QuickeningChaser::speed_up_after_hit() const {
    uint16_t hits = r_->hits_taken;
    if (hits >= kSpeedUps) return;
    r_->action = hits == 0 ? kFirstSpeedUp : kNextSpeedUp;
    r_->speed = 1;
    r_->speed_fraction = hits == 0 ? 0 : kHalfPixel;
    r_->hits_taken = uint16_t(hits + 1);
    r_->animation_flags = r_->animation_flags & ~kRestartAnim;
}

void QuickeningChaser::update() const {
    flame_and_tick();
    Resume resume = hurt_check();
    if (resume == Resume::Frozen) return;
    if (resume == Resume::Resumed) {
        forget_hurt();
        speed_up_after_hit();
        start_move();
    }
    if (chasing()) {
        face_heading(kChaseAnims, Action::Keep);
        return chase_update();
    }
    if (look_through_walls()) chase_for_good();
    walk();
}

void SwitchChaser::switch_ways() const {
    stop_on_cell_centre();
    r_->chase = 0;
    r_->move = 0;
    r_->animation_flags = 0;
    r_->facing_shown = 0;
    r_->target = r_->cell;
    bool odd = noted_odd(r_->noted_switch);
    bool fast = odd == (parity_ == SwitchParity::Odd);
    r_->speed = fast ? kChaserSpeed : kWalkerSpeed;
    r_->speed_fraction = fast ? kChaserSpeedFrac : kWalkerSpeedFrac;
    r_->animations[0] = r_->animations[odd ? kChaserLook : kWalkerLook];
}

bool SwitchChaser::chases() const {
    uint16_t noted = r_->noted_switch;
    return noted != kNoSwitch && bool(noted & 1) == (parity_ == SwitchParity::Odd);
}

void SwitchChaser::update() const {
    // Not hurt and at the centre of its cell: has the panel changed since it last looked?
    if (!has(Move::Hurt) && near_cell_centre(tables::enemy_centre_tolerance(r_->speed))) {
        uint16_t state = g_state->field.light_switch[0].state;
        if (state != r_->noted_switch) {
            r_->noted_switch = state;
            switch_ways();
        }
    }
    if (!chases()) {
        update_generic();
        return;
    }
    flame_and_tick();
    if (frozen_by_hurt()) return;
    if (chasing()) {
        face_heading(kChaseAnims);
        return chase_update();
    }
    if (look_through_walls()) chase_for_good();
    walk();
}

}  // namespace enemy
