// The sun's glow, flare, arms and hands: see boss_sun.hpp.
#include "boss_sun.hpp"

#include "boss_shared.hpp"
#include "sound.hpp"

extern "C" {
#include "hook.h"
}

namespace {
using namespace boss_shared;

// The parts of the sun (animation scripts are in bank $CA, the box in $CC).
constexpr uint32_t kGlowPalette = 0xCAE474, kScenePalette = 0x7E25A0;   // what the glow's end restores
constexpr uint16_t kGlowScript = 0xC757, kGlowSprites = 0x14;
constexpr uint8_t kGlowLayer = 0x08;
constexpr uint16_t kFlareScripts[] = {0xC717, 0xC71C, 0xC749};   // appear, burst, hold
constexpr uint16_t kFlareChargeFrames = 0x40;
constexpr uint8_t kFlareLayer = 0x04, kFlareSheet = 0x10;
constexpr uint8_t kLimbLayer = 0x06, kLimbSheet = 0x12;
constexpr uint16_t kHandReach = 3, kHandDrop = 0x24, kHandSpan = 0x1C;
constexpr uint16_t kHandScript[] = {0xC635, 0xC621};             // right, left
constexpr uint16_t kHandBox = 0xA23F;
// How far a limb swings down while the sun strikes: by the frames of the strike left.
constexpr uint16_t kSwingSoundAt = 0x70, kSwingFallingBelow = 0x70, kSwingPlateauBelow = 0x5A;
constexpr uint16_t kSwingHoldBelow = 0x26, kSwingStartBelow = 0x10, kSwingHold = 0x16;
struct ArmKind { uint16_t script; SunSide side; uint16_t segment; };
constexpr ArmKind kArms[] = {
    {0xC626, SunSide::Right, 0}, {0xC62B, SunSide::Right, 1}, {0xC630, SunSide::Right, 2},
    {0xC612, SunSide::Left, 0},  {0xC617, SunSide::Left, 1},  {0xC61C, SunSide::Left, 2},
};
constexpr uint16_t kPartState[] = {
    0x9F51, 0x9F7C, 0x9F9E,                 // glow
    0x9FC0, 0x9FF2, 0xA022, 0xA04C,         // flare
    0xA10B,                                 // arm sway
    0xA1A2, 0xA1C2, 0xA203,                 // hands
};
}  // namespace

// --- the glow (C:9F51)
void SunGlow::enter(Phase p) const { set_state_address(kPartState[uint8_t(p)]); }

void SunGlow::appear() const {
    set_sprites(kGlowLayer, kGlowSprites);
    start_animation(kGlowScript);
    enter(Phase::Follow);
}

void SunGlow::follow() const {
    follow_sun();
    draw();
    if (!SunBoss(kBossController).in_phase(SunBoss::Phase::Intro)) enter(Phase::Fade);
}

void SunGlow::fade() const {
    copy_colours(kScenePalette, kGlowPalette);
    remove();
}

// --- the flare (C:9FC0)
void SunFlare::enter(Phase p) const { set_state_address(kPartState[3 + uint8_t(p)]); }

void SunFlare::appear() const {
    set_sprites(kFlareLayer, kFlareSheet);
    start_animation(kFlareScripts[0]);
    charge_timer() = kFlareChargeFrames;
    enter(Phase::Charge);
}

void SunFlare::charge() const {
    draw();
    if (--charge_timer() != 0) return;
    start_animation(kFlareScripts[1]);
    sound::play(sound::Effect::SunFlare);
    enter(Phase::Burst);
}

void SunFlare::burst() const {
    follow_sun();
    if (!draw()) return;
    start_animation(kFlareScripts[2]);
    enter(Phase::Hold);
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
    if (!(sun.seen_side() & side() & 3)) return;
    uint16_t left = sun.strike_timer();
    if (left == 0) return;
    if (left == kSwingSoundAt && reach() == kHandReach) sound::play(sound::Effect::SunSwing);
    uint16_t amount;
    if (left >= kSwingFallingBelow) return;
    else if (left >= kSwingPlateauBelow) amount = kSwingFallingBelow - left;
    else if (left >= kSwingHoldBelow) amount = kSwingHold;
    else if (left >= kSwingStartBelow) amount = left - kSwingStartBelow;
    else return;
    uint16_t step = uint16_t(amount << 8);
    move_vertically(uint16_t(step * ((reach() & 3) + 1)));
}

void SunArm::appear(uint8_t index) const {
    const ArmKind &kind = kArms[index];
    side() = uint16_t(kind.side);
    reach() = kind.segment;
    start_animation(kind.script);
    set_sprites(kLimbLayer, kLimbSheet);
    set_state_address(kPartState[7]);
}

void SunArm::sway() const {
    follow_sun();
    swing();
    draw();
}

void SunHand::appear(SunSide which) const {
    bool right = which == SunSide::Right;
    offset_x() = right ? kHandSpan : uint16_t(-int16_t(kHandSpan));
    offset_y() = kHandDrop;
    side() = uint16_t(which);
    start_animation(kHandScript[right ? 0 : 1]);
    reach() = kHandReach;
    set_sprites(kLimbLayer, kLimbSheet);
    set_state_address(kPartState[10]);
}

// The contact box lies at the hand's offset from the sun's position.
void SunHand::strike() const {
    follow_sun();
    swing();
    draw();
    uint16_t home_x = x(), home_y = y();
    x() = uint16_t(home_x + offset_x());
    y() = uint16_t(home_y + offset_y());
    touch_player(rom(kHandBox));
    x() = home_x;
    y() = home_y;
}
