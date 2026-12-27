// The bosses' states: see boss_states.hpp.
#include "boss_states.hpp"

#include <algorithm>
#include <cassert>
#include <iterator>

#include "boss.hpp"
#include "boss_blast.hpp"
#include "boss_bouncer.hpp"
#include "boss_dropper.hpp"
#include "boss_engine.hpp"
#include "boss_final.hpp"
#include "boss_robot.hpp"
#include "boss_shared.hpp"
#include "boss_sun.hpp"
#include "flow.hpp"
#include "wram.hpp"

namespace boss_states {
namespace {

using namespace boss_shared;

constexpr DeathFlash::Look kDropperFlashLook = {0x0A, 0x1E, 0x7300, 0x7319, true, {0xAFA3, 0xAFD6, 0xB003}};
constexpr DeathFlash::Look kSunFlashLook = {0x0A, 0x16, 0xFFB4, 0xFFD5, true, {0x9DCE, 0x9E01, 0x9E2E}};

template <auto member> struct Of;
template <class T, void (T::*member)() const> struct Of<member> { using Type = T; };

template <auto member>
void state(uint16_t record) { (typename Of<member>::Type(record).*member)(); }
template <void (DeathFlash::*member)() const, const DeathFlash::Look &look>
void flash(uint16_t record) { (DeathFlash(record, look).*member)(); }

// A boss is set up over several frames: what can be done at once, then its tile blocks, one a frame.
template <class B>
void set_up(uint16_t record, unsigned block) {
    const B boss(record);
    if (block == 0) boss.prepare();
    if (block == B::kTileBlocks) {
        (void)boss.begin();
        return;
    }
    flow::then(flow::Step::BossSetup, record, block + 1);
    BossEngine::upload_tiles(B::tile_block(block));
}

void idle(uint16_t) {}

struct State {
    uint16_t code;
    void (*run)(uint16_t record);
};
constexpr State kStates[] = {
    {0x97F0, [](uint16_t record) { set_up<SunBoss>(record, 0); }},
    {0x9A85, state<&SunBoss::intro>},
    {0x9ABA, state<&SunBoss::walk>},
    {0x9B54, state<&SunBoss::turn_pause>},
    {0x9BDD, state<&SunBoss::strike>},
    {0x9CA7, state<&SunBoss::hurt>},
    {0x9D44, state<&SunBoss::dying>},
    {0x9DB4, state<&SunBoss::fading>},
    {0x9DCE, flash<&DeathFlash::appear, kSunFlashLook>},
    {0x9E01, flash<&DeathFlash::first, kSunFlashLook>},
    {0x9E2E, flash<&DeathFlash::second, kSunFlashLook>},
    {0x9EE4, state<&SunSpark::appear>},
    {0x9F37, state<&SunSpark::burn>},
    {0x9F51, state<&SunGlow::appear>},
    {0x9F7C, state<&SunGlow::follow>},
    {0x9F9E, state<&SunGlow::fade>},
    {0x9FC0, state<&SunFlare::appear>},
    {0x9FF2, state<&SunFlare::charge>},
    {0xA022, state<&SunFlare::burst>},
    {0xA04C, state<&SunFlare::hold>},
    {0xA055, [](uint16_t record) { SunArm(record).appear(0); }},
    {0xA070, [](uint16_t record) { SunArm(record).appear(1); }},
    {0xA089, [](uint16_t record) { SunArm(record).appear(2); }},
    {0xA0A2, [](uint16_t record) { SunArm(record).appear(3); }},
    {0xA0BB, [](uint16_t record) { SunArm(record).appear(4); }},
    {0xA0D4, [](uint16_t record) { SunArm(record).appear(5); }},
    {0xA10B, state<&SunArm::sway>},
    {0xA1A2, [](uint16_t record) { SunHand(record).appear(SunSide::Right); }},
    {0xA1C2, [](uint16_t record) { SunHand(record).appear(SunSide::Left); }},
    {0xA203, state<&SunHand::strike>},
    {0xA43C, BossEngine::remove},
    {0xA90B, state<&Explosion::start>},
    {0xA920, state<&Explosion::follow>},
    {0xA92E, state<&Explosion::burst>},
    {0xA9BE, state<&ExplosionSpark::appear>},
    {0xA9E3, state<&ExplosionSpark::burn>},
    {0xA9EE, [](uint16_t record) { set_up<BombDropper>(record, 0); }},
    {0xAB9C, state<&BombDropper::intro>},
    {0xABC4, state<&BombDropper::travel>},
    {0xAC45, state<&BombDropper::drop>},
    {0xAE84, state<&BombDropper::hurt>},
    {0xAF1D, state<&BombDropper::dying>},
    {0xAF89, state<&BombDropper::fading>},
    {0xAFA3, flash<&DeathFlash::appear, kDropperFlashLook>},
    {0xAFD6, flash<&DeathFlash::first, kDropperFlashLook>},
    {0xB003, flash<&DeathFlash::second, kDropperFlashLook>},
    {0xB034, state<&DroppedBomb::launch>},
    {0xB078, state<&DroppedBomb::rise>},
    {0xB0A9, state<&DroppedBomb::climb>},
    {0xB0D5, state<&DroppedBomb::wait>},
    {0xB189, state<&DroppedBomb::fall>},
    {0xB286, state<&LaunchPuff::appear>},
    {0xB2B1, state<&LaunchPuff::burn>},
    {0xB2BC, state<&DropMarker::appear>},
    {0xB2F1, state<&DropMarker::blink>},
    {0xB30B, state<&DropperFace::appear>},
    {0xB336, state<&DropperFace::follow>},
    {0xB33F, [](uint16_t record) { set_up<Bouncer>(record, 0); }},
    {0xB4E9, state<&Bouncer::descend>},
    {0xB549, state<&Bouncer::bounce>},
    {0xB6A4, state<&Bouncer::let_out_seeker>},
    {0xB6EF, state<&Bouncer::let_out_ring>},
    {0xB76D, state<&Bouncer::hold>},
    {0xB7E9, state<&Bouncer::chase>},
    {0xB940, state<&Bouncer::hurt>},
    {0xBA1C, state<&Bouncer::dying>},
    {0xBA83, state<&Bouncer::fading>},
    {0xBA9D, flash<&DeathFlash::appear, kBouncerFlashLook>},
    {0xBAD0, flash<&DeathFlash::first, kBouncerFlashLook>},
    {0xBAFD, flash<&DeathFlash::second, kBouncerFlashLook>},
    {0xBB15, state<&BouncerSeeker::appear>},
    {0xBB56, state<&BouncerSeeker::seek>},
    {0xBC03, state<&BouncerSeeker::burst>},
    {0xBC29, state<&BouncerShot::appear>},
    {0xBC5C, state<&BouncerShot::fly>},
    {0xBCB6, state<&BouncerEye::appear>},
    {0xBCEC, state<&BouncerEye::open>},
    {0xBD41, state<&BouncerEye::watch>},
    {0xBE05, [](uint16_t record) { set_up<RobotArena>(record, 0); }},
    {0xBFCF, state<&RobotArena::idle>},
    {0xBFD0, state<&Robot::arrive>},
    {0xC019, state<&Robot::enter_arena>},
    {0xC050, state<&Robot::walk>},
    {0xC38B, state<&Robot::dying>},
    {0xC3F5, state<&Robot::fading>},
    {0xC40F, flash<&DeathFlash::appear, kRobotFlashLook>},
    {0xC43A, flash<&DeathFlash::first, kRobotFlashLook>},
    {0xC467, flash<&DeathFlash::second, kRobotFlashLook>},
    {0xC554, state<&RobotBomb::arm>},
    {0xC596, state<&RobotBomb::fuse>},
    {0xC63D, [](uint16_t record) { set_up<FinalBoss>(record, 0); }},
    {0xC884, state<&FinalBoss::appear>},
    {0xC8D6, state<&FinalBoss::patrol>},
    {0xCAC4, state<&FinalBoss::slam>},
    {0xCB56, state<&FinalBoss::volley>},
    {0xCC4B, state<&FinalBoss::collapse_scene>},
    {0xCEEA, state<&FinalBoss::pose>},
    {0xCF14, state<&FinalBoss::brighten>},
    {0xCF52, state<&FinalBoss::hold>},
    {0xCF82, state<&FinalBoss::descend>},
    {0xCFB6, state<&FinalBoss::burst>},
    {0xD03A, state<&FinalBoss::vanish_form1>},
    {0xD0B8, state<&FinalBoss::reform>},
    {0xD139, state<&FinalBoss::fly>},
    {0xD2E7, state<&FinalBoss::hurt>},
    {0xD382, state<&FinalBoss::dying>},
    {0xD3DD, state<&FinalBoss::silence>},
    {0xD416, state<&FinalBoss::escape>},
    {0xD59A, state<&FinalBoss::over>},
    {0xD5A3, state<&FinalBossArm::appear>},
    {0xD5CE, state<&FinalBossArm::hang>},
    {0xD5FC, state<&FinalBossArm::drop>},
    {0xD647, state<&FinalBossArm::hold>},
    {0xD6CA, state<&FinalBossArm::lift>},
    {0xD733, state<&FinalBossArm::sink>},
    {0xD770, state<&FinalBossArm::fall>},
    {0xD7A4, state<&FinalBossArm::gone>},
    {0xD7C6, state<&FinalBall::drop>},
    {0xD813, state<&FinalBall::blink>},
    {0xD849, state<&FinalBall::hand_over>},
    {0xDA58, state<&FinalBall::take_over>},
    {0xDAA8, state<&FinalBall::roll_on>},
    {0xDCF6, state<&FinalBossHead::appear>},
    {0xDD21, state<&FinalBossHead::watch>},
    {0xDD70, state<&FinalBossHead::fallen>},
    {0xDDA6, state<&FinalBossHead::rise>},
    {0xDDE2, state<&FinalBossHead::rest>},
    {0xDE13, state<&FinalBossHead::flash>},
    {0xDE67, state<&FinalBossHead::fade>},
    {0xDE83, state<&FinalBossBeam::appear>},
    {0xDEBD, state<&FinalBossBeam::fall>},
    {0xEB8E, idle},
};

struct Setup {
    uint16_t code;
    void (*go_on)(uint16_t record, unsigned block);
};
constexpr Setup kSetups[] = {
    {0x97F0, set_up<SunBoss>},
    {0xA9EE, set_up<BombDropper>},
    {0xB33F, set_up<Bouncer>},
    {0xBE05, set_up<RobotArena>},
    {0xC63D, set_up<FinalBoss>},
};

}  // namespace

void run(uint16_t code, uint16_t record) {
    const State *at = std::lower_bound(std::begin(kStates), std::end(kStates), code, [](const State &s, uint16_t c) { return s.code < c; });
    assert(at != std::end(kStates) && at->code == code);
    at->run(record);
}

void set_up(uint16_t record, unsigned block) {
    const uint16_t code = BossEngine::state_of(record);
    for (const Setup &s : kSetups)
        if (s.code == code) return s.go_on(record, block);
    assert(false);
}

}  // namespace boss_states
