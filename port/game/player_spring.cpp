// A player on a spring (player.hpp): it sinks in, is thrown up the way the pad says, steers a little in
// the air while its shadow runs along the floor, and comes down again.
//
// Replaces C0:46E3-4C60 (without 4C0C's other callers), C0:5A73-5F24 and C0:5F45.
#include "blocks.hpp"
#include "objects.hpp"
#include "player.hpp"
#include "wram.hpp"
#include "sound.hpp"
#include "thrown.hpp"
#include "tiles.hpp"
#include "shared_constants.hpp"
#include "data.hpp"

// The tables in the ROM that only this file reads.
namespace rom {
// A spring: the player's pictures by facing (2 right, 4 left, 8 down, $10 up) as it sinks in, is thrown up
// and turns over in the air; the pictures of the spring itself; the shadow the player casts.
inline uint16_t sinking_sprite(uint16_t facing) { return wram::rom16(data::at(data::Name::PlayerSpringSinkingSprite) + facing); }
inline uint16_t flying_sprite(uint16_t facing) { return wram::rom16(data::at(data::Name::PlayerSpringFlyingSprite) + facing); }
inline uint16_t spinning_sprite(uint16_t facing) { return wram::rom16(data::at(data::Name::PlayerSpringSpinningSprite) + facing); }
inline uint16_t spinning_again_sprite(uint16_t facing) { return wram::rom16(data::at(data::Name::PlayerSpringSpinningAgainSprite) + facing); }
constexpr data::Ref kSpringFrames = data::Name::PlayerSpringFrames, kSpringFramesInBattle = data::Name::PlayerSpringFramesInBattle;
constexpr data::Ref kShadowRecord = data::Name::PlayerSpringShadowRecord;
// One of the four directions (pad bits), by a random number 0-3.
inline uint16_t random_direction(uint16_t random) { return wram::rom16(data::at(data::Name::PlayerSpringRandomDirection) + random * 2u); }
}  // namespace rom

