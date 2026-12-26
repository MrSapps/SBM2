// The bosses' hook adapters. The boss loop (boss_engine.cpp) runs a record's state through the hook table: it resets the
// register widths and reads nothing but X, the record.
#include "boss.hpp"
#include "boss_blast.hpp"
#include "boss_bouncer.hpp"
#include "boss_dropper.hpp"
#include "boss_engine.hpp"
#include "boss_final.hpp"
#include "boss_robot.hpp"
#include "boss_shared.hpp"
#include "boss_sun.hpp"
#include "wram.hpp"

extern "C" {
#include "hook.h"
}

namespace {
using namespace boss_shared;

constexpr uint32_t kTileUpload = 0xCCE3E1;
constexpr DeathFlash::Look kDropperFlashLook = {0x0A, 0x1E, 0x7300, 0x7319, true, {0xAFA3, 0xAFD6, 0xB003}};
constexpr DeathFlash::Look kSunFlashLook = {0x0A, 0x16, 0xFFB4, 0xFFD5, true, {0x9DCE, 0x9E01, 0x9E2E}};

template <class T, class F>
void run_state_with(F state) {
    const uint16_t record = g_cpu->x;
    state(T(record));
    g_cpu->x = record;
    Ret_RTL();
}
template <class T, void (T::*state)() const>
void run_state() {
    run_state_with<T>([](const T &boss) { (boss.*state)(); });
}
template <void (DeathFlash::*state)() const>
void run_flash(const DeathFlash::Look &look) {
    const uint16_t record = g_cpu->x;
    (DeathFlash(record, look).*state)();
    g_cpu->x = record;
    Ret_RTL();
}

// A boss setup that spans frames (C:97F0, C:A9EE): the setup, then each tile block goes to the
// video memory by C:E3E1, which waits for a vertical blank. The setup is entered at the start and
// again at the address each upload returns to when it had to wait: that tells where it was.
template <class B>
void run_setup(uint32_t entry) {
    B boss(g_cpu->x);
    unsigned next = 0;
    if (g_entry_pc == entry) {
        boss.prepare();
    } else {
        while (B::upload_return(next) != g_entry_pc) ++next;
        ++next;
    }
    for (; next < B::kTileBlocks; ++next) {
        boss.queue_tile_block(next);
        if (!CallLongC(kTileUpload, B::upload_return(next))) return;
    }
    (void)boss.begin();
    Ret_RTL();
}
}  // namespace

