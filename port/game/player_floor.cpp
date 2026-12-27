// What the floor of a stage does to the player on it (player.hpp).
//
// Replaces C1:4031 with the routines of its table (C1:408C, 40B9, 4153, 41A8), C0:53DD-55E0 (belts) and
// C0:6376-654A (the belts of world 3).
#include "blocks.hpp"
#include "object_list.hpp"
#include "objects.hpp"
#include "player.hpp"
#include "wram.hpp"
#include "sound.hpp"
#include "stage_world.hpp"
#include "thrown.hpp"
#include "tiles.hpp"
#include "shared_constants.hpp"
#include "data.hpp"

namespace player {
namespace {

// The kinds of cells (tile & TypeMask).
constexpr uint16_t kCrumbles = 0x25, kTrap = 0x0B, kTrapB = 0x23, kSpring = 0x0C;

constexpr uint16_t kStunned = 0x0001, kCarriesBomb = 0x0002;   // Status
constexpr uint16_t kRides = 0x8000;               // Mount

// A belt's pull (the fields a riding bomb has too).
constexpr uint16_t kBeltFast = 0x0001, kBeltReversed = 0x0002;  // ConveyorMode
constexpr uint16_t kSlowPullFrac = 0x8FFF, kFastPull = 2, kFastPullFrac = 0x4FFF;

constexpr uint16_t kOpenTrap = 0x63, kPlainFloorPicture = 0x1808;
constexpr uint8_t kTrapFrames = 0xC0, kEndlessHearts = 0x80;

// The exit.
constexpr uint16_t kLeaving = 0x4000;             // Mode: it is in the exit
constexpr uint16_t kExitTolerance = 4, kExitAnim = 4, kExitStatus = 0x0801, kExitSprite = 0x12;
constexpr uint16_t kTurnBits = 0x3000, kTurnMask = 0x3FFF;
constexpr uint16_t kFramesToLeave = 0x100, kIsOver = 0x8000, kLocked = 0xFFFF;
constexpr uint16_t kFirstBossStage = 6;           // of a world: from here on the tune comes in a pack of its own
constexpr data::Ref kBossClearedPack = data::Name::BossClearedMusic;
constexpr int kClearedTune = 1;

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
    for (const Object &listed : object_list::all()) {
        const thrown::Thrown o{listed};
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
    const uint16_t cell = r_->cell, type = cells::tile(cell) & tile::TypeMask;
    if (r_->mount & kRides) {               // (its mount feels nothing)
        if (type == tile_type::ExitOpen) self.enter_exit();
        return;
    }
    switch (type) {
    case kCrumbles:           stage_world::step_on_crumbling_floor(cell); break;
    case kTrap: case kTrapB:  self.spring_trap(); break;
    case tile_type::ExitOpen: self.enter_exit(); break;
    case cell_item::BeltRight:          be_pulled(heading::Right); break;
    case cell_item::BeltLeft:           be_pulled(heading::Left); break;
    case cell_item::BeltUp:             be_pulled(heading::Up); break;
    case cell_item::BeltDown:           be_pulled(heading::Down); break;
    case kSpring:             stand_on_spring(); break;
    default: break;
    }
}

// C0:654A
void OnStageFloor::stand_still_on_belt() const {
    r_->x_pull = r_->x_pull_fraction = 0;
    r_->y_pull = r_->y_pull_fraction = 0;
    r_->pulled_to = 0;
}

// C0:53DD, 545F, 54DF, 555F
void Player::be_pulled(uint16_t to) const {
    const OnStageFloor self(*this);
    if (r_->state & state::Dying) return;
    self.stand_still_on_belt();
    const uint16_t belts = g_state->arena.belts;
    const bool along_x = to == heading::Right || to == heading::Left, fast = belts & kBeltFast;
    r_->*(along_x ? &ObjectRecord::x_pull : &ObjectRecord::y_pull) = fast ? kFastPull : 0;
    r_->*(along_x ? &ObjectRecord::x_pull_fraction : &ObjectRecord::y_pull_fraction) = fast ? kFastPullFrac : kSlowPullFrac;
    r_->pulled_to = belts & kBeltReversed ? opposite(to) : to;
}

// C1:40B9  The trap opens under it, and it is hurt.
void OnStageFloor::spring_trap() const {
    if (r_->status & kStunned) return;
    const uint16_t cell = r_->cell, gfx = r_->place;
    cells::first_picture(gfx) = kPlainFloorPicture;
    if (cells::tile(cell) == kOpenTrap) stage_world::trap_has_sprung(cell);
    cells::under(cell) = tile::Empty;
    blocks::DissolvingBlock::start_trap(cell, gfx, r_->shown_direction, number());
    if (survives_trap()) return;
    // (A bomb it carries flies off twice: once here, once as it dies.)
    if (r_->status & kCarriesBomb) thrown::Thrown::scatter_from(Object(ptr()));
    die();
}

// C1:4153
bool OnStageFloor::survives_trap() const {
    if ((r_->mode & mode::Absent) || (r_->state & state::Offstage)) return true;
    if (r_->flags & flag::Flashing) return true;
    const uint8_t hearts = r_->kit.hearts;
    if (!hearts) return false;
    if (hearts < kEndlessHearts) r_->kit.hearts = uint8_t(hearts - 1);
    r_->flags |= flag::Flashing;
    r_->flash_time = kTrapFrames;
    return true;
}

// C1:41A8  Once the exit is open and it stands in the middle of it, the stage is over.
void OnStageFloor::enter_exit() const {
    if (r_->mode & (mode::Absent | kLeaving)) return;
    if (r_->status & kStunned) return;
    g_state->objects.last_step = kExitTolerance;
    const Object o(ptr());
    if (!o.near_cell_centre(kExitTolerance)) return;
    if (g_state->exit.blocked & 0x8000) return;
    if (!(g_state->exit.panels & 0x8000)) return;

    r_->mode |= mode::Absent | kLeaving;
    g_state->stage.leaving_frames = kFramesToLeave;
    o.stop_y();
    o.stop_x();
    o.clear_fractions();
    if (!(r_->mount & kRides)) {
        r_->animation = kExitAnim;
        r_->status = kExitStatus;
        r_->animation_set = kExitSprite;
        r_->control = (r_->control | kTurnBits) & kTurnMask;
        r_->timer = kAnimationOver;
    }
    g_state->stage.over = kIsOver;
    if ((g_state->stage.number & 0x0F) >= kFirstBossStage) sound::load_music(kBossClearedPack);
    sound::play_tune(kClearedTune);
    g_state->player.held = kLocked;
    g_state->pause.locked = kLocked;
}

// ---------------------------------------------------------------------------------------------
// World 3

// C0:6398  A bomb on the belt right ahead rolls off that way, if the cell behind it is free.
void OnStageFloor::kick_belt_riders() const {
    constexpr uint8_t kKickCount = 0x0F;
    if (ptr() >= kFirstNonPlayer || (r_->state & state::Dying)) return;
    if (!(r_->kit.kicks & kKickCount)) return;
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
        const uint16_t ahead = uint16_t(r_->cell + step), behind = uint16_t(ahead + step);
        if (bomb->cell != ahead || (cells::tile(behind) & (tile::Solid | tile::Occupied))) return false;
        const auto is_behind = [behind](const thrown::Thrown &o) { return o->cell == behind; };
        if (!any_belt_rider(is_behind)) bomb.roll_off_belt(ahead, direction);
        return false;                             // (on to the next one)
    });
}

void Player::mind_the_belts() const {
    const OnStageFloor self(*this);
    constexpr uint16_t kBeltEndA = 0x0410, kBeltEndB = 0x0510, kAtBeltsEnd = 0x0100;   // two cells of the battle arena; Mode
    const uint8_t tile = r_->tile;
    if (tile < cell_item::BeltFirst || tile >= cell_item::BeltEnd) self.stand_still_on_belt();
    self.kick_belt_riders();
    const uint16_t cell = r_->cell;
    if (cell != kBeltEndA && cell != kBeltEndB) r_->mode &= uint16_t(~kAtBeltsEnd);
}

}  // namespace player

// C0:6376 with the player in [$6A] (the battle stages reach it through a table)
