// A stunned enemy and its partner: see enemy_stun.hpp.
#include "enemy_stun.hpp"

#include "enemy_fields.hpp"
#include "objects.hpp"
#include "wram.hpp"

extern "C" {
#include "hook.h"
}

namespace enemy {
namespace {

constexpr uint32_t kCurrentObject = 0x6A;

// The fields only this file uses.
constexpr uint16_t kControl = 0x0E, kSpare = 0x56, kLinks = 0x60, kPartner = 0x62, kSecondAnimation = 0x6E;
constexpr uint16_t kHasPartner = 0x8000, kControlSet = 0x3000, kControlKept = 0x3FFF;
constexpr uint16_t kStunned = 0x20, kStunnedStatus = 1, kStunnedAnimation = 4, kAnimationSet = 0x10;
constexpr uint8_t kStunFlash = 0xC0;
constexpr uint16_t kRestartAnimation = 0x8000;   // Object::AnimFlags bit 15
constexpr uint16_t kDyingAndHurt = 0x0003, kDownedMount = mount::Turned | mount::Stunned;

Object current() { return Object(wram::u16(kCurrentObject)); }

void stun(const Object &o) {
    o.u16(Object::Flags) |= kStunned;
    o.u8(field::FlashTime) = kStunFlash;
    o.u16(Object::Status) = kStunnedStatus;
    o.u16(Object::AnimNumber) = kAnimationSet;
    o.u16(Object::Anim) = kStunnedAnimation;
    o.u16(kSpare) = 0;
    o.u16(kControl) = uint16_t((o.u16(kControl) | kControlSet) & kControlKept);
    o.u16(Object::Timer) = 0;
    o.u16(kSecondAnimation) = 0;
}

}  // namespace

void Stun::begin() { stun(current()); }

void Stun::begin_and_unlink() {
    begin();
    const Object o = current();
    o.u16(kLinks) &= uint16_t(~kHasPartner);
}

void Stun::strike_partner() {
    const Object partner(current().u16(kPartner));
    partner.u16(Object::Anim) = 0;
    partner.u16(Object::AnimNumber) = kAnimationSet;
    partner.u16(Object::Timer) = kAnimationOver;
    partner.u16(Object::AnimFlags) = uint16_t((partner.u16(Object::AnimFlags) & ~kRestartAnimation) | kDyingAndHurt);
    partner.u16(Object::XSpeed) = 0;
    partner.u16(Object::XSpeedFrac) = 0;
    partner.u16(Object::YSpeed) = 0;
    partner.u16(Object::YSpeedFrac) = 0;
    partner.u16(field::Mount) = kDownedMount;
}

}  // namespace enemy

extern "C" {
void EnemyStun_Begin(void) { enemy::Stun::begin(); Ret_RTL(); }
void EnemyStun_BeginUnlink(void) { enemy::Stun::begin_and_unlink(); Ret_RTL(); }
void EnemyStun_StrikePartner(void) { enemy::Stun::strike_partner(); Ret_RTL(); }
}
