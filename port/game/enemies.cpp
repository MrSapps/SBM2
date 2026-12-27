// The entry points of the rest of the game: the frame of every live object (C1:52C5), the dispatch to
// the routine of a type (C1:61E8), and the contact between enemies and players (C1:5518, 558E).
#include "enemies.hpp"
#include "player.hpp"

#include "boss_engine.hpp"
#include "enemy_blaster.hpp"
#include "enemy_block.hpp"
#include "enemy_charger.hpp"
#include "enemy_lunger.hpp"
#include "enemy_chasers.hpp"
#include "enemy_dasher.hpp"
#include "enemy_exit.hpp"
#include "enemy_fields.hpp"
#include "enemies_carried.hpp"
#include "enemies_gadgets.hpp"
#include "enemies_hunters.hpp"
#include "enemies_world3.hpp"
#include "enemy_jump_pad.hpp"
#include "enemy_mini_boss.hpp"
#include "enemy_puller.hpp"
#include "object_kinds.hpp"
#include "object_list.hpp"
#include "rom.hpp"
#include "tiles.hpp"
#include "shared_constants.hpp"
#include "wram.hpp"
#include "data.hpp"

namespace enemy {
namespace {

constexpr uint16_t kFirstEnemyEntry = 4;      // the first entries of the object lists are the players
constexpr uint16_t kHiddenOrFlashing = 0x0060;
constexpr uint16_t kDormantFlag = 0x8000;     // Flags: off screen, asleep
constexpr uint16_t kIsEnemy = 0x0080;         // Kind: bit 7 set = an enemy type
constexpr uint16_t kIsGadget = 0x0040;        // Kind: ... and bit 6 set = a gadget that never hurts
constexpr uint8_t kHarmlessBit = 0x80;
constexpr uint16_t kRiderArmed = 0x0100;      // the Rider's +$D0 bit 8: it can hurt
constexpr uint16_t kHeartsEndless = 0x80;
constexpr uint8_t kPlayerFlashTime = 0xC0;
constexpr uint16_t kDyingAnim = 0x0002;       // AnimFlags: dying
constexpr uint8_t kFullBrightness = 0x0F;
constexpr uint8_t kWorld5Brightness = 0x07;   // world 5's enemies act from here on
constexpr uint16_t kWorld5 = 0x50;
constexpr uint16_t kWorldMask = 0xF0;
constexpr uint16_t kFrozenStageMask = 0x0F;
constexpr uint16_t kFrozenStage = 6;          // the stage code's low nibble in stage x-7
constexpr uint16_t kTypeMask = 0x3F;
using R = Routine;
// By the low six bits of the type.
constexpr Routine kRoutines[] = {
    R::Exit, R::Charger, R::HurtChaser, R::Generic, R::Generic, R::XRayChaser, R::Dasher, R::BlockLayer,
    R::QuickBlaster, R::Blaster, R::EvenSwitchChaser, R::Lurker, R::Puller, R::Generic, R::BlockPasser,
    R::Generic, R::Shooter, R::Igniter, R::Lunger, R::QuickeningChaser, R::Generic, R::BombEater, R::ExtraLife,
    R::OddSwitchChaser, R::Teleporter, R::Rider, R::Cart, R::Cart, R::Shuttle, R::TrackBlock, R::LiftOff,
    R::Furnace, R::JumpPad, R::JumpPad, R::PushBlock, R::SpatBomb, R::Lifter, R::Juggler, R::Lifter, R::Juggler,
    R::Juggler, R::PulledBomb, R::SunSpawner, R::DropperSpawner, R::BouncerSpawner, R::RobotSpawner,
    R::FinalSpawner, R::KickedBomb, R::WalkingBomb, R::ThrownBomb, R::Shot,
};
// The list of the types that never hurt on contact ($FFFF-ended, C5:D850).
uint16_t never_hurts_type(uint16_t position) { return wram::rom16(data::at(data::Name::EnemyNeverHurts) + position); }

}  // namespace

bool Enemy::never_hurts() const {
    uint16_t type = r_->kind & 0x7F;
    for (uint16_t position = 0;; position += 2) {
        uint16_t entry = never_hurts_type(position);
        if ((entry & 0x8000) || entry == type) return entry == type;
    }
}

bool Enemy::hurts_on(uint16_t cell) const {
    if (r_->flags & kHiddenOrFlashing) return false;
    if (never_hurts()) return false;
    uint16_t kind = r_->kind;
    if (kind == uint16_t(EnemyType::Rider)) {
        if (!(r_->rider_state & kRiderArmed)) return false;            // not armed yet
    } else if (kind == uint16_t(EnemyType::Teleporter) || kind == uint16_t(EnemyType::Shooter)) {
        if (r_->mount_state & mount::Turned) return false;            // a mount now
    }
    if (!(kind & kIsEnemy) || (kind & kIsGadget)) return false;
    if (r_->burst_sound & kHarmlessBit) return false;
    if (r_->flags & kDormantFlag) return false;
    if (r_->cell != cell) return false;
    return !(r_->animation_flags & kDyingAnim);
}

std::optional<Enemy> Enemy::on_cell(uint16_t cell) {
    for (const Object &o : object_list::all()) {
        const Enemy e(o.ptr());
        if (e.hurts_on(cell)) return e;
    }
    return std::nullopt;
}

void Enemy::touch_player(const player::Player &p) {
    using namespace player;
    uint16_t mode = p->mode;
    if ((mode & mode::Absent) || (p->state & state::Offstage) || (mode & mode::Untouchable) ||
        (p->flags & flag::Flashing))
        return;
    g_state->player.hazard = 0;
    if (!on_cell(p->cell)) return;
    if (p->mount & 0x8000) {                       // the player rode something: the ride ends
        p.lose_mount();
        return;
    }
    uint8_t hearts = p->kit.hearts;
    if (hearts == 0) {
        p.die();
        return;
    }
    if (hearts < kHeartsEndless) p->kit.hearts = uint8_t(hearts - 1);
    p->flags = p->flags | flag::Flashing;
    p->flash_time = kPlayerFlashTime;
}

bool Enemy::awake_screen() {
    uint8_t brightness = g_state->frame.brightness & kFullBrightness;
    if ((g_state->stage.number & kWorldMask) == kWorld5) return brightness >= kWorld5Brightness;
    return brightness == kFullBrightness;
}

Routine Enemy::routine() const { return kRoutines[r_->kind & kTypeMask]; }

void Enemy::dispatch() const {
    if (!awake_screen()) return;
    g_state->enemies.dispatch_guard = g_state->enemies.dispatch_guard & 0x7FFF;
    run(routine());
}

void Enemy::run(Routine routine) const {
    switch (routine) {
    case Routine::Generic: update_generic(); break;
    case Routine::XRayChaser: XRayChaser(ptr()).update(); break;
    case Routine::HurtChaser: HurtChaser(ptr()).update(); break;
    case Routine::QuickBlaster: Blaster(ptr(), BlastKind::Plain).update(); break;
    case Routine::Blaster: Blaster(ptr(), BlastKind::Piercing).update(); break;
    case Routine::QuickeningChaser: QuickeningChaser(ptr()).update(); break;
    case Routine::Puller: Puller(ptr()).update(); break;
    case Routine::EvenSwitchChaser: SwitchChaser(ptr(), SwitchParity::Even).update(); break;
    case Routine::OddSwitchChaser: SwitchChaser(ptr(), SwitchParity::Odd).update(); break;
    case Routine::Dasher: Dasher(ptr()).update(); break;
    case Routine::Lurker: Lurker(ptr()).update(); break;
    case Routine::BlockLayer: BlockLayer(ptr()).update(); break;
    case Routine::BlockPasser: BlockPasser(ptr()).update(); break;
    case Routine::JumpPad: JumpPad(ptr()).update(); break;
    case Routine::Lunger: Lunger(ptr()).update(); break;
    case Routine::Charger: Charger(ptr()).update(); break;
    case Routine::Exit: Exit(ptr()).update(); break;
    case Routine::Shot: Shot(ptr()).update(); break;
    case Routine::Lifter: MiniBoss(ptr(), MiniBossKind::Lifter).update(); break;
    case Routine::Juggler: MiniBoss(ptr(), MiniBossKind::Juggler).update(); break;
    case Routine::ExtraLife: Hunter(ptr()).update_extra_life(); break;
    case Routine::BombEater: Hunter(ptr()).update_bomb_eater(); break;
    case Routine::Igniter: Hunter(ptr()).update_igniter(); break;
    case Routine::Shooter: World3Enemy(ptr()).update_shooter(); break;
    case Routine::Teleporter: World3Enemy(ptr()).update_teleporter(); break;
    case Routine::Rider: World3Enemy(ptr()).update_rider(); break;
    case Routine::Cart: Machine(ptr()).update_cart(); break;
    case Routine::Shuttle: Machine(ptr()).update_shuttle(); break;
    case Routine::TrackBlock: Machine(ptr()).update_track_block(); break;
    case Routine::LiftOff: Machine(ptr()).update_lift_off(); break;
    case Routine::Furnace: Machine(ptr()).update_furnace(); break;
    case Routine::PushBlock: Machine(ptr()).update_push_block(); break;
    case Routine::SpatBomb: Machine(ptr()).update_spat_bomb(); break;
    case Routine::PulledBomb: MovingBomb(ptr()).update_pulled_bomb(); break;
    case Routine::KickedBomb: MovingBomb(ptr()).update_kicked_bomb(); break;
    case Routine::WalkingBomb: MovingBomb(ptr()).update_walking_bomb(); break;
    case Routine::ThrownBomb: MovingBomb(ptr()).update_thrown_bomb(); break;
    case Routine::SunSpawner: BossEngine::start(BossEngine::Kind::Sun); break;
    case Routine::DropperSpawner: BossEngine::start(BossEngine::Kind::Dropper); break;
    case Routine::BouncerSpawner: BossEngine::start(BossEngine::Kind::Bouncer); break;
    case Routine::RobotSpawner: BossEngine::start(BossEngine::Kind::Robot); break;
    case Routine::FinalSpawner: BossEngine::start(BossEngine::Kind::Final); break;
    }
}

void update_objects() {
    object_list::update_exit_blocked();
    for (const Object &o : object_list::from(kFirstEnemyEntry)) {
        const Enemy e(o.ptr());
        bool frozen = (g_state->stage.number & kFrozenStageMask) == kFrozenStage &&
                      !(g_state->stage.progress & 0x8000);
        if (!frozen) {
            if (!(e->kind & kIsEnemy)) {
                object_kinds::update_in_stage(e);
                continue;
            }
            if (e->flags & kDormantFlag) continue;
            e.dispatch();
            e.note_cells();
        }
        e.restart_own_animation();
        e.wrap();
        e.animate_own();
    }
}

}  // namespace enemy
