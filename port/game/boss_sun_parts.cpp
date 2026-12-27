// The sun's glow, flare, arms and hands: see boss_sun.hpp.
#include "boss_sun.hpp"
#include "palette.hpp"

#include "boss_shared.hpp"
#include "sound.hpp"
#include "data.hpp"

namespace {
using namespace boss_shared;

// The parts of the sun (animation scripts are in bank $CA, the box in $CC).
constexpr data::Ref kGlowPalette = data::Name::BossSunPartsGlowPalette;   // what the glow's end restores
constexpr int kSceneRow = 12;
constexpr data::Ref kGlowScript = data::Name::BossSunGlowScript;
constexpr uint16_t kGlowSprites = 0x14;
constexpr uint8_t kGlowLayer = 0x08;
constexpr data::Ref kFlareScripts[] = {data::Name::BossSunFlareScript1, data::Name::BossSunFlareScript2, data::Name::BossSunFlareScript3};   // appear, burst, hold
constexpr uint16_t kFlareChargeFrames = 0x40;
constexpr uint8_t kFlareLayer = 0x04, kFlareSheet = 0x10;
constexpr uint8_t kLimbLayer = 0x06, kLimbSheet = 0x12;
constexpr uint16_t kHandReach = 3, kHandDrop = 0x24, kHandSpan = 0x1C;
constexpr data::Ref kHandScript[] = {data::Name::BossSunHandScript1, data::Name::BossSunHandScript2};             // right, left
constexpr data::Ref kHandBox = data::Name::BossSunHandBox;
// How far a limb swings down while the sun strikes: by the frames of the strike left.
constexpr uint16_t kSwingSoundAt = 0x70, kSwingFallingBelow = 0x70, kSwingPlateauBelow = 0x5A;
constexpr uint16_t kSwingHoldBelow = 0x26, kSwingStartBelow = 0x10, kSwingHold = 0x16;
constexpr data::Ref kArmScripts[2][3] = {{data::Name::BossSunArmScript1, data::Name::BossSunArmScript2, data::Name::BossSunArmScript3}, {data::Name::BossSunArmScript4, data::Name::BossSunArmScript5, data::Name::BossSunArmScript6}};   // right, left
}  // namespace

// --- the glow (C:9F51)
void SunGlow::appear() const {
    set_sprites(kGlowLayer, kGlowSprites);
    start_animation(kGlowScript);
    enter(state<&SunGlow::follow>);
}

void SunGlow::follow() const {
    follow_sun();
    draw();
    if (!Boss(kBossController).does(state<&SunBoss::intro>)) enter(state<&SunGlow::fade>);
}

void SunGlow::fade() const {
    core::Palette::set_row(kSceneRow, kGlowPalette);
    remove();
}

// --- the flare (C:9FC0)
void SunFlare::appear() const {
    set_sprites(kFlareLayer, kFlareSheet);
    start_animation(kFlareScripts[0]);
    r_->charge_timer = kFlareChargeFrames;
    enter(state<&SunFlare::charge>);
}

void SunFlare::charge() const {
    draw();
    if (--r_->charge_timer != 0) return;
    start_animation(kFlareScripts[1]);
    sound::play(sound::Effect::SunFlare);
    enter(state<&SunFlare::burst>);
}

void SunFlare::burst() const {
    follow_sun();
    if (!draw()) return;
    start_animation(kFlareScripts[2]);
    enter(state<&SunFlare::hold>);
}

void SunFlare::hold() const {
    follow_sun();
    draw();
}

// --- limbs (C:A118)
// While the sun strikes, a limb on the side it saw the player on moves down: faster as the strike
// goes on, held, then released; a limb further out (a larger reach) moves more.
void SunLimb::swing() const {
    SunBoss sun(kBossController);
    if (!(sun->seen_side & r_->side & 3)) return;
    uint16_t left = sun->strike_timer;
    if (left == 0) return;
    if (left == kSwingSoundAt && r_->reach == kHandReach) sound::play(sound::Effect::SunSwing);
    uint16_t amount;
    if (left >= kSwingFallingBelow) return;
    else if (left >= kSwingPlateauBelow) amount = kSwingFallingBelow - left;
    else if (left >= kSwingHoldBelow) amount = kSwingHold;
    else if (left >= kSwingStartBelow) amount = left - kSwingStartBelow;
    else return;
    uint16_t step = uint16_t(amount << 8);
    move_vertically(uint16_t(step * ((r_->reach & 3) + 1)));
}

void SunArm::appear() const {
    r_->reach = r_->segment;
    start_animation(kArmScripts[r_->side == uint16_t(SunSide::Right) ? 0 : 1][r_->segment]);
    set_sprites(kLimbLayer, kLimbSheet);
    enter(state<&SunArm::sway>);
}

void SunArm::sway() const {
    follow_sun();
    swing();
    draw();
}

void SunHand::appear() const {
    const bool right = r_->side == uint16_t(SunSide::Right);
    r_->contact_x = right ? kHandSpan : uint16_t(-int16_t(kHandSpan));
    r_->contact_y = kHandDrop;
    start_animation(kHandScript[right ? 0 : 1]);
    r_->reach = kHandReach;
    set_sprites(kLimbLayer, kLimbSheet);
    enter(state<&SunHand::strike>);
}

// The contact box lies at the hand's offset from the sun's position.
void SunHand::strike() const {
    follow_sun();
    swing();
    draw();
    uint16_t home_x = r_->x, home_y = r_->y;
    r_->x = uint16_t(home_x + r_->contact_x);
    r_->y = uint16_t(home_y + r_->contact_y);
    touch_player(kHandBox);
    r_->x = home_x;
    r_->y = home_y;
}
