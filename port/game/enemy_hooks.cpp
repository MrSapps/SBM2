// The enemies' hook adapters. The game itself calls enemies.hpp: these rows of the hook table are there for the
// fuzz runs, that compare one routine at a time with the interpreter (hybrid --fuzz).
#include "bombs.hpp"
#include "enemies.hpp"
#include "enemy_blaster.hpp"
#include "enemy_block.hpp"
#include "enemy_charger.hpp"
#include "enemy_chasers.hpp"
#include "enemy_dasher.hpp"
#include "enemy_exit.hpp"
#include "enemy_hunt.hpp"
#include "enemy_jump_pad.hpp"
#include "enemy_lunger.hpp"
#include "enemy_mini_boss.hpp"
#include "enemy_puller.hpp"
#include "player.hpp"
#include "stage.hpp"
#include "wram.hpp"

extern "C" {
#include "hook.h"
}

namespace {
using enemy::Axis;
using enemy::BlastKind;
using enemy::Enemy;
using enemy::MiniBoss;
using enemy::MiniBossKind;
using enemy::Note;
using enemy::Routine;
using enemy::SwitchParity;

// What the callers leave in the direct page for a routine.
constexpr uint32_t kObject = 0x6A, kOther = 0x97, kDropped = 0x85;
constexpr uint32_t kChargeStep = 0x40, kPullWay = 0x50, kNotedCell = 0x5E;
constexpr uint32_t kSightRange = 0x7E5D96, kSightFlags = 0x7E5D98;
constexpr uint16_t kThroughWalls = 0x8000;

Enemy current() { return Enemy(wram::u16(kObject)); }

template <typename Call>
void run(Call call) { call(current()); Ret_RTL(); }
void run_routine(Routine routine) { current().run(routine); Ret_RTL(); }
// The routines whose answer is the carry flag.
void answer(bool yes) { SetFlag(FC, yes); Ret_RTL(); }

void look(Axis axis, Note note) {
    (void)current().look_along(axis, note, wram::u16(kSightRange), wram::u16(kSightFlags) & kThroughWalls);
    Ret_RTL();
}
}  // namespace

