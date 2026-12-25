// The final boss's arm, head, beam and balls: see boss_final.hpp.
#include "boss_final.hpp"

#include "boss_shared.hpp"
#include "scene_random.hpp"
#include "sound.hpp"
#include "stage.hpp"
#include "tiles.hpp"
#include "wram.hpp"

extern "C" {
#include "hook.h"
}

namespace {
using namespace boss_shared;

// The arm.
constexpr uint16_t kArmState[] = {0xD5A3, 0xD5CE, 0xD5FC, 0xD647, 0xD6CA, 0xD733, 0xD770, 0xD7A4};
constexpr uint8_t kArmLayer = 0x04, kArmSheet = 0x10;
constexpr uint16_t kArmScripts[] = {0xD08C, 0xD091, 0xD0CB, 0xD0AE, 0xD0D0, 0xD0D5, 0xD0E2};   // hang, drop, swing, lift, sink, fall, gone
constexpr uint16_t kArmDropSteps = 0x10, kArmHoldDrop = 0x10, kArmLiftBelow = 0x11;
constexpr uint16_t kBallEvery = 0x3F, kBallAt = 0x20;   // a ball when (volley - $20) & $3F is 0
constexpr uint16_t kBallFirst = 0xD7C6;
constexpr uint8_t kBallPriority = 0x60;
// The head and its beam.
constexpr uint16_t kHeadState[] = {0xDCF6, 0xDD21, 0xDD70, 0xDDA6, 0xDDE2, 0xDE13, 0xDE67};
constexpr uint16_t kBeamState[] = {0xDE83, 0xDEBD};
constexpr uint8_t kHeadLayer = 0x06, kHeadSheet = 0x14, kFallenHeadSheet = 0x1C;
constexpr uint16_t kHeadScripts[] = {0xD124, 0xE2B2, 0xE2B7, 0xE2C8, 0xE2D9};   // on the body, fallen, rising, flash, fade
constexpr uint16_t kHeadAbove = 0x0C, kFallenHead[2] = {0x80, 0x84};
constexpr uint16_t kHeadRiseFrames = 0x40, kHeadRiseSpeed = 0x80, kHeadRestFrames = 0x60;
constexpr uint16_t kHeadFlashFrames = 0x80, kHeadBeamAt = 0x0C, kHeadFadeFrames = 0x80, kHeadBlinkBelow = 0x40;
constexpr uint8_t kBeamLayer = 0x0A, kBeamSheet = 0x1C;
constexpr uint16_t kBeamScript = 0xE2EA, kBeamAbove = 0x48, kBeamFrames = 0x0C, kBeamFall = 6;
// The balls.
constexpr uint16_t kBallState[] = {0xD7C6, 0xD813, 0xD849, 0xDA58, 0xDAA8};
constexpr uint8_t kBallLayer = 0x08, kBallSheet = 0x1A;
constexpr uint16_t kBallScript = 0xD28C;          // (bank $CA)
constexpr uint16_t kBallLife = 0x200, kBallFirstDirection = 2, kBallBlinkFrames = 0x10, kBallY = 0x78;
constexpr uint16_t kBallColumn = 0xFFE0;
constexpr uint8_t kBallTakeOverPriority = 0xA0;
constexpr uint8_t kBallBlinkOrigin[] = {0x10, 0x30};   // +$0E on even / odd frames of the blink
constexpr uint16_t kBallFieldsFrom = 0x20, kBallFieldWords = 0x10;
constexpr uint16_t kBallSpeeds = 0xDC19;          // (x, y) by direction
constexpr uint16_t kBallAhead = 0xDC29;           // the point looked at ahead, by direction
constexpr uint16_t kBallLanes = 0xDC39;           // 3 boxes by direction: ahead, to its right, to its left
constexpr uint16_t kBallLaneBoxes = 24, kBallBox = 8;
constexpr uint16_t kBallScripts = 0xDC99;         // a 24-bit animation by direction
constexpr uint16_t kBallTouchBox = 0xDC11;
constexpr uint16_t kBallAimFrames = 0x20, kBallTurnAt = 0x10, kBallTurns = 4;
constexpr uint16_t kBallFlickerBelow = 0x20, kBallFlickerBit = 2, kBallHurryFrom = 0x40, kBallHurried = 0x3C;
constexpr uint16_t kBallStuck = 0xFFFF;
constexpr uint16_t kHardBlockTiles[] = {0xC6, 0xC5};
bool final_boss_in(FinalBoss::Phase p) { return FinalBoss(kBossController).in_phase(p); }
uint16_t volley_left() { return wram::u16(kBossController + 0x3C); }
uint32_t ball_script(uint16_t direction) { return wram::rom24(rom(kBallScripts) + uint16_t((direction & 3) * 3)); }
}  // namespace

void FinalBossArm::enter(Phase p) const { set_state_address(kArmState[uint8_t(p)]); }

