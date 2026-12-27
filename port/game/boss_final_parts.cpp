// The final boss's arm, head, beam and balls: see boss_final.hpp.
#include "boss_final.hpp"
#include "data.hpp"

#include "boss_shared.hpp"
#include "scene_random.hpp"
#include "sound.hpp"
#include "stage.hpp"
#include "tiles.hpp"
#include "wram.hpp"

namespace {
using namespace boss_shared;

// The arm.
constexpr uint8_t kArmLayer = 0x04, kArmSheet = 0x10;
constexpr data::Ref kArmScripts[] = {data::Name::BossFinalArmScript1, data::Name::BossFinalArmScript2, data::Name::BossFinalArmScript3, data::Name::BossFinalArmScript4, data::Name::BossFinalArmScript5, data::Name::BossFinalArmScript6, data::Name::BossFinalArmScript7};   // hang, drop, swing, lift, sink, fall, gone
constexpr uint16_t kArmDropSteps = 0x10, kArmHoldDrop = 0x10, kArmLiftBelow = 0x11;
constexpr uint16_t kBallEvery = 0x3F, kBallAt = 0x20;   // a ball when (volley - $20) & $3F is 0
constexpr uint8_t kBallPriority = 0x60;
// The head and its beam.
constexpr uint8_t kHeadLayer = 0x06, kHeadSheet = 0x14, kFallenHeadSheet = 0x1C;
constexpr data::Ref kHeadScripts[] = {data::Name::BossFinalHeadScript1, data::Name::BossFinalHeadScript2, data::Name::BossFinalHeadScript3, data::Name::BossFinalHeadScript4, data::Name::BossFinalHeadScript5};   // on the body, fallen, rising, flash, fade
constexpr uint16_t kHeadAbove = 0x0C, kFallenHead[2] = {0x80, 0x84};
constexpr uint16_t kHeadRiseFrames = 0x40, kHeadRiseSpeed = 0x80, kHeadRestFrames = 0x60;
constexpr uint16_t kHeadFlashFrames = 0x80, kHeadBeamAt = 0x0C, kHeadFadeFrames = 0x80, kHeadBlinkBelow = 0x40;
constexpr uint8_t kBeamLayer = 0x0A, kBeamSheet = 0x1C;
constexpr data::Ref kBeamScript = data::Name::BossFinalBeamScript;
constexpr uint16_t kBeamAbove = 0x48, kBeamFrames = 0x0C, kBeamFall = 6;
// The balls.
constexpr uint8_t kBallLayer = 0x08, kBallSheet = 0x1A;
constexpr data::Ref kBallScript = data::Name::BossFinalBallScript;          // (bank $CA)
constexpr uint16_t kBallLife = 0x200, kBallFirstDirection = 2, kBallBlinkFrames = 0x10, kBallY = 0x78;
constexpr uint16_t kBallColumn = 0xFFE0;
constexpr uint8_t kBallTakeOverPriority = 0xA0;
constexpr uint8_t kBallBlinkOrigin[] = {0x10, 0x30};   // +$0E on even / odd frames of the blink
constexpr uint16_t kBallFieldsFrom = 0x20, kBallFieldWords = 0x10;
constexpr data::Ref kBallSpeeds = data::Name::BossFinalBallSpeeds;          // (x, y) by direction
constexpr data::Ref kBallAhead = data::Name::BossFinalBallAhead;           // the point looked at ahead, by direction
constexpr data::Ref kBallLanes = data::Name::BossFinalBallLanes;           // 3 boxes by direction: ahead, to its right, to its left
constexpr uint16_t kBallLaneBoxes = 24, kBallBox = 8;
constexpr data::Ref kBallScripts = data::Name::BossFinalBallScripts;         // a 24-bit animation by direction
constexpr data::Ref kBallTouchBox = data::Name::BossFinalBallTouchBox;
constexpr uint16_t kBallAimFrames = 0x20, kBallTurnAt = 0x10, kBallTurns = 4;
constexpr uint16_t kBallFlickerBelow = 0x20, kBallFlickerBit = 2, kBallHurryFrom = 0x40, kBallHurried = 0x3C;
constexpr uint16_t kBallStuck = 0xFFFF;
constexpr uint16_t kHardBlockTiles[] = {0xC6, 0xC5};
bool final_boss_does(BossRecord::State what) { return Boss(kBossController).does(what); }
uint16_t volley_left() { return Boss(kBossController)->volley_timer; }
uint32_t ball_script(uint16_t direction) { return wram::rom24(kBallScripts + uint16_t((direction & 3) * 3)); }
}  // namespace

void FinalBossArm::appear() const {
    set_sprites(kArmLayer, kArmSheet);
    start_animation(kArmScripts[0]);
    enter(state<&FinalBossArm::hang>);
}