extern "C" {
void Enemy_CellTaken(void) { answer(Enemy::cell_taken(wram::u16(wram::addr::LastCellTested))); }
void Enemy_HarmlessType(void) { answer(Enemy(wram::u16(kOther)).never_hurts()); }
void Enemy_OnPlayerCell(void) { answer(Enemy::on_cell(current().u16(Object::Cell)).has_value()); }

void Enemy_ObjectsUpdate(void) { enemy::update_objects(); Ret_RTL(); }
void Enemy_PlayerContact(void) { Enemy::touch_player(player::Player(wram::u16(kObject))); Ret_RTL(); }
void Enemy_CarriedTiles(void) { current().copy_carried_tiles(Object(wram::u16(kDropped))); Ret_RTL(); }
void Enemy_SightRow(void) { look(Axis::Row, Note::Heading); }
void Enemy_SightColumn(void) { look(Axis::Column, Note::Heading); }
void Enemy_SightRowTarget(void) { look(Axis::Row, Note::Target); }
void Enemy_SightColumnTarget(void) { look(Axis::Column, Note::Target); }
void Enemy_SeesPlayer(void) {
    (void)current().look_for_player(wram::u16(kSightRange), wram::u16(kSightFlags) & kThroughWalls);
    Ret_RTL();
}
void Enemy_AimAtPlayer(void) { run([](Enemy e) { e.aim_at_player(); }); }
void Enemy_SetOffRow(void) { run([](Enemy e) { enemy::Charger(e.ptr()).set_off_charge(Axis::Row, wram::u16(kChargeStep)); }); }
void Enemy_SetOffColumn(void) { run([](Enemy e) { enemy::Charger(e.ptr()).set_off_charge(Axis::Column, wram::u16(kChargeStep)); }); }
void Enemy_PullPlayer(void) { enemy::Puller::pull_player(wram::u16(kPullWay)); Ret_RTL(); }
void Enemy_StartPulling(void) { run([](Enemy e) { enemy::Puller(e.ptr()).start_pulling(wram::u16(kPullWay)); }); }
void Enemy_ClaimPlayer(void) { run([](Enemy e) { (void)enemy::Puller(e.ptr()).claim_player(wram::u16(kPullWay)); }); }
void Enemy_PickUp(void) { run([](Enemy e) { MiniBoss(e.ptr(), MiniBossKind::Lifter).pick_up(wram::u16(kOther)); }); }
void Enemy_SpawnBlast(void) {
    const BlastKind kind = g_cpu->a ? BlastKind::Piercing : BlastKind::Plain;
    enemy::Blaster(wram::u16(kObject), kind).spawn_blast(wram::u16(kNotedCell));
    Ret_RTL();
}

void Enemy_HurtDone(void) { run([](Enemy e) { e.recover(); }); }
void Enemy_Dying(void) { run([](Enemy e) { e.start_dying(); }); }
void Enemy_Die(void) { run([](Enemy e) { e.die(); }); }
void Enemy_DeathAnimation(void) { run([](Enemy e) { e.start_death_animation(); }); }
void Enemy_DyingOver(void) { run([](Enemy e) { e.end_dying(); }); }
void Enemy_FlameCheck(void) { run([](Enemy e) { e.flame_check(); }); }
void Enemy_TimerDone(void) { run([](Enemy e) { e.timer_done(); }); }
void Enemy_CommonTick(void) { run([](Enemy e) { e.common_tick(); }); }
void Enemy_NoteCells(void) { run([](Enemy e) { e.note_cells(); }); }
void Enemy_SeesPlayerXRay(void) { run([](Enemy e) { (void)e.look_through_walls(); }); }
void Enemy_StartLegHorizontal(void) { run([](Enemy e) { e.start_leg_horizontal(); }); }
void Enemy_StartLegVertical(void) { run([](Enemy e) { e.start_leg_vertical(); }); }
void Enemy_StartLeg(void) { run([](Enemy e) { e.start_leg(); }); }
void Enemy_ChaseDetour(void) { run([](Enemy e) { e.detour(); }); }
void Enemy_ChaseLeg(void) { run([](Enemy e) { e.chase_leg(); }); }
void Enemy_ChaseUpdate(void) { run([](Enemy e) { e.chase_update(); }); }
void Enemy_ReadNeighbours(void) { run([](Enemy e) { e.read_neighbours(); }); }
void Enemy_PickRandomMove(void) { run([](Enemy e) { (void)e.try_pick_direction(); }); }
void Enemy_StartMove(void) { run([](Enemy e) { e.start_move(); }); }
void Enemy_SetVelocity(void) { run([](Enemy e) { e.set_velocity(); }); }
void Enemy_ContinueMove(void) { run([](Enemy e) { (void)e.try_continue(); }); }
void Enemy_MoveStep(void) { run([](Enemy e) { (void)e.move_step(); }); }
void Enemy_FinishStep(void) { run([](Enemy e) { (void)e.finish_step(); }); }
void Enemy_KeepToLane(void) { run([](Enemy e) { e.keep_to_lane(); }); }
void Enemy_StopAtCentre(void) { run([](Enemy e) { e.stop_at_cell_centre(); }); }
void Enemy_LookToCharge(void) { run([](Enemy e) { (void)enemy::Charger(e.ptr()).look_to_charge(); }); }
void Enemy_WatchStep(void) { run([](Enemy e) { enemy::Charger(e.ptr()).watch_step(); }); }
void Enemy_ChargeStep(void) { run([](Enemy e) { enemy::Charger(e.ptr()).charge_step(); }); }
void Enemy_StartLunge(void) { run([](Enemy e) { enemy::Lunger(e.ptr()).start_lunge(); }); }
void Enemy_Strike(void) { run([](Enemy e) { enemy::Lunger(e.ptr()).strike(); }); }
void Enemy_LungeFrame(void) { run([](Enemy e) { (void)enemy::Lunger(e.ptr()).lunge_frame(); }); }
void Enemy_LungeTick(void) { run([](Enemy e) { (void)enemy::Lunger(e.ptr()).lunge_tick(); }); }
void Enemy_CatchPlayer(void) { run([](Enemy e) { (void)enemy::JumpPad(e.ptr()).catch_player(); }); }
void Enemy_LandPlayer(void) { run([](Enemy e) { (void)enemy::JumpPad(e.ptr()).land_player(); }); }
void Enemy_ThrowPlayer(void) { run([](Enemy e) { enemy::JumpPad(e.ptr()).throw_player(); }); }
void Enemy_TryPassOn(void) { run([](Enemy e) { (void)enemy::BlockPasser(e.ptr()).try_pass_on(); }); }
void Enemy_PassStep(void) { run([](Enemy e) { enemy::BlockPasser(e.ptr()).pass_step(); }); }
void Enemy_PickPassDirection(void) { run([](Enemy e) { (void)enemy::BlockPasser(e.ptr()).pick_pass_direction(); }); }
void Enemy_LayBlock(void) { run([](Enemy e) { enemy::BlockLayer(e.ptr()).lay_block(); }); }
void Enemy_LurkPose(void) { run([](Enemy e) { enemy::Lurker(e.ptr()).lurk_pose(); }); }
void Enemy_LurkStep(void) { run([](Enemy e) { enemy::Lurker(e.ptr()).lurk_step(); }); }
void Enemy_WarmUp(void) { run([](Enemy e) { (void)enemy::Dasher(e.ptr()).warming_up(); }); }
void Enemy_DashStep(void) { run([](Enemy e) { enemy::Dasher(e.ptr()).dash_step(); }); }
void Enemy_PickDashDirection(void) { run([](Enemy e) { (void)enemy::Dasher(e.ptr()).pick_dash_direction(); }); }
void Enemy_LetGoOfPlayer(void) { run([](Enemy e) { enemy::Puller(e.ptr()).let_go_of_player(); }); }
void Enemy_StopPulling(void) { run([](Enemy e) { enemy::Puller(e.ptr()).stop_pulling(); }); }
void Enemy_LookToPull(void) { run([](Enemy e) { (void)enemy::Puller(e.ptr()).look_to_pull(); }); }
void Enemy_KeepPulling(void) { run([](Enemy e) { (void)enemy::Puller(e.ptr()).keep_pulling(); }); }
void Enemy_PullTick(void) { run([](Enemy e) { (void)enemy::Puller(e.ptr()).pull_tick(); }); }
void Enemy_SpeedUpAfterHit(void) { run([](Enemy e) { enemy::QuickeningChaser(e.ptr()).speed_up_after_hit(); }); }
void Enemy_ResetAI(void) { run([](Enemy e) { enemy::Blaster(e.ptr(), BlastKind::Plain).reset_ai(); }); }
void Enemy_StartAttack(void) { run([](Enemy e) { enemy::Blaster(e.ptr(), BlastKind::Plain).start_attack(); }); }
void Enemy_NoteGfxCell(void) { run([](Enemy e) { (void)e.note_gfx_cell(); }); }
void Enemy_WaitAfterBlast(void) { run([](Enemy e) { enemy::Blaster(e.ptr(), BlastKind::Plain).wait_after_blast(); }); }
void Enemy_Dispatch(void) { run([](Enemy e) { e.dispatch(); }); }
void Enemy_WalkIn(void) { run([](Enemy e) { MiniBoss(e.ptr(), MiniBossKind::Lifter).walk_in(); }); }
void Enemy_ThrowTick(void) { run([](Enemy e) { MiniBoss(e.ptr(), MiniBossKind::Lifter).throw_tick(); }); }
void Enemy_PlayBombs(void) { run([](Enemy e) { MiniBoss(e.ptr(), MiniBossKind::Juggler).play_bombs(); }); }
void Enemy_HuntStep(void) { run([](Enemy e) { enemy::Hunt(e.ptr()).step(); }); }
void Enemy_ResetHunt(void) { run([](Enemy e) { enemy::Hunt(e.ptr()).reset(); }); }
void Enemy_Linger(void) { run([](Enemy e) { MiniBoss(e.ptr(), MiniBossKind::Lifter).linger(); }); }
void Enemy_LookForBorder(void) { run([](Enemy e) { MiniBoss(e.ptr(), MiniBossKind::Lifter).look_for_border(); }); }
void Enemy_LiftContact(void) { run([](Enemy e) { MiniBoss(e.ptr(), MiniBossKind::Lifter).lift_contact(); }); }
void Enemy_IntroTick(void) { run([](Enemy e) { (void)MiniBoss(e.ptr(), MiniBossKind::Lifter).intro_tick(); }); }
void Enemy_DropCarried(void) { run([](Enemy e) { e.drop_carried(); }); }
void Enemy_HurtStop(void) { run([](Enemy e) { e.let_go(); }); }
void Enemy_Hurt(void) { run([](Enemy e) { e.hurt(); }); }

void Enemy_SwitchWaysEven(void) { run([](Enemy e) { enemy::SwitchChaser(e.ptr(), SwitchParity::Even).switch_ways(); }); }
void Enemy_SwitchWaysOdd(void) { run([](Enemy e) { enemy::SwitchChaser(e.ptr(), SwitchParity::Odd).switch_ways(); }); }
void Enemy_AttackPiercing(void) { run([](Enemy e) { enemy::Blaster(e.ptr(), BlastKind::Piercing).attack(); }); }
void Enemy_AttackPlain(void) { run([](Enemy e) { enemy::Blaster(e.ptr(), BlastKind::Plain).attack(); }); }
void Enemy_FaceChase(void) { run([](Enemy e) { e.face_heading(enemy::kChaseAnims); }); }
void Enemy_FaceChaseKeepAction(void) { run([](Enemy e) { e.face_heading(enemy::kChaseAnims, Enemy::Action::Keep); }); }
void Enemy_FaceHurtChase(void) { run([](Enemy e) { e.face_heading(enemy::kHurtChaseAnims); }); }
void Enemy_UpdateGeneric(void) { run_routine(Routine::Generic); }
void Enemy_UpdateXRayChaser(void) { run_routine(Routine::XRayChaser); }
void Enemy_UpdateHurtChaser(void) { run_routine(Routine::HurtChaser); }
void Enemy_UpdateBlaster(void) { run_routine(Routine::Blaster); }
void Enemy_UpdateQuickBlaster(void) { run_routine(Routine::QuickBlaster); }
void Enemy_UpdateQuickeningChaser(void) { run_routine(Routine::QuickeningChaser); }
void Enemy_UpdatePuller(void) { run_routine(Routine::Puller); }
void Enemy_UpdateEvenSwitchChaser(void) { run_routine(Routine::EvenSwitchChaser); }
void Enemy_UpdateOddSwitchChaser(void) { run_routine(Routine::OddSwitchChaser); }
void Enemy_UpdateDasher(void) { run_routine(Routine::Dasher); }
void Enemy_UpdateLurker(void) { run_routine(Routine::Lurker); }
void Enemy_UpdateJumpPad(void) { run_routine(Routine::JumpPad); }
void Enemy_UpdateLunger(void) { run_routine(Routine::Lunger); }
void Enemy_UpdateCharger(void) { run_routine(Routine::Charger); }
void Enemy_UpdateExit(void) { run_routine(Routine::Exit); }
void Enemy_UpdateShot(void) { run_routine(Routine::Shot); }
void Enemy_UpdateBlockPasser(void) { run_routine(Routine::BlockPasser); }
void Enemy_UpdateBlockLayer(void) { run_routine(Routine::BlockLayer); }
void Enemy_UpdateLifter(void) { run_routine(Routine::Lifter); }
void Enemy_UpdateJuggler(void) { run_routine(Routine::Juggler); }

void Enemy_UpdateExtraLife(void) { run_routine(Routine::ExtraLife); }
void Enemy_UpdateBombEater(void) { run_routine(Routine::BombEater); }
void Enemy_UpdateIgniter(void) { run_routine(Routine::Igniter); }
void Enemy_UpdateShooter(void) { run_routine(Routine::Shooter); }
void Enemy_UpdateTeleporter(void) { run_routine(Routine::Teleporter); }
void Enemy_UpdateRider(void) { run_routine(Routine::Rider); }
void Enemy_UpdateCart(void) { run_routine(Routine::Cart); }
void Enemy_UpdateShuttle(void) { run_routine(Routine::Shuttle); }
void Enemy_UpdateTrackBlock(void) { run_routine(Routine::TrackBlock); }
void Enemy_UpdateLiftOff(void) { run_routine(Routine::LiftOff); }
void Enemy_UpdateFurnace(void) { run_routine(Routine::Furnace); }
void Enemy_UpdatePushBlock(void) { run_routine(Routine::PushBlock); }
void Enemy_UpdateSpatBomb(void) { run_routine(Routine::SpatBomb); }
void Enemy_UpdatePulledBomb(void) { run_routine(Routine::PulledBomb); }
void Enemy_UpdateKickedBomb(void) { run_routine(Routine::KickedBomb); }
void Enemy_UpdateWalkingBomb(void) { run_routine(Routine::WalkingBomb); }
void Enemy_UpdateThrownBomb(void) { run_routine(Routine::ThrownBomb); }
void Enemy_UpdateSunSpawner(void) { run_routine(Routine::SunSpawner); }
void Enemy_UpdateDropperSpawner(void) { run_routine(Routine::DropperSpawner); }
void Enemy_UpdateBouncerSpawner(void) { run_routine(Routine::BouncerSpawner); }
void Enemy_UpdateRobotSpawner(void) { run_routine(Routine::RobotSpawner); }
void Enemy_UpdateFinalSpawner(void) { run_routine(Routine::FinalSpawner); }
}