void FinalBossArm::appear() const {
    set_sprites(kArmLayer, kArmSheet);
    start_animation(kArmScripts[0]);
    enter(Phase::Hang);
}

void FinalBossArm::start_sinking() const {
    start_animation(kArmScripts[4]);
    enter(Phase::Sink);
}

void FinalBossArm::hang() const {
    follow_controller();
    draw();
    if (final_boss_in(FinalBoss::Phase::Brighten)) {
        start_sinking();
        return;
    }
    if (!volley_left()) return;
    drop_step() = 0;
    enter(Phase::Drop);
}

void FinalBossArm::drop() const {
    follow_controller();
    y() += drop_step();
    draw();
    if (final_boss_in(FinalBoss::Phase::Brighten)) {
        start_sinking();
        return;
    }
    if (++drop_step() < kArmDropSteps) return;
    start_animation(kArmScripts[1]);
    enter(Phase::Hold);
}

// Down: it swings and lets a ball go every 64 frames of the volley.
void FinalBossArm::hold() const {
    follow_controller();
    y() += kArmHoldDrop;
    if (draw()) start_animation(kArmScripts[2]);
    if (final_boss_in(FinalBoss::Phase::Brighten)) {
        start_sinking();
        return;
    }
    if (!(uint16_t(volley_left() - kBallAt) & kBallEvery)) insert_child(rom(kBallFirst), kBallPriority);
    if (volley_left() >= kArmLiftBelow) return;
    start_animation(kArmScripts[3]);
    enter(Phase::Lift);
}

void FinalBossArm::lift() const {
    follow_controller();
    y() += volley_left();
    draw();
    if (final_boss_in(FinalBoss::Phase::Brighten)) {
        start_sinking();
        return;
    }
    if (volley_left()) return;
    start_animation(kArmScripts[0]);
    enter(Phase::Hang);
}

void FinalBossArm::sink() const {
    follow_controller();
    y() += kArmHoldDrop;
    draw();
    if (!final_boss_in(FinalBoss::Phase::Descend)) return;
    start_animation(kArmScripts[5]);
    enter(Phase::Fall);
}

void FinalBossArm::fall() const {
    follow_controller();
    y() += kArmHoldDrop;
    if (!draw()) return;
    start_animation(kArmScripts[6]);
    enter(Phase::Gone);
}

void FinalBossArm::gone() const {
    follow_controller();
    y() += kArmHoldDrop;
    draw();
    if (final_boss_in(FinalBoss::Phase::Reform)) remove();
}

void FinalBossHead::enter(Phase p) const { set_state_address(kHeadState[uint8_t(p)]); }

void FinalBossHead::appear() const {
    set_sprites(kHeadLayer, kHeadSheet);
    start_animation(kHeadScripts[0]);
    enter(Phase::Watch);
}

void FinalBossHead::watch() const {
    follow_controller();
    y() -= kHeadAbove;
    draw();
    if (!final_boss_in(FinalBoss::Phase::Brighten)) return;
    u8(0x1D) = kFallenHeadSheet;
    start_animation(kHeadScripts[1]);
    x() = kFallenHead[0];
    y() = kFallenHead[1];
    enter(Phase::Fallen);
}

void FinalBossHead::fallen() const {
    draw();
    if (!final_boss_in(FinalBoss::Phase::Hold)) return;
    start_animation(kHeadScripts[2]);
    timer() = kHeadRiseFrames;
    enter(Phase::Rise);
}

void FinalBossHead::rise() const {
    move_vertically(kHeadRiseSpeed);
    draw();
    if (--timer() != 0) return;
    start_animation(kHeadScripts[1]);
    timer() = kHeadRestFrames;
    enter(Phase::Rest);
}

void FinalBossHead::rest() const {
    draw();
    if (--timer() != 0) return;
    start_animation(kHeadScripts[3]);
    timer() = kHeadFlashFrames;
    enter(Phase::Flash);
}

void FinalBossHead::flash() const {
    draw();
    if (timer() == kHeadBeamAt) {
        spawn_child(rom(kBeamState[uint8_t(FinalBossBeam::Phase::Appear)]));
        sound::play(sound::Effect::HeadBeam);
    }
    if (--timer() != 0) return;
    start_animation(kHeadScripts[4]);
    timer() = kHeadFadeFrames;
    enter(Phase::Fade);
}

// Blinks out (drawn on odd frames only, at the end), then is gone.
void FinalBossHead::fade() const {
    if (--timer() == 0) {
        remove();
        return;
    }
    if (timer() < kHeadBlinkBelow && !(timer() & 1)) return;
    draw();
}

void FinalBossBeam::enter(Phase p) const { set_state_address(kBeamState[uint8_t(p)]); }

void FinalBossBeam::appear() const {
    set_sprites(kBeamLayer, kBeamSheet);
    start_animation(kBeamScript);
    y() -= kBeamAbove;
    timer() = kBeamFrames;
    enter(Phase::Fall);
}

