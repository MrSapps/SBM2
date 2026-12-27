// A frame of a player (player.hpp): what holds it up, its motion, the time running out, the walls.
//
// Replaces C0:A474, A6FD, A7FA, A834 and C1:5489.
#include "bombs.hpp"
#include "enemies.hpp"
#include "field_items.hpp"
#include "objects.hpp"
#include "player.hpp"
#include "wram.hpp"
#include "tiles.hpp"
#include "shared_constants.hpp"

namespace player {
namespace {

constexpr uint16_t kStunned = 0x0001, kLifts = 0x0002, kLifted = 0x0004, kDead = 0x0800;   // Status
constexpr uint16_t kStatusAfterStun = 0xFF7A;     // what is left of it when the player gets up
constexpr uint16_t kKeepsMotion = 0x0080;         // Mode: stunned or not, it keeps going
constexpr uint16_t kParked = 0x0800;              // Mount: dead and put aside
constexpr uint16_t kParkedX = 0, kParkedY = 0xF0, kGoneX = 0x1FF;
constexpr uint16_t kTurnBits = 0x3000, kTurnMask = 0x3FFF;   // Ctrl: the animation starts anew
constexpr uint16_t kKindGroup = 0xFF00, kHelperGroup = 0x0400;   // Kind: 0 for the players themselves

// The players the game plays itself.
constexpr uint16_t kComputer = 0x0001;            // Flags
constexpr uint16_t kPlanMade = 0x8000;

bool in_battle() { return g_state->mode.flags & game_mode::Battle; }

// A player in its frame: the steps only this file needs.
class InFrame : public Player {
public:
    explicit InFrame(const Player &p) : Player(p) {}
    void park() const;
    void get_up() const;
    void check_time() const;
};
}  // namespace

// C0:A7FA  When it has finished dying it is put aside. In a battle its things go back onto the field.
void InFrame::park() const {
    if (r_->timer != kAnimationOver || (r_->mount & kParked)) return;
    r_->mount |= kParked;
    r_->x = kParkedX;
    r_->y = kParkedY;
    r_->cell = 0;
    if (in_battle()) field_items::give_back(*this);
}

// C0:A834  At the end of the stunned animation it gets up.
void InFrame::get_up() const {
    if (r_->timer != kAnimationOver) return;
    if (r_->pad & heading::Any) {
        apply_input();
    } else {
        Object(ptr()).stop_x();
        Object(ptr()).stop_y();
    }
    r_->animation_set = r_->facing;
    r_->animation = r_->animation_frame;
    const uint16_t status = r_->status & kStatusAfterStun;
    r_->status = status & kLifts ? status | kLifted : status;
    r_->control = (r_->control | kTurnBits) & kTurnMask;
    if (!(r_->flags & kComputer)) return;
    r_->pad = (r_->pad & ~heading::Any) | direction_in_mind();
    r_->plan &= uint16_t(~kPlanMade);
}

// C0:A6FD  The time is up: the players die, a rider together with its mount.
void InFrame::check_time() const {
    if (g_state->clock.runs) return;
    if (const uint16_t group = r_->kind & kKindGroup) {
        if (group != kHelperGroup) return;
        r_->state = 0;
        r_->x = kGoneX;
        r_->y = kParkedY;
    } else if (rides()) {
        lose_mount();
    }
    die();
}

// C0:A474 (a battle), C1:5489 (a stage: enemies touch it, and it goes along when the stage scrolls)
void Player::update(Arena arena) const {
    const InFrame self(*this);
    const Object o(ptr());
    const bool stage = arena == Arena::Stage;
    if (!stage && !(r_->state & state::Live)) return;
    if (r_->state & state::Dying) { self.park(); return; }
    if (!(r_->status & kStunned)) {
        hit_check();
        if (stage) enemy::Enemy::touch_player(*this);
        update_motion();
    } else if (!stage && (r_->mode & kKeepsMotion)) {
        hit_check();
        save_motion();
    } else if (!(r_->status & kDead)) {
        self.get_up();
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
    self.check_time();
    o.update_cell();
    if ((r_->kind & kKindGroup) || (r_->status & kDead)) return;
    mind_the_walls();
    pick_up_item();
}

}  // namespace player
