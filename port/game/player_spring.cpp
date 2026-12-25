// A player on a spring (player.hpp): it sinks in, is thrown up the way the pad says, steers a little in
// the air while its shadow runs along the floor, and comes down again.
//
// Replaces C0:46E3-4C60 (without 4C0C's other callers), C0:5A73-5F24 and C0:5F45.
#include "blocks.hpp"
#include "dead_scratch.h"
#include "objects.hpp"
#include "player.hpp"
#include "wram.hpp"
#include "sound.hpp"
#include "thrown.hpp"
#include "tiles.hpp"

// The tables in the ROM that only this file reads.
namespace rom {
// A spring: the player's pictures by facing (2 right, 4 left, 8 down, $10 up) as it sinks in, is thrown up
// and turns over in the air; the pictures of the spring itself; the shadow the player casts.
inline uint16_t sinking_sprite(uint16_t facing) { return wram::rom16(0xC5EA3Bu + facing); }
inline uint16_t flying_sprite(uint16_t facing) { return wram::rom16(0xC5EA05u + facing); }
inline uint16_t spinning_sprite(uint16_t facing) { return wram::rom16(0xC5EA17u + facing); }
inline uint16_t spinning_again_sprite(uint16_t facing) { return wram::rom16(0xC5EA29u + facing); }
constexpr uint32_t kSpringFrames = 0xC5E973, kSpringFramesInBattle = 0xC5E8E1;
constexpr uint32_t kShadowRecord = 0xC2017B;
// One of the four directions (pad bits), by a random number 0-3.
inline uint16_t random_direction(uint16_t random) { return wram::rom16(0xC5D848u + random * 2u); }
}  // namespace rom

