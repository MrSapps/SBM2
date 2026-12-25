// What the floor of a stage does to the player on it (player.hpp).
//
// Replaces C1:4031 with the routines of its table (C1:408C, 40B9, 4153, 41A8), C0:53DD-55E0 (belts) and
// C0:6376-654A (the belts of world 3).
#include "blocks.hpp"
#include "dead_scratch.h"
#include "objects.hpp"
#include "player.hpp"
#include "wram.hpp"
#include "sound.hpp"
#include "stage_world.hpp"
#include "thrown.hpp"
#include "tiles.hpp"

namespace player {
namespace {

namespace addr = wram::addr;

// The kinds of cells (tile & TypeMask).
constexpr uint16_t kCrumbles = 0x25, kTrap = 0x0B, kTrapB = 0x23, kSpring = 0x0C;
constexpr uint16_t kBeltRight = 0x17, kBeltLeft = 0x18, kBeltUp = 0x19, kBeltDown = 0x1A;

constexpr uint16_t kStunned = 0x0001, kCarriesBomb = 0x0002;   // Status
constexpr uint16_t kRides = 0x8000;               // Mount
constexpr uint32_t kListTag = 0x1C;

// A belt's pull (the fields a riding bomb has too).
constexpr uint16_t kPullX = 0x20, kPullXFrac = 0x22, kPullY = 0x30, kPullYFrac = 0x32;
constexpr uint16_t kBeltFast = 0x0001, kBeltReversed = 0x0002;  // ConveyorMode
constexpr uint16_t kSlowPullFrac = 0x8FFF, kFastPull = 2, kFastPullFrac = 0x4FFF;

constexpr uint16_t kOpenTrap = 0x63, kPlainFloorPicture = 0x1808;
constexpr uint8_t kTrapFrames = 0xC0, kEndlessHearts = 0x80;
constexpr uint16_t kShownDirection = 0x6C;        // the pad bits its animation was chosen by

// The exit.
constexpr uint16_t kLeaving = 0x4000;             // Mode: it is in the exit
constexpr uint32_t kTolerance = 0x52;             // (also the step of the last kick, which others read)
constexpr uint16_t kExitTolerance = 4, kExitAnim = 4, kExitStatus = 0x0801, kExitSprite = 0x12;
constexpr uint16_t kTurnBits = 0x3000, kTurnMask = 0x3FFF, kAnimationOver = 0x0FFF;
constexpr uint32_t kLeavingFrames = 0x7E5E5C, kStageOver = 0x7E5E20, kPauseLock = 0x7E5E3A;
constexpr uint16_t kFramesToLeave = 0x100, kIsOver = 0x8000, kLocked = 0xFFFF;
constexpr uint16_t kFirstBossStage = 6;           // of a world: from here on the tune comes in a pack of its own
constexpr uint32_t kBossClearedPack = 0xC3A273;

constexpr uint16_t kKicks = 0xFF;                 // byte
constexpr uint16_t kFirstNonPlayer = 0x8400, kListEnd = 0xFFFF;

uint16_t opposite(uint16_t to) {
    switch (to) {
    case heading::Right: return heading::Left;
    case heading::Left:  return heading::Right;
    case heading::Down:  return heading::Up;
    default:             return heading::Down;
    }
}

// `visit` each bomb that rides a belt until it says true; whether one did.
template <class Visit>
bool any_belt_rider(Visit visit) {
    for (uint32_t i = addr::ObjectList; wram::u16(i) != kListEnd; i += 2) {
        const thrown::Thrown o{Object(wram::u16(i))};
        if (o.ptr() >= kFirstNonPlayer && o.rides_belt() && visit(o)) return true;
    }
    return false;
}


// A player on what a stage does to it: the steps only this file needs.
class OnStageFloor : public Player {
public:
    explicit OnStageFloor(const Player &p) : Player(p) {}
    void stand_still_on_belt() const;
    void spring_trap() const;
    bool survives_trap() const;
    void enter_exit() const;
    void kick_belt_riders() const;
};
}  // namespace

void Player::feel_floor() const {
    const OnStageFloor self(*this);
    const uint16_t cell = u16(off::Cell), type = wram::tile(cell) & tile::TypeMask;
    if (u16(off::Mount) & kRides) {               // (its mount feels nothing)
        if (type == tile_type::ExitOpen) self.enter_exit();
        return;
    }
    switch (type) {
    case kCrumbles:           stage_world::step_on_crumbling_floor(cell); break;
    case kTrap: case kTrapB:  self.spring_trap(); break;
    case tile_type::ExitOpen: self.enter_exit(); break;
    case kBeltRight:          be_pulled(heading::Right); break;
    case kBeltLeft:           be_pulled(heading::Left); break;
    case kBeltUp:             be_pulled(heading::Up); break;
    case kBeltDown:           be_pulled(heading::Down); break;
    case kSpring:             stand_on_spring(); break;
    default: break;
    }
}

// C0:654A
void OnStageFloor::stand_still_on_belt() const {
    for (uint16_t f : {kPullX, kPullXFrac, kPullY, kPullYFrac, off::Wanted}) u16(f) = 0;
}

// C0:53DD, 545F, 54DF, 555F
void Player::be_pulled(uint16_t to) const {
    const OnStageFloor self(*this);
    if (u16(off::State) & state::Dying) return;
    self.stand_still_on_belt();
    const uint16_t belts = wram::u16(addr::ConveyorMode);
    const bool along_x = to == heading::Right || to == heading::Left, fast = belts & kBeltFast;
    u16(along_x ? kPullX : kPullY) = fast ? kFastPull : 0;
    u16(along_x ? kPullXFrac : kPullYFrac) = fast ? kFastPullFrac : kSlowPullFrac;
    u16(off::Wanted) = belts & kBeltReversed ? opposite(to) : to;
}

// C1:40B9  The trap opens under it, and it is hurt.
void OnStageFloor::spring_trap() const {
    if (u16(off::Status) & kStunned) return;
    const uint16_t cell = u16(off::Cell), gfx = u16(off::Pos);
    wram::tile_gfx_saved(gfx) = kPlainFloorPicture;
    if (wram::tile(cell) == kOpenTrap) stage_world::trap_has_sprung(cell);
    wram::cell_item(cell) = tile::Empty;
    blocks::DissolvingBlock::start_trap(cell, gfx, u16(kShownDirection), number());
    if (survives_trap()) return;
    // (A bomb it carries flies off twice: once here, once as it dies.)
    if (u16(off::Status) & kCarriesBomb) thrown::Thrown::scatter_from(Object(ptr()), wram::u16(kListTag));
    die();
}

// C1:4153
bool OnStageFloor::survives_trap() const {
    if ((u16(off::Mode) & mode::Absent) || (u16(off::State) & state::Offstage)) return true;
    if (u16(off::Flags) & flag::Flashing) return true;
    const uint8_t hearts = u8(off::Hearts);
    if (!hearts) return false;
    if (hearts < kEndlessHearts) u8(off::Hearts) = uint8_t(hearts - 1);
    u16(off::Flags) |= flag::Flashing;
    u8(off::FlashTimer) = kTrapFrames;
    return true;
}

// C1:41A8  Once the exit is open and it stands in the middle of it, the stage is over.
void OnStageFloor::enter_exit() const {
    if (u16(off::Mode) & (mode::Absent | kLeaving)) return;
    if (u16(off::Status) & kStunned) return;
    wram::u16(kTolerance) = kExitTolerance;
    const Object o(ptr());
    if (!o.near_cell_centre(kExitTolerance)) return;
    if (wram::u16(addr::Exit_Blocked) & 0x8000) return;
    if (!(wram::u16(addr::Exit_PanelState) & 0x8000)) return;

    u16(off::Mode) |= mode::Absent | kLeaving;
    wram::u16(kLeavingFrames) = kFramesToLeave;
    o.stop_y();
    o.stop_x();
    o.clear_fractions();
    if (!(u16(off::Mount) & kRides)) {
        u16(off::Anim) = kExitAnim;
        u16(off::Status) = kExitStatus;
        u16(off::Sprite) = kExitSprite;
        u16(off::Ctrl) = (u16(off::Ctrl) | kTurnBits) & kTurnMask;
        u16(Object::Timer) = kAnimationOver;
    }
    wram::u16(kStageOver) = kIsOver;
    if ((wram::u16(addr::CurrentStage) & 0x0F) >= kFirstBossStage) sound::upload_music_pack(kBossClearedPack);
    sound::play(sound::Effect::StageCleared);
    wram::u16(addr::PlayerCutsceneLock) = kLocked;
    wram::u16(kPauseLock) = kLocked;
}

// ---------------------------------------------------------------------------------------------
// World 3

// C0:6398  A bomb on the belt right ahead rolls off that way, if the cell behind it is free.
void OnStageFloor::kick_belt_riders() const {
    constexpr uint8_t kKickCount = 0x0F;
    if (ptr() >= kFirstNonPlayer || (u16(off::State) & state::Dying)) return;
    if (!(u8(kKicks) & kKickCount)) return;
    any_belt_rider([this](const thrown::Thrown &bomb) {
        const uint16_t to = Object(ptr()).heading(), across = to & (heading::Right | heading::Left);
        uint16_t direction, step;
        switch (across ? across : to) {
        case heading::Right: direction = thrown::Right, step = 2; break;
        case heading::Left:  direction = thrown::Left, step = uint16_t(-2); break;
        case heading::Down:  direction = thrown::Down, step = 0x80; break;
        case heading::Up:    direction = thrown::Up, step = uint16_t(-0x80); break;
        default: return false;
        }
        const uint16_t ahead = uint16_t(u16(off::Cell) + step), behind = uint16_t(ahead + step);
        if (bomb.u16(Object::Cell) != ahead || (wram::tile(behind) & (tile::Solid | tile::Occupied))) return false;
        const auto is_behind = [behind](const thrown::Thrown &o) { return o.u16(Object::Cell) == behind; };
        if (!any_belt_rider(is_behind)) bomb.roll_off_belt(ahead, direction);
        return false;                             // (on to the next one)
    });
}

void Player::mind_the_belts() const {
    const OnStageFloor self(*this);
    constexpr uint16_t kBeltEndA = 0x0410, kBeltEndB = 0x0510, kAtBeltsEnd = 0x0100;   // two cells of the battle arena; Mode
    const uint8_t tile = u8(off::Tile);
    if (tile < cell_item::BeltFirst || tile >= cell_item::BeltEnd) self.stand_still_on_belt();
    self.kick_belt_riders();
    const uint16_t cell = u16(off::Cell);
    if (cell != kBeltEndA && cell != kBeltEndB) u16(off::Mode) &= uint16_t(~kAtBeltsEnd);
}

}  // namespace player

// C0:6376 with the player in [$6A] (the battle stages reach it through a table)
extern "C" void Player_MindTheBelts(void) {
    player::Player(wram::u16(0x6A)).mind_the_belts();
    dead_scratch_poison(DEAD_STAGE_WORLD);
    SetM8(0);
    Ret_RTL();
}
