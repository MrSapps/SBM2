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

namespace enemy {
namespace {

constexpr uint16_t kListEnd = 0xFFFF;
constexpr uint16_t kFirstEnemyEntry = 8;      // the first entries of the object lists are the players
constexpr uint16_t kHiddenOrFlashing = 0x0060;
constexpr uint16_t kDormantFlag = 0x8000;     // Flags: off screen, asleep
constexpr uint16_t kIsEnemy = 0x0080;         // Kind: bit 7 set = an enemy type
constexpr uint16_t kIsGadget = 0x0040;        // Kind: ... and bit 6 set = a gadget that never hurts
constexpr uint16_t kHarmlessByte = 0x41;      // byte: bit 7 = its record says it hurts nobody
constexpr uint8_t kHarmlessBit = 0x80;
constexpr uint16_t kRiderArmed = 0x0100;      // the Rider's +$D0 bit 8: it can hurt
constexpr uint16_t kRiderState = 0xD0;
constexpr uint16_t kHeartsEndless = 0x80;
constexpr uint8_t kPlayerFlashTime = 0xC0;
constexpr uint16_t kDyingAnim = 0x0002;       // AnimFlags: dying
constexpr uint32_t kListTag = 0x1C;           // the place in the list of the object at work; what it starts takes it as its tag
constexpr uint32_t kStageProgress = 0x7E5E40; // stage x-7: bit 15 set once the cutscene lock is over
constexpr uint32_t kDispatchGuard = 0x7E5D82; // bit 15 is cleared before every type routine
constexpr uint32_t kScreenBrightness = 0x30;  // INIDISP shadow
constexpr uint8_t kFullBrightness = 0x0F;
constexpr uint8_t kWorld5Brightness = 0x07;   // world 5's enemies act from here on
constexpr uint16_t kWorld5 = 0x50;
constexpr uint16_t kWorldMask = 0xF0;
constexpr uint16_t kFrozenStageMask = 0x0F;
constexpr uint16_t kFrozenStage = 6;          // the stage code's low nibble in stage x-7
constexpr uint16_t kTypeMask = 0x3F;
constexpr uint32_t kRoutineTable = 0xC1623E;  // 3 bytes a type, indexed by the type's low 6 bits
// The list of the types that never hurt on contact ($FFFF-ended, C5:D850).
uint16_t never_hurts_type(uint16_t position) { return wram::rom16(0xC5D850u + position); }

}  // namespace

bool Enemy::never_hurts() const {
    uint16_t type = u16(Kind) & 0x7F;
    for (uint16_t position = 0;; position += 2) {
        uint16_t entry = never_hurts_type(position);
        if ((entry & 0x8000) || entry == type) return entry == type;
    }
}

bool Enemy::hurts_on(uint16_t cell) const {
    if (u16(Flags) & kHiddenOrFlashing) return false;
    if (never_hurts()) return false;
    uint16_t kind = u16(Kind);
    if (kind == uint16_t(EnemyType::Rider)) {
        if (!(u16(kRiderState) & kRiderArmed)) return false;            // not armed yet
    } else if (kind == uint16_t(EnemyType::Teleporter) || kind == uint16_t(EnemyType::Shooter)) {
        if (u16(field::Mount) & mount::Turned) return false;            // a mount now
    }
    if (!(kind & kIsEnemy) || (kind & kIsGadget)) return false;
    if (u8(kHarmlessByte) & kHarmlessBit) return false;
    if (u16(Flags) & kDormantFlag) return false;
    if (u16(Cell) != cell) return false;
    return !(u16(AnimFlags) & kDyingAnim);
}

std::optional<Enemy> Enemy::on_cell(uint16_t cell) {
    for (uint16_t index = 0;; index += 2) {
        uint16_t p = wram::u16(wram::addr::ObjectList + index);
        if (p == kListEnd) return std::nullopt;
        Enemy e(p);
        if (e.hurts_on(cell)) return e;
    }
}

void Enemy::touch_player(const player::Player &p) {
    using namespace player;
    uint16_t mode = p.u16(off::Mode);
    if ((mode & mode::Absent) || (p.u16(off::State) & state::Offstage) || (mode & mode::Untouchable) ||
        (p.u16(off::Flags) & flag::Flashing))
        return;
    wram::u16(wram::addr::HazardKind) = 0;
    if (!on_cell(p.u16(off::Cell))) return;
    if (p.u16(off::Mount) & 0x8000) {                       // the player rode something: the ride ends
        p.lose_mount();
        return;
    }
    uint8_t hearts = p.u8(off::Hearts);
    if (hearts == 0) {
        p.die();
        return;
    }
    if (hearts < kHeartsEndless) p.u8(off::Hearts) = uint8_t(hearts - 1);
    p.u16(off::Flags) = p.u16(off::Flags) | flag::Flashing;
    p.u8(off::FlashTimer) = kPlayerFlashTime;
}

bool Enemy::awake_screen() {
    uint8_t brightness = wram::u8(kScreenBrightness) & kFullBrightness;
    if ((wram::u16(wram::addr::CurrentStage) & kWorldMask) == kWorld5) return brightness >= kWorld5Brightness;
    return brightness == kFullBrightness;
}

uint32_t Enemy::ai_routine() const { return wram::rom24(kRoutineTable + uint16_t((u16(Kind) & kTypeMask) * 3)); }

void Enemy::dispatch() const {
    if (!awake_screen()) return;
    wram::u16(kDispatchGuard) = wram::u16(kDispatchGuard) & 0x7FFF;
    run(Routine(ai_routine()));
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
    case Routine::SunSpawner: BossEngine::start(BossEngine::Kind::Sun, base()); break;
    case Routine::DropperSpawner: BossEngine::start(BossEngine::Kind::Dropper, base()); break;
    case Routine::BouncerSpawner: BossEngine::start(BossEngine::Kind::Bouncer, base()); break;
    case Routine::RobotSpawner: BossEngine::start(BossEngine::Kind::Robot, base()); break;
    case Routine::FinalSpawner: BossEngine::start(BossEngine::Kind::Final, base()); break;
    }
}

void update_objects() {
    object_list::update_exit_blocked();
    for (uint16_t index = kFirstEnemyEntry;; index += 2) {
        wram::u16(kListTag) = index;
        uint16_t p = wram::u16(wram::addr::ObjectList + index);
        if (p == kListEnd) return;
        Enemy e(p);
        bool frozen = (wram::u16(wram::addr::CurrentStage) & kFrozenStageMask) == kFrozenStage &&
                      !(wram::u16(kStageProgress) & 0x8000);
        if (!frozen) {
            if (!(e.u16(Object::Kind) & kIsEnemy)) {
                object_kinds::update_in_stage(e);
                continue;
            }
            if (e.u16(Object::Flags) & kDormantFlag) continue;
            e.dispatch();
            e.note_cells();
        }
        e.restart_own_animation();
        e.wrap();
        e.animate_own();
    }
}

}  // namespace enemy