void FinalBossBeam::fall() const {
    y() += kBeamFall;
    draw();
    if (--timer() == 0) remove();
}

void FinalBall::enter(Phase p) const { set_state_address(kBallState[uint8_t(p)]); }

void FinalBall::drop() const {
    set_sprites(kBallLayer, kBallSheet);
    life() = kBallLife;
    direction() = kBallFirstDirection;
    aim_timer() = kBallTurnAt;
    x() &= kBallColumn;
    y() = kBallY;
    start_animation(kBallScript);
    blink_timer() = kBallBlinkFrames;
    enter(Phase::Blink);
}

// It blinks (and rolls); at the end a record of a later priority takes over and this one is gone.
void FinalBall::blink() const {
    if (blink_timer()) {
        if (--blink_timer() == 0) {
            Child next = insert_child(rom(kBallState[uint8_t(Phase::TakeOver)]), kBallTakeOverPriority);
            wram::u16(next.record + 0x30) = record();
            enter(Phase::HandOver);
            return;
        }
        u8(0x0E) = kBallBlinkOrigin[blink_timer() & 1];
    }
    roll();
}

void FinalBall::take_over() const {
    set_sprites(kBallLayer, kBallSheet);
    uint16_t from = uint16_t(blink_timer() + kBallFieldsFrom), to = uint16_t(record() + kBallFieldsFrom);
    for (uint16_t i = 0; i < kBallFieldWords; ++i) wram::u16(uint16_t(to + 2 * i)) = wram::u16(uint16_t(from + 2 * i));
    start_animation(kBallScript);
    enter(Phase::Roll);
}

void FinalBall::move() const {
    uint32_t speed = rom(kBallSpeeds) + uint16_t((direction() & 3) * 4);
    move_horizontally(wram::rom16(speed));
    move_vertically(wram::rom16(speed + 2));
}

// C:D9C7  The tile under the point is a lit bomb or a hard block.
bool FinalBall::blocked_ahead() const {
    uint16_t tile = stage::Map::tile_under(x(), y()).tile;
    return tile == tile::BombTicking || tile == kHardBlockTiles[0] || tile == kHardBlockTiles[1];
}

// C:D9F0  The point 16 px ahead is blocked: it turns clockwise, up to four times; blocked all
// round, it stops and hurries its end.
void FinalBall::avoid_obstacles() const {
    turns_left() = kBallTurns;
    for (;;) {
        uint16_t keep_x = x(), keep_y = y();
        uint32_t ahead = rom(kBallAhead) + uint16_t((direction() & 3) * 4);
        x() += wram::rom16(ahead);
        y() += wram::rom16(ahead + 2);
        bool blocked = blocked_ahead();
        y() = keep_y;
        x() = keep_x;
        if (!blocked) return;
        direction() = (direction() + 1) & 3;
        if (--turns_left()) continue;
        stuck() = kBallStuck;
        if (life() >= kBallHurryFrom) life() = kBallHurried;
        return;
    }
}

// Every 32 frames: keep going while the player is in the lane ahead, turn towards a side lane the
// player is in, else go any way.
void FinalBall::aim() const {
    aim_timer() = kBallAimFrames;
    uint16_t lanes = uint16_t(kBallLanes + (direction() & 3) * kBallLaneBoxes);
    if (!box_has_player(lanes)) {
        if (box_has_player(uint16_t(lanes + kBallBox))) direction() = (direction() + 1) & 3;
        else if (box_has_player(uint16_t(lanes + 2 * kBallBox))) direction() = (direction() - 1) & 3;
        else direction() = scene_random::next() & 3;
    }
    avoid_obstacles();
    uint32_t script = ball_script(direction());
    start_animation(uint16_t(script), uint8_t(script >> 16));
}

// Half way to the next aim it looks ahead again (a new animation only for a new direction).
void FinalBall::steer() const {
    avoid_obstacles();
    uint32_t script = ball_script(direction());
    if (uint16_t(u16(0x08) - 1) != uint16_t(script)) start_animation(uint16_t(script), uint8_t(script >> 16));
}

// Drawn (blinking at the end of its life), deadly to touch; once form 1 is beaten it hurries.
void FinalBall::draw_and_age() const {
    if (life() >= kBallFlickerBelow || (life() & kBallFlickerBit)) draw_around_player();
    touch_player(rom(kBallTouchBox));
    if (final_boss_in(FinalBoss::Phase::Collapse) && life() >= kBallHurryFrom) life() = kBallHurried;
    if (--life() == 0) remove();
}

// Blocked all round it waits; else it moves, aims every 32 frames and looks ahead half way.
void FinalBall::roll() const {
    if (stuck()) {
        --stuck();
    } else {
        move();
        if (--aim_timer() == 0) aim();
        if (aim_timer() == kBallTurnAt) steer();
    }
    draw_and_age();
}

void FinalBall::roll_on() const {
    u8(0x0E) = kBallBlinkOrigin[0];
    roll();
}