void FinalBossArm::start_sinking() const {
    start_animation(kArmScripts[4]);
    enter(state<&FinalBossArm::sink>);
}

void FinalBossArm::hang() const {
    follow_controller();
    draw();
    if (final_boss_does(state<&FinalBoss::brighten>)) {
        start_sinking();
        return;
    }
    if (!volley_left()) return;
    r_->drop_step = 0;
    enter(state<&FinalBossArm::drop>);
}

void FinalBossArm::drop() const {
    follow_controller();
    r_->y += r_->drop_step;
    draw();
    if (final_boss_does(state<&FinalBoss::brighten>)) {
        start_sinking();
        return;
    }
    if (++r_->drop_step < kArmDropSteps) return;
    start_animation(kArmScripts[1]);
    enter(state<&FinalBossArm::hold>);
}

// Down: it swings and lets a ball go every 64 frames of the volley.
void FinalBossArm::hold() const {
    follow_controller();
    r_->y += kArmHoldDrop;
    if (draw()) start_animation(kArmScripts[2]);
    if (final_boss_does(state<&FinalBoss::brighten>)) {
        start_sinking();
        return;
    }
    if (!(uint16_t(volley_left() - kBallAt) & kBallEvery)) insert_child(state<&FinalBall::drop>, kBallPriority);
    if (volley_left() >= kArmLiftBelow) return;
    start_animation(kArmScripts[3]);
    enter(state<&FinalBossArm::lift>);
}

void FinalBossArm::lift() const {
    follow_controller();
    r_->y += volley_left();
    draw();
    if (final_boss_does(state<&FinalBoss::brighten>)) {
        start_sinking();
        return;
    }
    if (volley_left()) return;
    start_animation(kArmScripts[0]);
    enter(state<&FinalBossArm::hang>);
}

void FinalBossArm::sink() const {
    follow_controller();
    r_->y += kArmHoldDrop;
    draw();
    if (!final_boss_does(state<&FinalBoss::descend>)) return;
    start_animation(kArmScripts[5]);
    enter(state<&FinalBossArm::fall>);
}

void FinalBossArm::fall() const {
    follow_controller();
    r_->y += kArmHoldDrop;
    if (!draw()) return;
    start_animation(kArmScripts[6]);
    enter(state<&FinalBossArm::gone>);
}

void FinalBossArm::gone() const {
    follow_controller();
    r_->y += kArmHoldDrop;
    draw();
    if (final_boss_does(state<&FinalBoss::reform>)) remove();
}

void FinalBossHead::appear() const {
    set_sprites(kHeadLayer, kHeadSheet);
    start_animation(kHeadScripts[0]);
    enter(state<&FinalBossHead::watch>);
}

void FinalBossHead::watch() const {
    follow_controller();
    r_->y -= kHeadAbove;
    draw();
    if (!final_boss_does(state<&FinalBoss::brighten>)) return;
    r_->sheet = kFallenHeadSheet;
    start_animation(kHeadScripts[1]);
    r_->x = kFallenHead[0];
    r_->y = kFallenHead[1];
    enter(state<&FinalBossHead::fallen>);
}

void FinalBossHead::fallen() const {
    draw();
    if (!final_boss_does(state<&FinalBoss::hold>)) return;
    start_animation(kHeadScripts[2]);
    r_->timer = kHeadRiseFrames;
    enter(state<&FinalBossHead::rise>);
}

void FinalBossHead::rise() const {
    move_vertically(kHeadRiseSpeed);
    draw();
    if (--r_->timer != 0) return;
    start_animation(kHeadScripts[1]);
    r_->timer = kHeadRestFrames;
    enter(state<&FinalBossHead::rest>);
}

void FinalBossHead::rest() const {
    draw();
    if (--r_->timer != 0) return;
    start_animation(kHeadScripts[3]);
    r_->timer = kHeadFlashFrames;
    enter(state<&FinalBossHead::flash>);
}

void FinalBossHead::flash() const {
    draw();
    if (r_->timer == kHeadBeamAt) {
        spawn_child(state<&FinalBossBeam::appear>);
        sound::play(sound::Effect::HeadBeam);
    }
    if (--r_->timer != 0) return;
    start_animation(kHeadScripts[4]);
    r_->timer = kHeadFadeFrames;
    enter(state<&FinalBossHead::fade>);
}

// Blinks out (drawn on odd frames only, at the end), then is gone.
void FinalBossHead::fade() const {
    if (--r_->timer == 0) {
        remove();
        return;
    }
    if (r_->timer < kHeadBlinkBelow && !(r_->timer & 1)) return;
    draw();
}

void FinalBossBeam::appear() const {
    set_sprites(kBeamLayer, kBeamSheet);
    start_animation(kBeamScript);
    r_->y -= kBeamAbove;
    r_->timer = kBeamFrames;
    enter(state<&FinalBossBeam::fall>);
}