namespace player {
namespace {

constexpr uint8_t kSunk = 0x01, kReleased = 0x02, kHeldBySpring = 0x04, kFliesOff = 0x08, kTurnedInAir = 0x10;
constexpr uint8_t kStepsOfSinking = kSunk | kReleased | kHeldBySpring;

constexpr uint16_t kInAir = 0x0004, kFalling = 0x0008;   // Flags
constexpr uint16_t kStunned = 0x0001, kCarriesBomb = 0x0002, kOutOfReach = 0x0800, kThrownUp = 0x1000, kNotThrownYet = 0x2000;   // Status
constexpr uint16_t kFacesAway = 0x0100;           // Flags: the other half of the animation
constexpr uint16_t kFacesAwayFrame = 2, kSpringAnim = 6;

constexpr uint16_t kBrakesY = 0x0008, kMotionFlags = 0x000F;   // State
constexpr uint16_t kGravity = 0x4000;             // taken off the speed upwards each frame

constexpr uint16_t kShadowPicture = 0x14;
constexpr uint16_t kGoneX = 0x1FF, kGoneY = 0xF0;
constexpr uint16_t kPastLastSlot = 0xA000;        // (where the original writes when no slot is free)

constexpr uint8_t kSpins = 0x12, kSpinsAgain = 0x16;     // frames in the air

bool in_battle() { return g_state->mode.flags & game_mode::Battle; }
bool odd_frame() { return g_state->frame.shown & 1; }

// The Facing code of a direction held.
uint16_t facing_of(uint16_t held) { return uint16_t(held >> 8 << 1) & 0x1E; }

// How it is thrown up, by direction: upwards, sideways, and where it comes down.
struct TakeOff { uint16_t rise; int16_t lands; };
constexpr TakeOff kUpwards{6, -0x30}, kDownwards{3, 0x30}, kOther{5, 0};
constexpr uint16_t kSidewaysFrac = 0x3000;        // (and one whole pixel)
constexpr uint16_t kShadowRun = 1, kShadowRunFrac = 0x6000;

// The speed to the side in flight (whole pixels, fraction).
struct Drift { uint16_t speed, fraction; };
constexpr Drift kHalf{0, 0x8000}, kPlain{1, 0x3000}, kFaster{1, 0x9000}, kSlower{0, 0xD000};

// A player on a spring and in the air: the steps only this file needs.
class OnSpring : public Player {
public:
    explicit OnSpring(const Player &p) : Player(p) {}
    void sink_into_spring() const;
    void leave_spring() const;
    void remove_shadow() const;
    void steer_in_air() const;
    bool has_landed() const;
};
}  // namespace

// C0:5F25  The direction a computer player has in mind; any, if it has none.
uint16_t Player::direction_in_mind() const {
    constexpr uint16_t kStageAtRandom = 3;
    const uint16_t in_mind = r_->last_turns & heading::Any;
    if (in_mind && g_state->stage.number != kStageAtRandom) return in_mind;
    return rom::random_direction(g_state->random.numbers[0] & 3);
}

// C0:5F45  Opposite directions cancel each other out; sideways comes before up and down.
uint16_t Player::wanted_direction() const {
    constexpr uint16_t kComputer = 0x0001;        // Flags
    constexpr uint16_t kAcross = heading::Right | heading::Left, kUpDown = heading::Down | heading::Up;
    if (r_->flags & kComputer) return direction_in_mind();
    const uint16_t held = g_state->pads.buttons[number() & 0x0F];
    const uint16_t across = held & kAcross, up_down = held & kUpDown;
    if (across && across != kAcross) return across;
    return up_down == kUpDown ? 0 : up_down;
}

void Player::restart_animation() const {
    r_->control = (r_->control | ctrl::NewAnimation) & ctrl::Mask;
    r_->timer = 0;
    r_->pad = 0;
}

void Player::pose(uint16_t status, uint16_t anim) const {
    r_->status = status;
    r_->animation = anim;
    r_->animation_frame = r_->flags & kFacesAway ? kFacesAwayFrame : 0;
}

// C0:46E3
void Player::stand_on_spring() const {
    const OnSpring self(*this);
    if (ptr() >= kFirstNonPlayer || (r_->state & state::Dying)) return;
    if (!(r_->spring & kHeldBySpring) && (r_->status & kStunned)) return;
    if (!(r_->spring & kReleased)) {
        self.sink_into_spring();
        return;
    }
    self.leave_spring();
    pose(kOutOfReach | kStunned, kSpringAnim);
    r_->status = (r_->status & ~kNotThrownYet) | kThrownUp;
    restart_animation();
    r_->flags = (r_->flags & ~kFalling) | kInAir;
    r_->air_time = 0;
    r_->spring &= uint8_t(~kHeldBySpring);
    sound::play(sound::Effect::SpringLaunch);
}

// C0:47A5  It stops in the middle and goes down with the spring, until that animation is over.
void OnSpring::sink_into_spring() const {
    if (r_->spring & kSunk) {
        if (r_->timer == kAnimationOver) r_->spring |= kReleased;
        return;
    }
    r_->last_turns = r_->pad;
    r_->spring |= kSunk | kHeldBySpring;
    stop_in_cell();
    if (r_->status & kCarriesBomb) thrown::Thrown::scatter_from(Object(ptr()));
    pose(kOutOfReach | kStunned, kSpringAnim);
    r_->animation_set = rom::sinking_sprite(r_->facing);
    restart_animation();
    r_->air_time = 0;
    const uint16_t cell = r_->cell;
    if (!blocks::AnimatedCell::start_over(cell))
        if (const auto spring = blocks::AnimatedCell::allocate())
            spring->start(cell, r_->place, in_battle() ? rom::kSpringFramesInBattle : rom::kSpringFrames);
}

// C0:4C0C  Its shadow stays on the floor.
Object Player::cast_shadow() const {
    const auto shadow = Object::spawn_from(rom::kShadowRecord);
    if (!shadow) return Object(kPastLastSlot);
    r_->shadow = shadow->ptr();
    (*shadow)->palette = r_->own_palette;
    (*shadow)->x = r_->x;
    (*shadow)->y = r_->y;
    (*shadow)->state |= r_->state & kMotionFlags;
    (*shadow)->animation_number = kShadowPicture;
    (*shadow)->started = 0;
    return *shadow;
}

// C0:5B89
void OnSpring::remove_shadow() const {
    const Object shadow(r_->shadow);
    shadow->state = 0;
    shadow->x = kGoneX;
    shadow->y = kGoneY;
}

// It has landed: no shadow any more, and the pose it stands in.
void Player::stand_up() const {
    const OnSpring self(*this);
    self.remove_shadow();
    r_->animation_set = r_->facing;
    r_->animation = r_->animation_frame;
    r_->status &= status::Kept;
    r_->control = (r_->control | ctrl::NewAnimation) & ctrl::Mask;
}

// C0:4937  Up it goes, the way the pad says.
void OnSpring::leave_spring() const {
    r_->spring &= kStepsOfSinking;
    const uint16_t way = facing_of(wanted_direction());
    if (way) {
        r_->facing = way;
        r_->spring |= kFliesOff;
    }
    const bool sideways = way == thrown::Right || way == thrown::Left;
    const bool along_y = way && !sideways;
    const TakeOff &jump = way == thrown::Down ? kDownwards : along_y ? kUpwards : kOther;

    if (sideways) {
        r_->state &= uint16_t(~Object::RunsLeft);
        if (way == thrown::Left) r_->state |= Object::RunsLeft;
    }
    r_->y_speed = jump.rise;
    r_->y_acceleration_fraction = kGravity;
    r_->state |= Object::RunsUp | kBrakesY;
    r_->x_speed = sideways ? 1 : 0;
    if (!along_y) r_->x_speed_fraction = sideways ? kSidewaysFrac : 0;
    const uint8_t y = uint8_t(r_->y);
    r_->landing_y = uint8_t(y + jump.lands);
    r_->take_off_y = along_y ? y : 0;
    r_->animation_set = rom::flying_sprite(r_->facing);

    const Object shadow = cast_shadow();
    shadow.stop_x();
    if (sideways) {
        shadow->x_speed = r_->x_speed;
        shadow->x_speed_fraction = r_->x_speed_fraction;
        shadow->x_acceleration = r_->x_acceleration;
        shadow->x_acceleration_fraction = r_->x_acceleration_fraction;
    }
    shadow->y_acceleration = shadow->y_acceleration_fraction = 0;
    shadow->y_speed = along_y ? kShadowRun : 0;
    shadow->y_speed_fraction = along_y ? kShadowRunFrac : 0;
    if (way == thrown::Down) shadow->state &= uint16_t(~Object::RunsUp);
}

// C0:5CEF-5DA6, 5E09-5F24  In the air it can be steered; the shadow goes with it.
void OnSpring::steer_in_air() const {
    const Object shadow(r_->shadow);
    const uint16_t wanted = wanted_direction();
    const auto drift = [&](Drift d) {
        for (const Object &o : {Object(ptr()), shadow}) {
            o->x_speed = d.speed;
            o->x_speed_fraction = d.fraction;
        }
    };
    const auto shift = [&](int pixels) {          // where it comes down
        r_->landing_y = uint8_t(r_->landing_y + pixels);
        shadow->y = uint16_t(shadow->y + pixels);
    };

    if (r_->spring & kFliesOff) {
        const uint16_t way = r_->facing;
        r_->sent_to = way;
        if (way == thrown::Right || way == thrown::Left) {
            const bool to_the_right = wanted & heading::Right;
            if (!(wanted & (heading::Right | heading::Left))) drift(kPlain);
            else drift(to_the_right == (way == thrown::Right) ? kFaster : kSlower);
        } else if (!odd_frame() && (wanted & (heading::Down | heading::Up))) {
            if (way == thrown::Down) shift(wanted & heading::Down ? 1 : -1);
            else shift(wanted & heading::Up ? -1 : 1);
        }
        return;
    }

    // Thrown straight up it drifts to the side it turns to, along the axis it turned to first.
    drift({0, 0});
    if (!wanted) return;
    const uint16_t way = facing_of(wanted);
    r_->facing = way;
    if (!(r_->spring & kTurnedInAir)) {
        r_->spring |= kTurnedInAir;
        r_->turned_to = uint8_t(way);
        r_->sent_to = (r_->sent_to & 0xFF00) | uint8_t(way);
    }
    const bool turned_sideways = r_->turned_to & (thrown::Right | thrown::Left);
    const bool turned_along_y = r_->turned_to & (thrown::Down | thrown::Up);
    if (way == thrown::Right || way == thrown::Left) {
        if (!turned_sideways) return;
        for (const Object &o : {Object(ptr()), shadow}) {
            o->state &= uint16_t(~Object::RunsLeft);
            if (way == thrown::Left) o->state |= Object::RunsLeft;
        }
        drift(kHalf);
    } else if (!odd_frame() && turned_along_y) {
        shift(way == thrown::Down ? 1 : -1);
    }
}

// C0:5BAE  Down to where it comes down. (In a battle it may have left the screen on the way: then the
// bytes compare the wrong way round.)
bool OnSpring::has_landed() const {
    constexpr uint8_t kLowerHalf = 0x80, kRow = 0xF0, kLowestRows = 0xB8, kUpperRows = 0x40;
    const uint8_t y = uint8_t(r_->y), landing = r_->landing_y, start = r_->take_off_y & kRow;
    const uint16_t way = r_->facing;
    if (in_battle() && (y & kLowerHalf) && !(landing & kLowerHalf)) {
        if (way == thrown::Down && start >= kLowestRows) return false;
    }
    if (in_battle() && way != thrown::Down && way != thrown::Right && way != thrown::Left)
        if (start < kUpperRows && (y & kLowerHalf) && !(landing & kLowerHalf)) return false;
    if (y < landing) return false;
    if (r_->tile == tile::BombTicking) g_state->arena.bounces_off = 1;
    return true;
}

// C0:5A73
void Player::fly_off_spring() const {
    const OnSpring self(*this);
    if (r_->state & state::Dying) return;
    if (!(r_->flags & kInAir)) {
        r_->air_time = 0;
        return;
    }
    const uint8_t time = ++r_->air_time;
    if (time == kSpins || time == kSpinsAgain) {
        const uint16_t facing = r_->facing;
        r_->animation_set = time == kSpins ? rom::spinning_sprite(facing) : rom::spinning_again_sprite(facing);
        restart_animation();
    }
    self.steer_in_air();
    if (!(r_->flags & kFalling)) {
        if (r_->y_speed) return;
        r_->flags |= kFalling;
    }
    if (!self.has_landed()) return;

    r_->spring = 0;
    r_->flags &= uint16_t(~(kInAir | kFalling));
    r_->y = r_->landing_y;
    stand_up();
    const Object o(ptr());
    o.stop_x();
    o.stop_y();
    o.update_tile();
    if (g_state->arena.bounces_off) push_off();
}

}  // namespace player
