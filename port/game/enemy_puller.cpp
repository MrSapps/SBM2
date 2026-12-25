// The puller $8C.
#include "enemy_puller.hpp"
#include "enemy_fields.hpp"
#include "rom.hpp"

namespace enemy {
namespace {

constexpr uint32_t kPullClaim = 0x7E5D9A;         // bit 15: a puller holds the player ...
constexpr uint32_t kPullOwner = 0x7E5D9C;         // ... this one (its record)
constexpr uint16_t kHeld = 0x8000;
constexpr uint16_t kPullCount = 0xEC;             // counts up to kPullRest before it looks
constexpr uint16_t kPullRest = 0x40;
constexpr uint16_t kPullFrames = 0xBE;            // how long it has held the player ...
constexpr uint16_t kPullLimit = 0x140;            // ... and at most
constexpr uint16_t kPullRange = 4;
constexpr uint16_t kPullAnim = 0x12;
constexpr Move kHoldBits = Move(0x000F);          // what letting go clears of the move flags
// The player's slide along x (+$20 / +$22) and y (+$30 / +$32): a pull holds the step word of
// its axis at kSlideHold; the pad direction it is pushed in goes to player::off::Wanted.
constexpr uint16_t kSlideX = 0x20, kSlideXStep = 0x22, kSlideY = 0x30, kSlideYStep = 0x32;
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
    wram::u16(kPullClaim) = 0;
    Object player = first_player();
    player.u16(kSlideX) = 0;
    player.u16(kSlideXStep) = 0;
    player.u16(player::off::Wanted) = 0;
    player.u16(kSlideY) = 0;
    player.u16(kSlideYStep) = 0;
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
    uint16_t count = uint16_t(u16(kPullCount) + 1);
    u16(kPullCount) = count;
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
    if (first_player().u16(player::off::State) & player::state::Dying) return false;
    if (!near_cell_centre(rom::enemy_centre_tolerance(u16(off_speed)))) return false;
    auto sight = look_around(kPullRange);
    if (!sight) return false;
    return claim_player(uint16_t(sight->way));
}

bool Puller::keep_pulling() const {
    if (look_around(kPullRange)) {
        uint16_t frames = uint16_t(u16(kPullFrames) + 1);
        u16(kPullFrames) = frames;
        if (frames < kPullLimit) return true;
    }
    stop_pulling();
    return false;
}

bool Puller::claim_player(uint16_t towards) const {
    if ((wram::u16(kPullClaim) & kHeld) && wram::u16(kPullOwner) != ptr()) {
        stop_pulling();
        return false;
    }
    start_pulling(towards);
    return true;
}

void Puller::start_pulling(uint16_t towards) const {
    stop_on_cell_centre();
    wram::u16(kPullClaim) = kHeld;
    wram::u16(kPullOwner) = ptr();
    set_move_flags(move_flags() | Move::Pulling);
    u16(kPullFrames) = 0;
    pull_player(towards);
    u16(Timer) = 0;
    u16(AnimFlags) = u16(AnimFlags) & ~kRestartAnim;
    u16(off_action) = 0;
    u16(AnimNumber) = kPullAnim;
}

void Puller::pull_player(uint16_t towards) {
    Object player = first_player();
    bool vertical = towards >= uint16_t(Heading::Down);
    player.u16(player::off::Wanted) = pull_pad(towards);
    player.u16(kSlideX) = 0;
    player.u16(kSlideXStep) = vertical ? 0 : kSlideHold;
    player.u16(kSlideY) = 0;
    player.u16(kSlideYStep) = vertical ? kSlideHold : 0;
}

void Puller::let_go_of_player() const {
    free_player();
    u16(kPullCount) = 0;
    set_move_flags(move_flags() & ~kHoldBits);
}

void Puller::stop_pulling() const {
    free_player();
    u16(Timer) = 0;
    u16(AnimFlags) = 0;
    u16(off_move) = 0;
    u16(field::Chase) = 0;
    u16(kPullCount) = 0;
    u16(off_action) = 0;
    u16(AnimNumber) = kWalkingAnim;
}

}  // namespace enemy
