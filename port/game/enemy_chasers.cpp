// The walkers that turn into chasers: $85, $82, $93 and the switch chasers $8A / $97.
#include "enemy_chasers.hpp"
#include "enemy_fields.hpp"
#include "rom.hpp"

namespace enemy {
namespace {

constexpr uint16_t kHurtChaseSpeed = 1;           // $82 chases at 1 px a frame
// $93.
constexpr uint16_t kHitsTaken = 0xBE;             // the hits it got over (it speeds up after three)
constexpr uint16_t kSpeedUps = 3;
constexpr uint16_t kFirstSpeedUp = 1, kNextSpeedUp = 2;   // what it notes in its action word
constexpr uint16_t kHalfPixel = 0x8000;
// $8A / $97.
constexpr uint32_t kSwitchState = 0x7E5AAC;       // the switch panel: bit 0 which way, $FFFF none
constexpr uint16_t kNotedSwitch = 0xBE;           // the state it last noted
constexpr uint16_t kNoSwitch = 0xFFFF;
constexpr uint16_t kChaserSpeed = 1, kChaserSpeedFrac = 0x4000;   // 1.25 px a frame
constexpr uint16_t kWalkerSpeed = 0, kWalkerSpeedFrac = 0x8000;   // 0.5
constexpr uint16_t kSwitchPalette = 0x90, kChaserPalette = 0x93, kWalkerPalette = 0x96;   // 3 bytes each
constexpr uint16_t kAimTarget = 0x4C;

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
        u16(off_speed) = kHurtChaseSpeed;
        u16(off_speed_frac) = 0;
        start_move();
    }
    if (chasing()) {
        face_heading(kHurtChaseAnims);
        return chase_update();
    }
    walk();
}

void QuickeningChaser::speed_up_after_hit() const {
    uint16_t hits = u16(kHitsTaken);
    if (hits >= kSpeedUps) return;
    u16(off_action) = hits == 0 ? kFirstSpeedUp : kNextSpeedUp;
    u16(off_speed) = 1;
    u16(off_speed_frac) = hits == 0 ? 0 : kHalfPixel;
    u16(kHitsTaken) = uint16_t(hits + 1);
    u16(AnimFlags) = u16(AnimFlags) & ~kRestartAnim;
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
    u16(field::Chase) = 0;
    u16(off_move) = 0;
    u16(AnimFlags) = 0;
    u16(field::FacingShown) = 0;
    u16(kAimTarget) = u16(Cell);
    bool odd = noted_odd(u16(kNotedSwitch));
    bool fast = odd == (parity_ == SwitchParity::Odd);
    u16(off_speed) = fast ? kChaserSpeed : kWalkerSpeed;
    u16(off_speed_frac) = fast ? kChaserSpeedFrac : kWalkerSpeedFrac;
    uint16_t from = odd ? kChaserPalette : kWalkerPalette;
    for (uint16_t i = 0; i < 3; i++) u8(uint16_t(kSwitchPalette + i)) = u8(uint16_t(from + i));
}

bool SwitchChaser::chases() const {
    uint16_t noted = u16(kNotedSwitch);
    return noted != kNoSwitch && bool(noted & 1) == (parity_ == SwitchParity::Odd);
}

void SwitchChaser::update() const {
    // Not hurt and at the centre of its cell: has the panel changed since it last looked?
    if (!has(Move::Hurt) && near_cell_centre(rom::enemy_centre_tolerance(u16(off_speed)))) {
        uint16_t state = wram::u16(kSwitchState);
        if (state != u16(kNotedSwitch)) {
            u16(kNotedSwitch) = state;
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
