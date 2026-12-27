// The puller 0x8C.
#include "enemy_puller.hpp"
#include "enemy_fields.hpp"
#include "tables.hpp"

namespace enemy {
namespace {

constexpr uint16_t kHeld = 0x8000;
constexpr uint16_t kPullRest = 0x40;
constexpr uint16_t kPullLimit = 0x140;            // ... and at most
constexpr uint16_t kPullRange = 4;
constexpr uint16_t kPullAnim = 0x12;
constexpr Move kHoldBits = Move(0x000F);          // what letting go clears of the move flags
// The player's slide along x (`x_pull` / `x_pull_fraction`) and y (`y_pull` / `y_pull_fraction`): a pull holds the step word of
// its axis at kSlideHold; the pad direction it is pushed in goes to ObjectRecord::pulled_to.
constexpr uint16_t kSlideHold = 0x8FFF;
constexpr uint16_t kPadRight = 0x0100, kPadLeft = 0x0200, kPadDown = 0x0400, kPadUp = 0x0800;

// The pad direction that pulls a player seen `towards` (heading bits) back to the puller.
constexpr uint16_t pull_pad(uint16_t towards) {
    return towards & uint16_t(Heading::Right) ? kPadLeft
         : towards & uint16_t(Heading::Left)  ? kPadRight
         : towards & uint16_t(Heading::Down)  ? kPadUp
                                              : kPadDown;
}

void free_player() {
    g_state->enemies.pull_claim = 0;
    Object player = first_player();
    player->x_pull = 0;
    player->x_pull_fraction = 0;
    player->pulled_to = 0;
    player->y_pull = 0;
    player->y_pull_fraction = 0;
}

}  // namespace

void Puller::update() const {
    flame_and_tick();
    if (pull_tick()) return;
    if (frozen_by_hurt()) return;
    if (chasing()) {
        face_heading(kChaseAnims);
        return chase_update();
    }
    walk_then_chase();
}

bool Puller::pull_tick() const {
    uint16_t count = uint16_t(r_->pull_count + 1);
    r_->pull_count = count;
    if (count < kPullRest) return false;
    if (has(Move::Hurt)) {
        if (has(Move::Pulling) && !has(Move::LetGo)) {
            let_go_of_player();
            set_move_flags(move_flags() | Move::LetGo);
        }
        return false;
    }
    return has(Move::Pulling) ? keep_pulling() : look_to_pull();
}

bool Puller::look_to_pull() const {
    if (first_player()->state & player::state::Dying) return false;
    if (!near_cell_centre(tables::enemy_centre_tolerance(r_->speed))) return false;
    auto sight = look_around(kPullRange);
    if (!sight) return false;
    return claim_player(uint16_t(sight->way));
}

bool Puller::keep_pulling() const {
    if (look_around(kPullRange)) {
        uint16_t frames = uint16_t(r_->pull_frames + 1);
        r_->pull_frames = frames;
        if (frames < kPullLimit) return true;
    }
    stop_pulling();
    return false;
}

bool Puller::claim_player(uint16_t towards) const {
    if ((g_state->enemies.pull_claim & kHeld) && g_state->enemies.pull_owner != ptr()) {
        stop_pulling();
        return false;
    }
    start_pulling(towards);
    return true;
}

void Puller::start_pulling(uint16_t towards) const {
    stop_on_cell_centre();
    g_state->enemies.pull_claim = kHeld;
    g_state->enemies.pull_owner = ptr();
    set_move_flags(move_flags() | Move::Pulling);
    r_->pull_frames = 0;
    pull_player(towards);
    r_->timer = 0;
    r_->animation_flags = r_->animation_flags & ~kRestartAnim;
    r_->action = 0;
    r_->animation_number = kPullAnim;
}

void Puller::pull_player(uint16_t towards) {
    Object player = first_player();
    bool vertical = towards >= uint16_t(Heading::Down);
    player->pulled_to = pull_pad(towards);
    player->x_pull = 0;
    player->x_pull_fraction = vertical ? 0 : kSlideHold;
    player->y_pull = 0;
    player->y_pull_fraction = vertical ? kSlideHold : 0;
}

void Puller::let_go_of_player() const {
    free_player();
    r_->pull_count = 0;
    set_move_flags(move_flags() & ~kHoldBits);
}

void Puller::stop_pulling() const {
    free_player();
    r_->timer = 0;
    r_->animation_flags = 0;
    r_->move = 0;
    r_->chase = 0;
    r_->pull_count = 0;
    r_->action = 0;
    r_->animation_number = kWalkingAnim;
}

}  // namespace enemy