namespace player {
namespace {

namespace addr = wram::addr;

constexpr uint16_t kSpring = 0xC6;                // byte: how far it is
constexpr uint8_t kSunk = 0x01, kReleased = 0x02, kHeldBySpring = 0x04, kFliesOff = 0x08, kTurnedInAir = 0x10;
constexpr uint8_t kStepsOfSinking = kSunk | kReleased | kHeldBySpring;
constexpr uint16_t kAirTime = 0xC7;               // byte: frames since it was thrown up
constexpr uint16_t kShadow = 0xC8;                // the shadow's object
constexpr uint16_t kLandingY = 0xCC, kTakeOffY = 0xCD;   // bytes
constexpr uint16_t kSentTo = 0xC2, kTurnedTo = 0xC5;     // bytes: the direction it turned to in the air

constexpr uint16_t kInAir = 0x0004, kFalling = 0x0008;   // Flags
constexpr uint16_t kStunned = 0x0001, kCarriesBomb = 0x0002, kOutOfReach = 0x0800, kThrownUp = 0x1000, kNotThrownYet = 0x2000;   // Status
constexpr uint16_t kFacesAway = 0x0100;           // Flags: the other half of the animation
constexpr uint16_t kFacesAwayFrame = 2, kSpringAnim = 6;
constexpr uint16_t kAnimationOver = 0x0FFF;
constexpr uint16_t kLastTurns = 0x9A;             // the directions it had in mind
constexpr uint16_t kFirstNonPlayer = 0x8400;

constexpr uint16_t kAccelX = 0x24, kAccelXFrac = 0x26, kAccelY = 0x2C, kAccelYFrac = 0x2E;
constexpr uint16_t kBrakesY = 0x0008, kMotionFlags = 0x000F;   // State
constexpr uint16_t kGravity = 0x4000;             // taken off the speed upwards each frame

constexpr uint16_t kShadowPicture = 0x14, kPalette = 0x06, kOwnPalette = 0x2A, kTimer = 0x08;
constexpr uint16_t kGoneX = 0x1FF, kGoneY = 0xF0;
constexpr uint16_t kPastLastSlot = 0xA000;        // (where the original writes when no slot is free)

constexpr uint8_t kSpins = 0x12, kSpinsAgain = 0x16;     // frames in the air
constexpr uint32_t kListTag = 0x1C;
constexpr uint32_t kBouncesOff = 0x7E5D02;        // it came down on a bomb

bool in_battle() { return wram::u16(addr::GameModeFlags) & game_mode::Battle; }
bool odd_frame() { return wram::u16(addr::NmiFrames) & 1; }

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
    constexpr uint32_t kFrameRandom = 0x0400;
    const uint16_t in_mind = u16(kLastTurns) & heading::Any;
    if (in_mind && wram::u16(addr::CurrentStage) != kStageAtRandom) return in_mind;
    return rom::random_direction(wram::u16(kFrameRandom) & 3);
}

// C0:5F45  Opposite directions cancel each other out; sideways comes before up and down.
uint16_t Player::wanted_direction() const {
    constexpr uint16_t kComputer = 0x0001;        // Flags
    constexpr uint16_t kAcross = heading::Right | heading::Left, kUpDown = heading::Down | heading::Up;
    if (u16(off::Flags) & kComputer) return direction_in_mind();
    const uint16_t held = wram::u16(addr::Joy1Raw + 2 * (number() & 0x0F));
    const uint16_t across = held & kAcross, up_down = held & kUpDown;
    if (across && across != kAcross) return across;
    return up_down == kUpDown ? 0 : up_down;
}

void Player::restart_animation() const {
    u16(off::Ctrl) = (u16(off::Ctrl) | ctrl::NewAnimation) & ctrl::Mask;
    u16(Object::Timer) = 0;
    u16(off::Pad) = 0;
}

void Player::pose(uint16_t status, uint16_t anim) const {
    u16(off::Status) = status;
    u16(off::Anim) = anim;
    u16(off::AnimFrame) = u16(off::Flags) & kFacesAway ? kFacesAwayFrame : 0;
}

// C0:46E3
void Player::stand_on_spring() const {
    const OnSpring self(*this);
    if (ptr() >= kFirstNonPlayer || (u16(off::State) & state::Dying)) return;
    if (!(u8(kSpring) & kHeldBySpring) && (u16(off::Status) & kStunned)) return;
    if (!(u8(kSpring) & kReleased)) {
        self.sink_into_spring();
        return;
    }
    self.leave_spring();
    pose(kOutOfReach | kStunned, kSpringAnim);
    u16(off::Status) = (u16(off::Status) & ~kNotThrownYet) | kThrownUp;
    restart_animation();
    u16(off::Flags) = (u16(off::Flags) & ~kFalling) | kInAir;
    u8(kAirTime) = 0;
    u8(kSpring) &= uint8_t(~kHeldBySpring);
    sound::play(sound::Effect::SpringLaunch);
}

// C0:47A5  It stops in the middle and goes down with the spring, until that animation is over.
void OnSpring::sink_into_spring() const {
    if (u8(kSpring) & kSunk) {
        if (u16(Object::Timer) == kAnimationOver) u8(kSpring) |= kReleased;
        return;
    }
    u16(kLastTurns) = u16(off::Pad);
    u8(kSpring) |= kSunk | kHeldBySpring;
    stop_in_cell();
    if (u16(off::Status) & kCarriesBomb) thrown::Thrown::scatter_from(Object(ptr()), wram::u16(kListTag));
    pose(kOutOfReach | kStunned, kSpringAnim);
    u16(off::Sprite) = rom::sinking_sprite(u16(off::Facing));
    restart_animation();
    u8(kAirTime) = 0;
    const uint16_t cell = u16(off::Cell);
    if (!blocks::AnimatedCell::start_over(cell))
        if (const auto spring = blocks::AnimatedCell::allocate())
            spring->start(cell, u16(off::Pos), in_battle() ? rom::kSpringFramesInBattle : rom::kSpringFrames);
}

// C0:4C0C  Its shadow stays on the floor.
Object Player::cast_shadow() const {
    const auto shadow = Object::spawn_from(rom::kShadowRecord, wram::u16(kListTag));
    if (!shadow) return Object(kPastLastSlot);
    u16(kShadow) = shadow->ptr();
    shadow->u16(kPalette) = u16(kOwnPalette);
    shadow->u16(Object::X) = u16(Object::X);
    shadow->u16(Object::Y) = u16(Object::Y);
    shadow->u16(Object::State) |= u16(off::State) & kMotionFlags;
    shadow->u16(Object::AnimNumber) = kShadowPicture;
    shadow->u16(kTimer) = 0;
    return *shadow;
}

// C0:5B89
void OnSpring::remove_shadow() const {
    const Object shadow(u16(kShadow));
    shadow.u16(Object::State) = 0;
    shadow.u16(Object::X) = kGoneX;
    shadow.u16(Object::Y) = kGoneY;
}

// It has landed: no shadow any more, and the pose it stands in.
void Player::stand_up() const {
    const OnSpring self(*this);
    self.remove_shadow();
    u16(off::Sprite) = u16(off::Facing);
    u16(off::Anim) = u16(off::AnimFrame);
    u16(off::Status) &= status::Kept;
    u16(off::Ctrl) = (u16(off::Ctrl) | ctrl::NewAnimation) & ctrl::Mask;
}

// C0:4937  Up it goes, the way the pad says.
void OnSpring::leave_spring() const {
    u8(kSpring) &= kStepsOfSinking;
    const uint16_t way = facing_of(wanted_direction());
    if (way) {
        u16(off::Facing) = way;
        u8(kSpring) |= kFliesOff;
    }
    const bool sideways = way == thrown::Right || way == thrown::Left;
    const bool along_y = way && !sideways;
    const TakeOff &jump = way == thrown::Down ? kDownwards : along_y ? kUpwards : kOther;

    if (sideways) {
        u16(off::State) &= uint16_t(~Object::RunsLeft);
        if (way == thrown::Left) u16(off::State) |= Object::RunsLeft;
    }
    u16(Object::YSpeed) = jump.rise;
    u16(kAccelYFrac) = kGravity;
    u16(off::State) |= Object::RunsUp | kBrakesY;
    u16(Object::XSpeed) = sideways ? 1 : 0;
    if (!along_y) u16(Object::XSpeedFrac) = sideways ? kSidewaysFrac : 0;
    const uint8_t y = uint8_t(u16(Object::Y));
    u8(kLandingY) = uint8_t(y + jump.lands);
    u8(kTakeOffY) = along_y ? y : 0;
    u16(off::Sprite) = rom::flying_sprite(u16(off::Facing));

    const Object shadow = cast_shadow();
    for (uint16_t f : {Object::XSpeed, Object::XSpeedFrac, kAccelX, kAccelXFrac}) shadow.u16(f) = sideways ? uint16_t(u16(f)) : uint16_t(0);
    for (uint16_t f : {kAccelY, kAccelYFrac}) shadow.u16(f) = 0;
    shadow.u16(Object::YSpeed) = along_y ? kShadowRun : 0;
    shadow.u16(Object::YSpeedFrac) = along_y ? kShadowRunFrac : 0;
    if (way == thrown::Down) shadow.u16(Object::State) &= uint16_t(~Object::RunsUp);
}

// C0:5CEF-5DA6, 5E09-5F24  In the air it can be steered; the shadow goes with it.
void OnSpring::steer_in_air() const {
    const Object shadow(u16(kShadow));
    const uint16_t wanted = wanted_direction();
    const auto drift = [&](Drift d) {
        for (const Object &o : {Object(ptr()), shadow}) {
            o.u16(Object::XSpeed) = d.speed;
            o.u16(Object::XSpeedFrac) = d.fraction;
        }
    };
    const auto shift = [&](int pixels) {          // where it comes down
        u8(kLandingY) = uint8_t(u8(kLandingY) + pixels);
        shadow.u16(Object::Y) = uint16_t(shadow.u16(Object::Y) + pixels);
    };

    if (u8(kSpring) & kFliesOff) {
        const uint16_t way = u16(off::Facing);
        u16(kSentTo) = way;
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
    u16(off::Facing) = way;
    if (!(u8(kSpring) & kTurnedInAir)) {
        u8(kSpring) |= kTurnedInAir;
        u8(kTurnedTo) = uint8_t(way);
        u8(kSentTo) = uint8_t(way);
    }
    const bool turned_sideways = u8(kTurnedTo) & (thrown::Right | thrown::Left);
    const bool turned_along_y = u8(kTurnedTo) & (thrown::Down | thrown::Up);
    if (way == thrown::Right || way == thrown::Left) {
        if (!turned_sideways) return;
        for (const Object &o : {Object(ptr()), shadow}) {
            o.u16(Object::State) &= uint16_t(~Object::RunsLeft);
            if (way == thrown::Left) o.u16(Object::State) |= Object::RunsLeft;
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
    const uint8_t y = uint8_t(u16(Object::Y)), landing = u8(kLandingY), start = u8(kTakeOffY) & kRow;
    const uint16_t way = u16(off::Facing);
    if (in_battle() && (y & kLowerHalf) && !(landing & kLowerHalf)) {
        if (way == thrown::Down && start >= kLowestRows) return false;
    }
    if (in_battle() && way != thrown::Down && way != thrown::Right && way != thrown::Left)
        if (start < kUpperRows && (y & kLowerHalf) && !(landing & kLowerHalf)) return false;
    if (y < landing) return false;
    if (u8(off::Tile) == tile::BombTicking) wram::u16(kBouncesOff) = 1;
    return true;
}

// C0:5A73
void Player::fly_off_spring() const {
    const OnSpring self(*this);
    if (u16(off::State) & state::Dying) return;
    if (!(u16(off::Flags) & kInAir)) {
        u8(kAirTime) = 0;
        return;
    }
    const uint8_t time = ++u8(kAirTime);
    if (time == kSpins || time == kSpinsAgain) {
        const uint16_t facing = u16(off::Facing);
        u16(off::Sprite) = time == kSpins ? rom::spinning_sprite(facing) : rom::spinning_again_sprite(facing);
        restart_animation();
    }
    self.steer_in_air();
    if (!(u16(off::Flags) & kFalling)) {
        if (u16(Object::YSpeed)) return;
        u16(off::Flags) |= kFalling;
    }
    if (!self.has_landed()) return;

    u8(kSpring) = 0;
    u16(off::Flags) &= uint16_t(~(kInAir | kFalling));
    u16(Object::Y) = u8(kLandingY);
    stand_up();
    const Object o(ptr());
    o.stop_x();
    o.stop_y();
    o.update_tile();
    if (wram::u16(kBouncesOff)) push_off();
}

}  // namespace player

// ---- hook adapters: the battle stages reach these through a table; the player is in [$6A] ----

namespace {
player::Player current() { return player::Player(wram::u16(0x6A)); }
void leave() {
    dead_scratch_poison(DEAD_SPRING);
    SetM8(0);
    Ret_RTL();
}
}  // namespace

extern "C" void Player_StandOnSpring(void) { current().stand_on_spring(); leave(); }   // C0:46E3
extern "C" void Player_FlyOffSpring(void) { current().fly_off_spring(); leave(); }     // C0:5A73