void FinalBossBeam::fall() const {
    r_->y += kBeamFall;
    draw();
    if (--r_->timer == 0) remove();
}

void FinalBall::drop() const {
    set_sprites(kBallLayer, kBallSheet);
    r_->life = kBallLife;
    r_->direction = kBallFirstDirection;
    r_->aim_timer = kBallTurnAt;
    r_->x &= kBallColumn;
    r_->y = kBallY;
    start_animation(kBallScript);
    r_->blink_timer = kBallBlinkFrames;
    enter(state<&FinalBall::blink>);
}

// It blinks (and rolls); at the end a record of a later priority takes over and this one is gone.
void FinalBall::blink() const {
    if (r_->blink_timer) {
        if (--r_->blink_timer == 0) {
            BossRecord &next = insert_child(state<&FinalBall::take_over>, kBallTakeOverPriority);
            next.taken_over = place();
            enter(state<&FinalBall::hand_over>);
            return;
        }
        r_->depth = kBallBlinkOrigin[r_->blink_timer & 1];
    }
    roll(true);
}

void FinalBall::take_over() const {
    set_sprites(kBallLayer, kBallSheet);
    const Boss before(r_->taken_over);
    r_->life = before->life;
    r_->direction = before->direction;
    r_->aim_timer = before->aim_timer;
    r_->stuck = before->stuck;
    start_animation(kBallScript);
    enter(state<&FinalBall::roll_on>);
}

void FinalBall::move() const {
    uint32_t speed = kBallSpeeds + uint16_t((r_->direction & 3) * 4);
    move_horizontally(wram::rom16(speed));
    move_vertically(wram::rom16(speed + 2));
}

// C:D9C7  The tile under the point is a lit bomb or a hard block.
bool FinalBall::blocked_ahead() const {
    uint16_t tile = stage::Map::tile_under(r_->x, r_->y).tile;
    return tile == tile::BombTicking || tile == kHardBlockTiles[0] || tile == kHardBlockTiles[1];
}

// C:D9F0  The point 16 px ahead is blocked: it turns clockwise, up to four times; blocked all
// round, it stops and hurries its end.
void FinalBall::avoid_obstacles() const {
    r_->turns_left = kBallTurns;
    for (;;) {
        uint16_t keep_x = r_->x, keep_y = r_->y;
        uint32_t ahead = kBallAhead + uint16_t((r_->direction & 3) * 4);
        r_->x += wram::rom16(ahead);
        r_->y += wram::rom16(ahead + 2);
        bool blocked = blocked_ahead();
        r_->y = keep_y;
        r_->x = keep_x;
        if (!blocked) return;
        r_->direction = (r_->direction + 1) & 3;
        if (--r_->turns_left) continue;
        r_->stuck = kBallStuck;
        if (r_->life >= kBallHurryFrom) r_->life = kBallHurried;
        return;
    }
}

// Every 32 frames: keep going while the player is in the lane ahead, turn towards a side lane the
// player is in, else go any way.
void FinalBall::aim() const {
    r_->aim_timer = kBallAimFrames;
    uint32_t lanes = kBallLanes + (r_->direction & 3) * kBallLaneBoxes;
    if (!box_has_player(lanes)) {
        if (box_has_player(lanes + kBallBox)) r_->direction = (r_->direction + 1) & 3;
        else if (box_has_player(lanes + 2 * kBallBox)) r_->direction = (r_->direction - 1) & 3;
        else r_->direction = scene_random::next() & 3;
    }
    avoid_obstacles();
    uint32_t script = ball_script(r_->direction);
    start_animation(script);
}

// Half way to the next aim it looks ahead again (a new animation only for a new direction).
void FinalBall::steer() const {
    avoid_obstacles();
    uint32_t script = ball_script(r_->direction);
    if (!plays(script)) start_animation(script);
}

// Drawn (blinking at the end of its life), deadly to touch; once form 1 is beaten it hurries.
void FinalBall::draw_and_age(bool in_front) const {
    if (r_->life >= kBallFlickerBelow || (r_->life & kBallFlickerBit)) in_front ? draw() : draw_around_player();
    touch_player(kBallTouchBox);
    if (final_boss_does(state<&FinalBoss::collapse_scene>) && r_->life >= kBallHurryFrom) r_->life = kBallHurried;
    if (--r_->life == 0) remove();
}

// Blocked all round it waits; else it moves, aims every 32 frames and looks ahead half way.
void FinalBall::roll(bool in_front) const {
    if (r_->stuck) {
        --r_->stuck;
    } else {
        move();
        if (--r_->aim_timer == 0) aim();
        if (r_->aim_timer == kBallTurnAt) steer();
    }
    draw_and_age(in_front);
}

void FinalBall::roll_on() const {
    r_->depth = kBallBlinkOrigin[0];
    roll(false);
}
