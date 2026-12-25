// A frame of a player (player.hpp): what holds it up, its motion, the time running out, the walls.
//
// Replaces C0:A474, A6FD, A7FA, A834, 5F25 (for a player) and C1:5489.
#include "bridge.hpp"
#include "dead_scratch.h"
#include "enemies.hpp"
#include "objects.hpp"
#include "player.hpp"
#include "rom.hpp"
#include "tiles.hpp"

namespace player {
namespace {

namespace addr = wram::addr;

constexpr uint16_t kStunned = 0x0001, kLifts = 0x0002, kLifted = 0x0004, kDead = 0x0800;   // Status
constexpr uint16_t kStatusAfterStun = 0xFF7A;     // what is left of it when the player gets up
constexpr uint16_t kKeepsMotion = 0x0080;         // Mode: stunned or not, it keeps going
constexpr uint16_t kAnimationOver = 0x0FFF;
constexpr uint16_t kParked = 0x0800;              // Mount: dead and put aside
constexpr uint16_t kParkedX = 0, kParkedY = 0xF0, kGoneX = 0x1FF;
constexpr uint16_t kTurnBits = 0x3000, kTurnMask = 0x3FFF;   // Ctrl: the animation starts anew
constexpr uint16_t kKindGroup = 0xFF00, kHelperGroup = 0x0400;   // Kind: 0 for the players themselves

// The players the game plays itself.
constexpr uint16_t kComputer = 0x0001;            // Flags
constexpr uint16_t kLastTurns = 0x9A;             // the directions it had in mind
constexpr uint16_t kPlan = 0xBE, kPlanMade = 0x8000;
constexpr uint16_t kStageAtRandom = 3;
constexpr uint32_t kFrameRandom = 0x0400;

// C0:5F25  Where a computer player goes when it gets up.
uint16_t new_direction(const Player &p) {
    const uint16_t in_mind = p.u16(kLastTurns) & heading::Any;
    if (in_mind && wram::u16(addr::CurrentStage) != kStageAtRandom) return in_mind;
    return rom::random_direction(wram::u16(kFrameRandom) & 3);
}

bool in_battle() { return wram::u16(addr::GameModeFlags) & game_mode::Battle; }

}  // namespace

// C0:A7FA  When it has finished dying it is put aside. In a battle its things go back onto the field.
void Player::park() const {
    if (u16(Object::Timer) != kAnimationOver || (u16(off::Mount) & kParked)) return;
    u16(off::Mount) |= kParked;
    u16(Object::X) = kParkedX;
    u16(Object::Y) = kParkedY;
    u16(off::Cell) = 0;
    if (in_battle()) bridge::give_back_items(ptr());
}

// C0:A834  At the end of the stunned animation it gets up.
void Player::get_up() const {
    if (u16(Object::Timer) != kAnimationOver) return;
    if (u16(off::Pad) & heading::Any) {
        apply_input();
    } else {
        Object(ptr()).stop_x();
        Object(ptr()).stop_y();
    }
    u16(off::Sprite) = u16(off::Facing);
    u16(off::Anim) = u16(off::AnimFrame);
    const uint16_t status = u16(off::Status) & kStatusAfterStun;
    u16(off::Status) = status & kLifts ? status | kLifted : status;
    u16(off::Ctrl) = (u16(off::Ctrl) | kTurnBits) & kTurnMask;
    if (!(u16(off::Flags) & kComputer)) return;
    u16(off::Pad) = (u16(off::Pad) & ~heading::Any) | new_direction(*this);
    u16(kPlan) &= uint16_t(~kPlanMade);
}

// C0:A6FD  The time is up: the players die, a rider together with its mount.
void Player::check_time() const {
    if (wram::u16(addr::TimeNotUp)) return;
    if (const uint16_t group = u16(Object::Kind) & kKindGroup) {
        if (group != kHelperGroup) return;
        u16(off::State) = 0;
        u16(Object::X) = kGoneX;
        u16(Object::Y) = kParkedY;
    } else if (rides()) {
        lose_mount();
    }
    die();
}

// C0:A474 (a battle), C1:5489 (a stage: enemies touch it, and it goes along when the stage scrolls)
void Player::update(Arena arena) const {
    const Object o(ptr());
    const bool stage = arena == Arena::Stage;
    if (!stage && !(u16(off::State) & state::Live)) return;
    if (u16(off::State) & state::Dying) { park(); return; }
    if (!(u16(off::Status) & kStunned)) {
        hit_check();
        if (stage) enemy::Enemy::touch_player(*this);
        update_motion();
    } else if (!stage && (u16(off::Mode) & kKeepsMotion)) {
        hit_check();
        save_motion();
    } else if (!(u16(off::Status) & kDead)) {
        get_up();
        if (stage) enemy::Enemy::touch_player(*this);
        hit_check();
        o.flash();
        return;
    }
    o.accelerate();
    o.move();
    if (stage) o.drift();
    o.limit_speed();
    o.flash();
    check_time();
    o.update_cell();
    if ((u16(Object::Kind) & kKindGroup) || (u16(off::Status) & kDead)) return;
    mind_the_walls();
    bridge::pick_up_items(ptr());
}

}  // namespace player

// ---- hook adapters: the object is in [$6A]; the update loops take no registers from them ----

namespace {
void update(player::Arena arena) {
    player::Player(wram::u16(0x6A)).update(arena);
    dead_scratch_poison(DEAD_PLAYER_UPDATE);
    SetM8(0);
    Ret_RTL();
}
}  // namespace

extern "C" void Player_UpdateInBattle(void) { update(player::Arena::Battle); }   // C0:A474
extern "C" void Player_UpdateInStage(void) { update(player::Arena::Stage); }     // C1:5489
