// The enemies' hook adapters. The game itself calls enemies.hpp: these rows of the hook table are there for the
// fuzz runs, that compare one routine at a time with the interpreter (hybrid --fuzz).
#include "bombs.hpp"
#include "enemies.hpp"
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
void run_plain(Routine routine) { (void)current().update_plain(routine); Ret_RTL(); }
// The routines whose answer is the carry flag.
void answer(bool yes) { SetFlag(FC, yes); Ret_RTL(); }

void look(Axis axis, Note note) {
    (void)current().look_along(axis, note, wram::u16(kSightRange), wram::u16(kSightFlags) & kThroughWalls);
    Ret_RTL();
}
}  // namespace

extern "C" {
void Enemy_CellTaken(void) { answer(Enemy::cell_taken(wram::u16(wram::addr::LastCellTested))); }
void Enemy_HarmlessType(void) { answer(Enemy(wram::u16(kOther)).scan_harmless_types().harmless); }
void Enemy_OnPlayerCell(void) { answer(Enemy::on_cell(current().u16(Object::Cell)).enemy.has_value()); }

void Enemy_ObjectsUpdate(void) { (void)enemy::update_objects(); Ret_RTL(); }
void Enemy_PlayerContact(void) { (void)Enemy::touch_player(player::Player(wram::u16(kObject))); Ret_RTL(); }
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
void Enemy_SetOffRow(void) { run([](Enemy e) { e.set_off_charge(Axis::Row, wram::u16(kChargeStep)); }); }
void Enemy_SetOffColumn(void) { run([](Enemy e) { e.set_off_charge(Axis::Column, wram::u16(kChargeStep)); }); }
void Enemy_PullPlayer(void) { (void)Enemy::pull_player(wram::u16(kPullWay)); Ret_RTL(); }
void Enemy_StartPulling(void) { run([](Enemy e) { e.start_pulling(wram::u16(kPullWay)); }); }
void Enemy_ClaimPlayer(void) { run([](Enemy e) { (void)e.claim_player(wram::u16(kPullWay)); }); }
void Enemy_PickUp(void) { run([](Enemy e) { e.pick_up(wram::u16(kOther)); }); }
void Enemy_SpawnBlast(void) {
    const BlastKind kind = g_cpu->a ? BlastKind::Piercing : BlastKind::Plain;
    (void)current().spawn_blast(kind, wram::u16(kNotedCell));
    Ret_RTL();
}

void Enemy_HurtDone(void) { run([](Enemy e) { (void)e.recover(); }); }
void Enemy_Dying(void) { run([](Enemy e) { (void)e.start_dying(); }); }
void Enemy_Die(void) { run([](Enemy e) { (void)e.die(); }); }
void Enemy_DeathAnimation(void) { run([](Enemy e) { (void)e.start_death_animation(); }); }
void Enemy_DyingOver(void) { run([](Enemy e) { (void)e.end_dying(); }); }
void Enemy_FlameCheck(void) { run([](Enemy e) { (void)e.flame_check(); }); }
void Enemy_TimerDone(void) { run([](Enemy e) { (void)e.timer_done(); }); }
void Enemy_CommonTick(void) { run([](Enemy e) { (void)e.common_tick(); }); }
void Enemy_NoteCells(void) { run([](Enemy e) { (void)e.note_cells(); }); }
void Enemy_SeesPlayerXRay(void) { run([](Enemy e) { (void)e.look_through_walls(); }); }
void Enemy_StartLegHorizontal(void) { run([](Enemy e) { (void)e.start_leg_horizontal(); }); }
void Enemy_StartLegVertical(void) { run([](Enemy e) { (void)e.start_leg_vertical(); }); }
void Enemy_StartLeg(void) { run([](Enemy e) { (void)e.start_leg(); }); }
void Enemy_ChaseDetour(void) { run([](Enemy e) { (void)e.detour(); }); }
void Enemy_ChaseLeg(void) { run([](Enemy e) { (void)e.chase_leg(); }); }
void Enemy_ChaseUpdate(void) { run([](Enemy e) { (void)e.chase_update(); }); }
void Enemy_ReadNeighbours(void) { run([](Enemy e) { (void)e.read_neighbours(); }); }
void Enemy_PickRandomMove(void) { run([](Enemy e) { (void)e.try_pick_direction(); }); }
void Enemy_StartMove(void) { run([](Enemy e) { (void)e.start_move(); }); }
void Enemy_SetVelocity(void) { run([](Enemy e) { (void)e.set_velocity(); }); }
void Enemy_ContinueMove(void) { run([](Enemy e) { (void)e.try_continue(); }); }
void Enemy_MoveStep(void) { run([](Enemy e) { (void)e.move_step(); }); }
void Enemy_FinishStep(void) { run([](Enemy e) { (void)e.finish_step(); }); }
void Enemy_KeepToLane(void) { run([](Enemy e) { (void)e.keep_to_lane(); }); }
void Enemy_StopAtCentre(void) { run([](Enemy e) { (void)e.stop_at_cell_centre(); }); }
void Enemy_LookToCharge(void) { run([](Enemy e) { (void)e.look_to_charge(); }); }
void Enemy_WatchStep(void) { run([](Enemy e) { (void)e.watch_step(); }); }
void Enemy_ChargeStep(void) { run([](Enemy e) { (void)e.charge_step(); }); }
void Enemy_StartLunge(void) { run([](Enemy e) { (void)e.start_lunge(); }); }
void Enemy_Strike(void) { run([](Enemy e) { (void)e.strike(); }); }
void Enemy_LungeFrame(void) { run([](Enemy e) { (void)e.lunge_frame(); }); }
void Enemy_LungeTick(void) { run([](Enemy e) { (void)e.lunge_tick(); }); }
void Enemy_CatchPlayer(void) { run([](Enemy e) { (void)e.catch_player(); }); }
void Enemy_LandPlayer(void) { run([](Enemy e) { (void)e.land_player(); }); }
void Enemy_ThrowPlayer(void) { run([](Enemy e) { (void)e.throw_player(); }); }
void Enemy_TryPassOn(void) { run([](Enemy e) { (void)e.try_pass_on(); }); }
void Enemy_PassStep(void) { run([](Enemy e) { (void)e.pass_step(); }); }
void Enemy_PickPassDirection(void) { run([](Enemy e) { (void)e.pick_pass_direction(); }); }
void Enemy_LayBlock(void) { run([](Enemy e) { (void)e.lay_block(); }); }
void Enemy_LurkPose(void) { run([](Enemy e) { (void)e.lurk_pose(); }); }
void Enemy_LurkStep(void) { run([](Enemy e) { (void)e.lurk_step(); }); }
void Enemy_WarmUp(void) { run([](Enemy e) { (void)e.warming_up(); }); }
void Enemy_DashStep(void) { run([](Enemy e) { (void)e.dash_step(); }); }
void Enemy_PickDashDirection(void) { run([](Enemy e) { (void)e.pick_dash_direction(); }); }
void Enemy_LetGoOfPlayer(void) { run([](Enemy e) { (void)e.let_go_of_player(); }); }
void Enemy_StopPulling(void) { run([](Enemy e) { (void)e.stop_pulling(); }); }
void Enemy_LookToPull(void) { run([](Enemy e) { (void)e.look_to_pull(); }); }
void Enemy_KeepPulling(void) { run([](Enemy e) { (void)e.keep_pulling(); }); }
void Enemy_PullTick(void) { run([](Enemy e) { (void)e.pull_tick(); }); }
void Enemy_SpeedUpAfterHit(void) { run([](Enemy e) { (void)e.speed_up_after_hit(); }); }
void Enemy_ResetAI(void) { run([](Enemy e) { (void)e.reset_ai(); }); }
void Enemy_StartAttack(void) { run([](Enemy e) { (void)e.start_attack(); }); }
void Enemy_NoteGfxCell(void) { run([](Enemy e) { (void)e.note_gfx_cell(); }); }
void Enemy_WaitAfterBlast(void) { run([](Enemy e) { (void)e.wait_after_blast(); }); }
void Enemy_Dispatch(void) { run([](Enemy e) { (void)e.dispatch(); }); }
void Enemy_WalkIn(void) { run([](Enemy e) { (void)e.walk_in(); }); }
void Enemy_ThrowTick(void) { run([](Enemy e) { (void)e.throw_tick(); }); }
void Enemy_PlayBombs(void) { run([](Enemy e) { (void)e.play_bombs(); }); }
void Enemy_HuntStep(void) { run([](Enemy e) { (void)e.hunt_step(); }); }
void Enemy_ResetHunt(void) { run([](Enemy e) { (void)e.reset_hunt(); }); }
void Enemy_Linger(void) { run([](Enemy e) { (void)e.linger(); }); }
void Enemy_LookForBorder(void) { run([](Enemy e) { (void)e.look_for_border(); }); }
void Enemy_LiftContact(void) { run([](Enemy e) { (void)e.lift_contact(); }); }
void Enemy_IntroTick(void) { run([](Enemy e) { (void)e.intro_tick(); }); }
void Enemy_DropCarried(void) { run([](Enemy e) { (void)e.drop_carried(); }); }
void Enemy_HurtStop(void) { run([](Enemy e) { (void)e.let_go(); }); }
void Enemy_Hurt(void) { run([](Enemy e) { (void)e.hurt(); }); }

void Enemy_SwitchWaysEven(void) { run([](Enemy e) { (void)e.switch_ways(SwitchParity::Even); }); }
void Enemy_SwitchWaysOdd(void) { run([](Enemy e) { (void)e.switch_ways(SwitchParity::Odd); }); }
void Enemy_AttackPiercing(void) { run([](Enemy e) { (void)e.attack(BlastKind::Piercing); }); }
void Enemy_AttackPlain(void) { run([](Enemy e) { (void)e.attack(BlastKind::Plain); }); }
void Enemy_FaceChase(void) { run([](Enemy e) { (void)e.face_heading(enemy::kChaseAnims); }); }
void Enemy_FaceChaseKeepAction(void) { run([](Enemy e) { (void)e.face_heading(enemy::kChaseAnims, Enemy::Action::Keep); }); }
void Enemy_FaceHurtChase(void) { run([](Enemy e) { (void)e.face_heading(enemy::kHurtChaseAnims); }); }
void Enemy_UpdateGeneric(void) { run([](Enemy e) { (void)e.update_generic(); }); }
void Enemy_UpdateXRayChaser(void) { run([](Enemy e) { (void)e.update_xray_chaser(); }); }
void Enemy_UpdateHurtChaser(void) { run([](Enemy e) { (void)e.update_hurt_chaser(); }); }
void Enemy_UpdateBlaster(void) { run([](Enemy e) { (void)e.update_blaster(BlastKind::Piercing); }); }
void Enemy_UpdateQuickBlaster(void) { run([](Enemy e) { (void)e.update_blaster(BlastKind::Plain); }); }
void Enemy_UpdateQuickeningChaser(void) { run([](Enemy e) { (void)e.update_quickening_chaser(); }); }
void Enemy_UpdatePuller(void) { run([](Enemy e) { (void)e.update_puller(); }); }
void Enemy_UpdateEvenSwitchChaser(void) { run([](Enemy e) { (void)e.update_switch_chaser(SwitchParity::Even); }); }
void Enemy_UpdateOddSwitchChaser(void) { run([](Enemy e) { (void)e.update_switch_chaser(SwitchParity::Odd); }); }
void Enemy_UpdateDasher(void) { run([](Enemy e) { (void)e.update_dasher(); }); }
void Enemy_UpdateLurker(void) { run([](Enemy e) { (void)e.update_lurker(); }); }
void Enemy_UpdateJumpPad(void) { run([](Enemy e) { (void)e.update_jump_pad(); }); }
void Enemy_UpdateLunger(void) { run([](Enemy e) { (void)e.update_lunger(); }); }
void Enemy_UpdateCharger(void) { run([](Enemy e) { (void)e.update_charger(); }); }
void Enemy_UpdateExit(void) { run([](Enemy e) { (void)e.update_exit(); }); }
void Enemy_UpdateShot(void) { run([](Enemy e) { (void)e.update_shot(); }); }
void Enemy_UpdateBlockPasser(void) { run([](Enemy e) { (void)e.update_block_passer(); }); }
void Enemy_UpdateBlockLayer(void) { run([](Enemy e) { (void)e.update_block_layer(); }); }
void Enemy_UpdateLifter(void) { run([](Enemy e) { (void)e.update_mini_boss(MiniBoss::Lifter); }); }
void Enemy_UpdateJuggler(void) { run([](Enemy e) { (void)e.update_mini_boss(MiniBoss::Juggler); }); }

void Enemy_UpdateExtraLife(void) { run_plain(Routine::ExtraLife); }
void Enemy_UpdateBombEater(void) { run_plain(Routine::BombEater); }
void Enemy_UpdateIgniter(void) { run_plain(Routine::Igniter); }
void Enemy_UpdateShooter(void) { run_plain(Routine::Shooter); }
void Enemy_UpdateTeleporter(void) { run_plain(Routine::Teleporter); }
void Enemy_UpdateRider(void) { run_plain(Routine::Rider); }
void Enemy_UpdateCart(void) { run_plain(Routine::Cart); }
void Enemy_UpdateShuttle(void) { run_plain(Routine::Shuttle); }
void Enemy_UpdateTrackBlock(void) { run_plain(Routine::TrackBlock); }
void Enemy_UpdateLiftOff(void) { run_plain(Routine::LiftOff); }
void Enemy_UpdateFurnace(void) { run_plain(Routine::Furnace); }
void Enemy_UpdatePushBlock(void) { run_plain(Routine::PushBlock); }
void Enemy_UpdateSpatBomb(void) { run_plain(Routine::SpatBomb); }
void Enemy_UpdatePulledBomb(void) { run_plain(Routine::PulledBomb); }
void Enemy_UpdateKickedBomb(void) { run_plain(Routine::KickedBomb); }
void Enemy_UpdateWalkingBomb(void) { run_plain(Routine::WalkingBomb); }
void Enemy_UpdateThrownBomb(void) { run_plain(Routine::ThrownBomb); }
void Enemy_UpdateSunSpawner(void) { run_plain(Routine::SunSpawner); }
void Enemy_UpdateDropperSpawner(void) { run_plain(Routine::DropperSpawner); }
void Enemy_UpdateBouncerSpawner(void) { run_plain(Routine::BouncerSpawner); }
void Enemy_UpdateRobotSpawner(void) { run_plain(Routine::RobotSpawner); }
void Enemy_UpdateFinalSpawner(void) { run_plain(Routine::FinalSpawner); }
}
