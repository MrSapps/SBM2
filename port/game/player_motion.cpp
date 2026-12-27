// The player's motion: what the pad and the floor do to its speed each frame (C0:C01C and below).
// The speeds only; moving by them is the generic object move. Also used by the pad-driven objects
// that share the layout (a thawed enemy, the demo players).
#include "objects.hpp"
#include "player.hpp"
#include "wram.hpp"
#include "data.hpp"

// The tables in the ROM that only this file reads.
namespace rom {
// Player speeds per speed level: whole pixels and fraction (the pad speeds), and for the eased
// stage the drive and the step it uses.
inline uint16_t player_speed(uint16_t level) { return wram::rom16(data::at(data::Name::PlayerSpeed) + level * 4u); }
inline uint16_t player_speed_frac(uint16_t level) { return wram::rom16(data::at(data::Name::PlayerSpeedFrac) + level * 4u); }
inline uint16_t eased_drive(uint16_t level) { return wram::rom16(data::at(data::Name::PlayerMotionEasedDrive) + level * 4u); }
inline uint16_t eased_step(uint16_t level) { return wram::rom16(data::at(data::Name::PlayerMotionEasedStep) + level * 4u); }
}  // namespace rom

namespace player {
namespace {

constexpr uint16_t kStageEased = 1;               // the speed builds up and wears off
constexpr uint16_t kStageNoSteering = 2;          // the pad does not move the player

constexpr uint16_t kKindLatched = 0xFF00;         // Object::Kind: bits that hold the player still
constexpr uint16_t kPadOnMount = 0x0001;          // Mount bit: the pad is masked by kPadMask
constexpr uint16_t kLevelEased = 1;               // speed level of the eased stage
constexpr uint16_t kSpeedCap = 2;                 // whole pixels per frame while it eases

namespace pad {
constexpr uint16_t Horizontal = 0x0300, Vertical = 0x0C00;
}

// One axis of the eased motion. The state word (+0) holds a direction bit and a "braking" bit.
struct EasedAxis {
    uint16_t pad_mask;
    ObjectRecord::Word speed, speed_frac, step;     // speed (whole, fraction) and the step it adds
    ObjectRecord::Word drive;             // where the step comes from
    uint16_t engaged;                     // bit of ObjectRecord::engaged
    ObjectRecord::Word held, saved_dir;             // the direction pushed, the direction bit it replaced
    uint16_t dir_bit, brake_bit;
    bool vertical;
};
constexpr EasedAxis kAxisX{pad::Horizontal, &ObjectRecord::x_speed, &ObjectRecord::x_speed_fraction, &ObjectRecord::x_acceleration_fraction,
                           &ObjectRecord::x_drive, 0x8000, &ObjectRecord::x_held, &ObjectRecord::x_saved_direction, 0x0001, 0x0004, false};
constexpr EasedAxis kAxisY{pad::Vertical, &ObjectRecord::y_speed, &ObjectRecord::y_speed_fraction, &ObjectRecord::y_acceleration_fraction,
                           &ObjectRecord::y_drive, 0x4000, &ObjectRecord::y_held, &ObjectRecord::y_saved_direction, 0x0002, 0x0008, true};

// One axis of the slide: the whole and fraction of the speed and of the step it grows by.
struct SlideAxis {
    ObjectRecord::Word speed, speed_frac, step, step_frac;
    uint16_t dir_bit;                     // set while heading the far way (left / up)
    uint16_t grow_near, grow_far;         // ObjectRecord::wanted bits that make the speed grow
};
constexpr SlideAxis kSlideX{&ObjectRecord::x_speed, &ObjectRecord::x_speed_fraction, &ObjectRecord::x_pull, &ObjectRecord::x_pull_fraction,
                             0x0001, 0x0100, 0x0200};
constexpr SlideAxis kSlideY{&ObjectRecord::y_speed, &ObjectRecord::y_speed_fraction, &ObjectRecord::y_pull, &ObjectRecord::y_pull_fraction,
                             0x0002, 0x0400, 0x0800};

// One axis of C0:C34D: the speed grows by the step while the slide pushes the way it goes, and
// wears off against it; going through zero turns it round.
void slide_axis(const Player &p, const SlideAxis &a) {
    bool far_way = p->state & a.dir_bit;
    auto pair = [&](ObjectRecord::Word whole, ObjectRecord::Word frac) {
        return uint32_t(p->*whole) << 16 | p->*frac;
    };
    uint32_t speed = pair(a.speed, a.speed_frac);
    uint32_t step = pair(a.step, a.step_frac);
    uint16_t grows = far_way ? a.grow_far : a.grow_near;
    if (p->pulled_to & grows) {
        speed += step;
    } else {
        uint32_t left = speed - step;
        if (int32_t(left) < 0) {              // gone through zero: the other way now
            p->state = p->state ^ a.dir_bit;
            left = step - speed;
        }
        speed = left;
    }
    p->*a.speed = uint16_t(speed >> 16);
    p->*a.speed_frac = uint16_t(speed);
}

// One axis of the eased motion (C0:C139, C0:C1E3): the pad pushes, and a push the other way
// brakes first.
void ease_axis(const Player &p, const EasedAxis &a) {
    uint16_t pushed = p->pad & a.pad_mask;
    if (!pushed) {
        p->*a.step = 0;
        p->state = (p->state & ~a.dir_bit) | p->*a.saved_dir;
        return;
    }
    if (!(p->engaged & a.engaged)) {
        p->engaged = p->engaged | a.engaged;
        p->*a.held = pushed;
        p->*a.saved_dir = p->state & a.dir_bit;
    }
    p->*a.step = p->*a.drive;
    if (p->*a.held != pushed) {            // turned round: brake, then let go at a standstill
        if (!(p->*a.speed)) {
            p->engaged = p->engaged & ~a.engaged;
            Object o(p.ptr());
            if (a.vertical) o.stop_y(); else o.stop_x();
        } else {
            p->state = p->state | a.brake_bit;
            p->state = (p->state & ~a.dir_bit) | p->*a.saved_dir;
        }
        return;
    }
    // (both axes clear the horizontal brake bit here; the original does)
    p->state = p->state & ~kAxisX.brake_bit;
}

// C0:C0E8  Unless it is braking, an eased speed stops at the cap.
void cap_axis(const Player &p, const EasedAxis &a) {
    if (p->state & a.brake_bit) return;
    if (p->*a.speed < kSpeedCap) return;
    p->*a.speed = kSpeedCap;
    p->*a.speed_frac = 0;
    p->*a.step = 0;
}

}  // namespace

// C0:C055  Remember where the player is.
void Player::save_motion() const {
    g_state->player.before = {r_->x, r_->x_fraction, r_->y, r_->y_fraction};
}

// C0:C290  The speeds the player moves at: from the table, by its level (a rider moves at level 1).
bool Player::rides() const { return !(g_state->mode.flags & 0x8000) && (r_->mount & 0x8000); }

uint16_t Player::speed_level() const { return rides() ? 1 : r_->kit.level; }

void Player::pick_speed() const {
    uint16_t level = speed_level();
    r_->y_fast = r_->x_fast = rom::player_speed(level);
    r_->y_fast_fraction = r_->x_fast_fraction = rom::player_speed_frac(level);
}

// C0:C34D  The slide works on the speeds the pad asked for.
void Player::slide() const {
    if (r_->x_pull | r_->x_pull_fraction) slide_axis(*this, kSlideX);
    if (r_->y_pull | r_->y_pull_fraction) slide_axis(*this, kSlideY);
}

// C0:C2CE  The pad sets the speed along each axis (or stops it); then the slide works on it.
void Player::apply_input() const {
    if (g_state->stage.number == kStageEased) return;   // (that stage has its own motion)
    pick_speed();
    steer();
    slide();
}

void Player::steer() const {
    if (r_->mount & kPadOnMount) r_->pad = g_state->player.pad_mask & r_->pad;
    uint16_t pad = r_->pad;
    bool vertical = pad & pad::Vertical, horizontal = pad & pad::Horizontal;
    r_->y_speed = vertical ? r_->y_fast : 0;
    r_->y_speed_fraction = vertical ? r_->y_fast_fraction : 0;
    r_->x_speed = horizontal ? r_->x_fast : 0;
    r_->x_speed_fraction = horizontal ? r_->x_fast_fraction : 0;
}

// C0:C09E  The eased stage: the speed builds up under the pad and wears off.
void Player::eased_motion() const {
    r_->kit.level = uint8_t(kLevelEased);
    pick_speed();
    r_->y_drive = r_->x_drive = rom::eased_drive(kLevelEased);
    r_->ease_step = r_->y_pull_fraction = rom::eased_step(kLevelEased);
    ease_axis(*this, kAxisX);
    ease_axis(*this, kAxisY);
    cap_axis(*this, kAxisX);
    cap_axis(*this, kAxisY);
}

// C0:C01C
void Player::update_motion() const {
    if ((r_->kind & kKindLatched) && !(r_->mode & mode::Untouchable)) return;
    if (r_->mode & mode::Absent) return;
    save_motion();
    uint16_t stage = g_state->stage.number;
    if (stage == kStageNoSteering) return;
    if (stage == kStageEased) eased_motion();
    else apply_input();
}

}  // namespace player