extern "C" {
void Sun_Setup(void) { run_setup<SunBoss>(0xCC97F0); }
void Dropper_Setup(void) { run_setup<BombDropper>(0xCCA9EE); }
void Explosion_Start(void) { run_state<Explosion, &Explosion::start>(); }
void Explosion_Follow(void) { run_state<Explosion, &Explosion::follow>(); }
void Explosion_Burst(void) { run_state<Explosion, &Explosion::burst>(); }
void ExplosionSpark_Appear(void) { run_state<ExplosionSpark, &ExplosionSpark::appear>(); }
void ExplosionSpark_Burn(void) { run_state<ExplosionSpark, &ExplosionSpark::burn>(); }
void Dropper_Intro(void) { run_state<BombDropper, &BombDropper::intro>(); }
void Dropper_Travel(void) { run_state<BombDropper, &BombDropper::travel>(); }
void Dropper_Drop(void) { run_state<BombDropper, &BombDropper::drop>(); }
void Dropper_Hurt(void) { run_state<BombDropper, &BombDropper::hurt>(); }
void Dropper_Dying(void) { run_state<BombDropper, &BombDropper::dying>(); }
void Dropper_Fading(void) { run_state<BombDropper, &BombDropper::fading>(); }
void DroppedBomb_Launch(void) { run_state<DroppedBomb, &DroppedBomb::launch>(); }
void DroppedBomb_Rise(void) { run_state<DroppedBomb, &DroppedBomb::rise>(); }
void DroppedBomb_Climb(void) { run_state<DroppedBomb, &DroppedBomb::climb>(); }
void DroppedBomb_Wait(void) { run_state<DroppedBomb, &DroppedBomb::wait>(); }
void DroppedBomb_Fall(void) { run_state<DroppedBomb, &DroppedBomb::fall>(); }
void DropMarker_Appear(void) { run_state<DropMarker, &DropMarker::appear>(); }
void DropMarker_Blink(void) { run_state<DropMarker, &DropMarker::blink>(); }
void LaunchPuff_Appear(void) { run_state<LaunchPuff, &LaunchPuff::appear>(); }
void LaunchPuff_Burn(void) { run_state<LaunchPuff, &LaunchPuff::burn>(); }
void DropperFace_Appear(void) { run_state<DropperFace, &DropperFace::appear>(); }
void DropperFace_Follow(void) { run_state<DropperFace, &DropperFace::follow>(); }
void SunFlash_Appear(void) { run_flash<&DeathFlash::appear>(kSunFlashLook); }          // C:9DCE
void SunFlash_First(void) { run_flash<&DeathFlash::first>(kSunFlashLook); }            // C:9E01
void SunFlash_Second(void) { run_flash<&DeathFlash::second>(kSunFlashLook); }          // C:9E2E
void TouchMarker_Gone(void) { run_state_with<Boss>([](const Boss &marker) { BossEngine::remove(marker.record()); }); }   // C:A43C
void DropperFlash_Appear(void) { run_flash<&DeathFlash::appear>(kDropperFlashLook); }
void DropperFlash_First(void) { run_flash<&DeathFlash::first>(kDropperFlashLook); }
void DropperFlash_Second(void) { run_flash<&DeathFlash::second>(kDropperFlashLook); }
void Robot_Setup(void) { run_setup<RobotArena>(0xCCBE05); }
void FinalBoss_Setup(void) { run_setup<FinalBoss>(0xCCC63D); }
void Bouncer_Setup(void) { run_setup<Bouncer>(0xCCB33F); }
void Bouncer_Descend(void) { run_state<Bouncer, &Bouncer::descend>(); }
void Bouncer_Bounce(void) { run_state<Bouncer, &Bouncer::bounce>(); }
void Bouncer_Seeker(void) { run_state<Bouncer, &Bouncer::let_out_seeker>(); }
void Bouncer_Ring(void) { run_state<Bouncer, &Bouncer::let_out_ring>(); }
void Bouncer_Hold(void) { run_state<Bouncer, &Bouncer::hold>(); }
void Bouncer_Chase(void) { run_state<Bouncer, &Bouncer::chase>(); }
void Bouncer_Hurt(void) { run_state<Bouncer, &Bouncer::hurt>(); }
void Bouncer_Dying(void) { run_state<Bouncer, &Bouncer::dying>(); }
void Bouncer_Fading(void) { run_state<Bouncer, &Bouncer::fading>(); }
void BouncerFlash_Appear(void) { run_flash<&DeathFlash::appear>(kBouncerFlashLook); }
void BouncerFlash_First(void) { run_flash<&DeathFlash::first>(kBouncerFlashLook); }
void BouncerFlash_Second(void) { run_flash<&DeathFlash::second>(kBouncerFlashLook); }
void BouncerShot_Appear(void) { run_state<BouncerShot, &BouncerShot::appear>(); }
void BouncerShot_Fly(void) { run_state<BouncerShot, &BouncerShot::fly>(); }
void BouncerSeeker_Appear(void) { run_state<BouncerSeeker, &BouncerSeeker::appear>(); }
void BouncerSeeker_Seek(void) { run_state<BouncerSeeker, &BouncerSeeker::seek>(); }
void BouncerSeeker_Burst(void) { run_state<BouncerSeeker, &BouncerSeeker::burst>(); }
void BouncerEye_Appear(void) { run_state<BouncerEye, &BouncerEye::appear>(); }
void BouncerEye_Open(void) { run_state<BouncerEye, &BouncerEye::open>(); }
void BouncerEye_Watch(void) { run_state<BouncerEye, &BouncerEye::watch>(); }

void FinalBoss_Appear(void) { run_state<FinalBoss, &FinalBoss::appear>(); }
void FinalBoss_Patrol(void) { run_state<FinalBoss, &FinalBoss::patrol>(); }
void FinalBoss_Slam(void) { run_state<FinalBoss, &FinalBoss::slam>(); }
void FinalBoss_Collapse(void) { run_state<FinalBoss, &FinalBoss::collapse_scene>(); }
void FinalBoss_Pose(void) { run_state<FinalBoss, &FinalBoss::pose>(); }
void FinalBoss_Brighten(void) { run_state<FinalBoss, &FinalBoss::brighten>(); }
void FinalBoss_Hold(void) { run_state<FinalBoss, &FinalBoss::hold>(); }
void FinalBoss_Descend(void) { run_state<FinalBoss, &FinalBoss::descend>(); }
void FinalBoss_Burst(void) { run_state<FinalBoss, &FinalBoss::burst>(); }
void FinalBoss_Vanish(void) { run_state<FinalBoss, &FinalBoss::vanish_form1>(); }
void FinalBoss_Reform(void) { run_state<FinalBoss, &FinalBoss::reform>(); }
void FinalBoss_Fly(void) { run_state<FinalBoss, &FinalBoss::fly>(); }
void FinalBoss_Hurt(void) { run_state<FinalBoss, &FinalBoss::hurt>(); }
void FinalBoss_Dying(void) { run_state<FinalBoss, &FinalBoss::dying>(); }
void FinalBoss_Silence(void) { run_state<FinalBoss, &FinalBoss::silence>(); }
void FinalBoss_Escape(void) { run_state<FinalBoss, &FinalBoss::escape>(); }
void FinalBoss_Over(void) { run_state<FinalBoss, &FinalBoss::over>(); }
void FinalBossArm_Appear(void) { run_state<FinalBossArm, &FinalBossArm::appear>(); }
void FinalBossArm_Hang(void) { run_state<FinalBossArm, &FinalBossArm::hang>(); }
void FinalBossArm_Drop(void) { run_state<FinalBossArm, &FinalBossArm::drop>(); }
void FinalBossArm_Hold(void) { run_state<FinalBossArm, &FinalBossArm::hold>(); }
void FinalBossArm_Lift(void) { run_state<FinalBossArm, &FinalBossArm::lift>(); }
void FinalBossArm_Sink(void) { run_state<FinalBossArm, &FinalBossArm::sink>(); }
void FinalBossArm_Fall(void) { run_state<FinalBossArm, &FinalBossArm::fall>(); }
void FinalBossArm_Gone(void) { run_state<FinalBossArm, &FinalBossArm::gone>(); }
void FinalBall_Drop(void) { run_state<FinalBall, &FinalBall::drop>(); }
void FinalBall_Blink(void) { run_state<FinalBall, &FinalBall::blink>(); }
void FinalBall_HandOver(void) { run_state<FinalBall, &FinalBall::hand_over>(); }
void FinalBall_TakeOver(void) { run_state<FinalBall, &FinalBall::take_over>(); }
void FinalBall_Roll(void) { run_state<FinalBall, &FinalBall::roll_on>(); }
void FinalBossHead_Appear(void) { run_state<FinalBossHead, &FinalBossHead::appear>(); }
void FinalBossHead_Watch(void) { run_state<FinalBossHead, &FinalBossHead::watch>(); }
void FinalBossHead_Fallen(void) { run_state<FinalBossHead, &FinalBossHead::fallen>(); }
void FinalBossHead_Rise(void) { run_state<FinalBossHead, &FinalBossHead::rise>(); }
void FinalBossHead_Rest(void) { run_state<FinalBossHead, &FinalBossHead::rest>(); }
void FinalBossHead_Flash(void) { run_state<FinalBossHead, &FinalBossHead::flash>(); }
void FinalBossHead_Fade(void) { run_state<FinalBossHead, &FinalBossHead::fade>(); }
void FinalBossBeam_Appear(void) { run_state<FinalBossBeam, &FinalBossBeam::appear>(); }
void FinalBossBeam_Fall(void) { run_state<FinalBossBeam, &FinalBossBeam::fall>(); }
void FinalBoss_Volley(void) { run_state<FinalBoss, &FinalBoss::volley>(); }
void Robot_Idle(void) { run_state<RobotArena, &RobotArena::idle>(); }
void Robot_Arrive(void) { run_state<Robot, &Robot::arrive>(); }
void Robot_Enter(void) { run_state<Robot, &Robot::enter_arena>(); }
void Robot_Walk(void) { run_state<Robot, &Robot::walk>(); }
void Robot_Dying(void) { run_state<Robot, &Robot::dying>(); }
void Robot_Fading(void) { run_state<Robot, &Robot::fading>(); }
void RobotFlash_Appear(void) { run_flash<&DeathFlash::appear>(kRobotFlashLook); }
void RobotFlash_First(void) { run_flash<&DeathFlash::first>(kRobotFlashLook); }
void RobotFlash_Second(void) { run_flash<&DeathFlash::second>(kRobotFlashLook); }
void RobotBomb_Arm(void) { run_state<RobotBomb, &RobotBomb::arm>(); }
void RobotBomb_Fuse(void) { run_state<RobotBomb, &RobotBomb::fuse>(); }
void Sun_Intro(void) { run_state<SunBoss, &SunBoss::intro>(); }
void Sun_Walk(void) { run_state<SunBoss, &SunBoss::walk>(); }
void Sun_TurnPause(void) { run_state<SunBoss, &SunBoss::turn_pause>(); }
void Sun_Strike(void) { run_state<SunBoss, &SunBoss::strike>(); }
void Sun_Hurt(void) { run_state<SunBoss, &SunBoss::hurt>(); }
void Sun_Dying(void) { run_state<SunBoss, &SunBoss::dying>(); }
void Sun_Fading(void) { run_state<SunBoss, &SunBoss::fading>(); }
void SunSpark_Appear(void) { run_state<SunSpark, &SunSpark::appear>(); }
void SunSpark_Burn(void) { run_state<SunSpark, &SunSpark::burn>(); }
void SunGlow_Appear(void) { run_state<SunGlow, &SunGlow::appear>(); }
void SunGlow_Follow(void) { run_state<SunGlow, &SunGlow::follow>(); }
void SunGlow_Fade(void) { run_state<SunGlow, &SunGlow::fade>(); }
void SunFlare_Appear(void) { run_state<SunFlare, &SunFlare::appear>(); }
void SunFlare_Charge(void) { run_state<SunFlare, &SunFlare::charge>(); }
void SunFlare_Burst(void) { run_state<SunFlare, &SunFlare::burst>(); }
void SunFlare_Hold(void) { run_state<SunFlare, &SunFlare::hold>(); }
void SunArm_Right0(void) { run_state_with<SunArm>([](const SunArm &a) { a.appear(0); }); }
void SunArm_Right1(void) { run_state_with<SunArm>([](const SunArm &a) { a.appear(1); }); }
void SunArm_Right2(void) { run_state_with<SunArm>([](const SunArm &a) { a.appear(2); }); }
void SunArm_Left0(void) { run_state_with<SunArm>([](const SunArm &a) { a.appear(3); }); }
void SunArm_Left1(void) { run_state_with<SunArm>([](const SunArm &a) { a.appear(4); }); }
void SunArm_Left2(void) { run_state_with<SunArm>([](const SunArm &a) { a.appear(5); }); }
void SunArm_Sway(void) { run_state<SunArm, &SunArm::sway>(); }
void SunHand_Right(void) { run_state_with<SunHand>([](const SunHand &h) { h.appear(SunSide::Right); }); }
void SunHand_Left(void) { run_state_with<SunHand>([](const SunHand &h) { h.appear(SunSide::Left); }); }
void SunHand_Strike(void) { run_state<SunHand, &SunHand::strike>(); }
}

// ---------------------------------------------------------------------------------------------
// The routines every boss calls: these rows of the hook table are there for the fuzz runs. X is the record.

namespace {
Boss::HurtFlash hurt_flash_from_dp() { return {wram::ptr24(0x76), wram::ptr24(kScriptCursor)}; }

// What the callers leave in the direct page for a routine.
constexpr uint32_t kScriptArgument = 0x6A, kPriorityArgument = 0x40, kPointsArgument = 0x70, kBoxArgument = 0x6D;
constexpr uint32_t kSpeedArgument = 0x40, kAnchorX = 0x40, kAnchorY = 0x42;

template <typename Call>
void run(Call call) { call(Boss(g_cpu->x)); Ret_RTL(); }

}  // namespace

extern "C" {
void Boss_InsertChild(void) {   // C:E655
    run([](Boss b) { (void)b.insert_child(wram::ptr24(kScriptArgument), wram::u8(kPriorityArgument)); });
}
void Boss_SpawnChild(void) { run([](Boss b) { (void)b.spawn_child(wram::ptr24(kScriptArgument)); }); }        // C:E64F
void Boss_Defeated(void) { run([](Boss b) { b.defeated(); }); }                                              // C:9C62
void Boss_KeepAlive(void) { run([](Boss b) { b.keep_alive_while_player_dies(); }); }                         // C:9C76
void Boss_HurtTick2(void) { run([](Boss b) { (void)b.hurt_tick(hurt_flash_from_dp()); }); }                  // C:A6E9
void Boss_HurtTick(void) { run([](Boss b) { (void)b.hurt_tick_splitting(hurt_flash_from_dp()); }); }         // C:A5BC
void Boss_SenseFlames(void) { run([](Boss b) { b.sense_flames(wram::ptr24(kPointsArgument)); }); }           // C:A266
void Boss_SenseThrownBombs(void) { run([](Boss b) { (void)b.sense_thrown_bombs(wram::ptr24(kBoxArgument)); }); }   // C:96D9
void Boss_MoveXFacing(void) { run([](Boss b) { b.move_along_facing(wram::u16(kSpeedArgument)); }); }         // C:E73D
void Boss_AnchorSprites(void) { run([](Boss b) { b.anchor_sprites(wram::u16(kAnchorX), wram::u16(kAnchorY)); }); }   // C:E3A1
void Boss_AnchorSpritesDefault(void) { run([](Boss b) { b.anchor_sprites(0x30, 0x30); }); }                  // C:E36E
void Boss_TouchPlayer(void) { run([](Boss b) { (void)b.touch_player(wram::ptr24(kBoxArgument)); }); }        // C:A538
}
