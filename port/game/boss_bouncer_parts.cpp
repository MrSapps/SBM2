// What the 3-8 boss lets out, and its eye: see boss_bouncer.hpp.
#include "boss_bouncer.hpp"

#include "boss.hpp"
#include "boss_shared.hpp"
#include "stage.hpp"
#include "tiles.hpp"
#include "wram.hpp"

extern "C" {
#include "hook.h"
}

namespace {
using namespace boss_shared;

constexpr uint16_t kShotState[] = {0xBC29, 0xBC5C};
constexpr uint16_t kSeekerState[] = {0xBB15, 0xBB56, 0xBC03};
constexpr uint16_t kEyeState[] = {0xBCB6, 0xBCEC, 0xBD41};
constexpr uint16_t kPartBox = 0xBC21;            // contact with the player (shots and seekers)
// The screen a part may be on: x and y from -$10 to $FF (tested with $1000 added).
constexpr uint16_t kScreenBias = 0x1000, kScreenFrom = 0x0FF0, kScreenTo = 0x1100;
constexpr uint8_t kShotLayer = 0x04, kShotSheet = 0x10;
constexpr uint16_t kShotScript = 0xC904, kShotOffsetX = 0x10;
constexpr uint8_t kSeekerLayer = 0x06, kSeekerSheet = 0x12;
constexpr uint8_t kSeekerFirstHeading = 0x0C;    // up (in sixteenths of the circle)
constexpr uint16_t kSeekerScript = 0xC96B, kSeekerBurstScript = 0xC97C, kSeekerOffsetX = 0x10;
constexpr uint16_t kSeekerTurnFrames = 0x10, kSeekerFirstTurn = 0x18, kSeekerLife = 0x140;
constexpr uint16_t kChaseFrames = 0x180;          // the body's chase a burst seeker starts
constexpr uint8_t kEyeLayer = 0x08, kEyeSheet = 0x14, kEyeDrawFlags = 0x20;
constexpr uint16_t kEyeScript = 0xCA02, kEyeOpenFrames = 0x180;
// While it opens, from $60 frames before the end, every 8 frames the next of its looks (24-bit
// script pointers).
constexpr uint16_t kEyeOpeningFrom = 0x61, kEyeOpeningStep = 7, kEyeOpeningMask = 0x78, kEyeOpening = 0xBDBD;
// It looks at the player every 16 frames (by the frame counter in $36): 8 looks by the angle, from
// one table or (the body chases) the other; the hurt look while the body flashes.
constexpr uint16_t kFrameCounter = 0x36, kEyeLookEvery = 0x0F;
constexpr uint16_t kEyeLooks = 0xBDC3, kEyeChaseLooks = 0xBDED, kEyeHurtScript = 0xCA16;
constexpr uint16_t kAngleRound = 8, kAngleEighths = 0x0E;
}  // namespace

bool BouncerPart::left_screen() const {
    uint16_t sx = uint16_t(x() + kScreenBias), sy = uint16_t(y() + kScreenBias);
    return sx < kScreenFrom || sx >= kScreenTo || sy < kScreenFrom || sy >= kScreenTo;
}

void BouncerShot::enter(Phase p) const { set_state_address(kShotState[uint8_t(p)]); }

void BouncerShot::appear() const {
    set_sprites(kShotLayer, kShotSheet);
    x() = uint16_t(x() + kShotOffsetX);
    start_animation(kShotScript);
    enter(Phase::Fly);
}

void BouncerShot::fly() const {
    move_horizontally(u16(0x34));
    move_vertically(u16(0x36));
    draw();
    touch_player(rom(kPartBox));
    if (left_screen()) remove();
}

void BouncerSeeker::enter(Phase p) const { set_state_address(kSeekerState[uint8_t(p)]); }

void BouncerSeeker::appear() const {
    u8(0x2F) = kSeekerFirstHeading;
    set_sprites(kSeekerLayer, kSeekerSheet);
    start_animation(kSeekerScript);
    x() = uint16_t(x() - kSeekerOffsetX);
    turn_timer() = kSeekerFirstTurn;
    life() = kSeekerLife;
    enter(Phase::Seek);
}

// (The original also tests the player against the part's box here and ignores the answer: the
// test leaves nothing but dead scratch.)
void BouncerSeeker::seek() const {
    if (life() && --turn_timer() == 0) {
        turn_timer() = kSeekerTurnFrames;
        turn_towards(direction_to_player());
    }
    uint32_t speed = rom(kHeadingSpeeds) + uint16_t((u8(0x2F) & 0xF) * 4);
    move_horizontally(wram::rom16(speed));
    move_vertically(wram::rom16(speed + 2));
    draw();
    if (stage::Map::tile_under(x(), y()).tile == tile::Flame) {
        start_animation(kSeekerBurstScript);
        enter(Phase::Burst);
        return;
    }
    if (life()) {
        --life();
        return;
    }
    if (left_screen()) remove();
}

void BouncerSeeker::burst() const {
    if (!draw()) return;
    Bouncer body(kBossController);
    if (!body.chase_timer()) body.chase_timer() = kChaseFrames;
    remove();
}

void BouncerEye::enter(Phase p) const { set_state_address(kEyeState[uint8_t(p)]); }

void BouncerEye::appear() const {
    u8(0x0E) = kEyeDrawFlags;
    set_sprites(kEyeLayer, kEyeSheet);
    open_timer() = kEyeOpenFrames;
    start_animation(kEyeScript);
    enter(Phase::Open);
}

void BouncerEye::open() const {
    follow_controller();
    uint16_t left = open_timer();
    if (left < kEyeOpeningFrom && !(left & kEyeOpeningStep)) {
        uint16_t step = (left & kEyeOpeningMask) >> 3;
        uint32_t script = wram::rom24(rom(kEyeOpening) + uint16_t(3 * step));
        start_animation(uint16_t(script), uint8_t(script >> 16));
    }
    draw();
    if (--open_timer() != 0) return;
    enter(Phase::Watch);
}

void BouncerEye::watch() const {
    if (!(wram::u16(kFrameCounter) & kEyeLookEvery)) {
        uint16_t look = uint16_t(direction_to_player() + kAngleRound) & kAngleEighths;
        uint16_t looks = Bouncer(kBossController).in_phase(Bouncer::Phase::Chase) ? kEyeChaseLooks : kEyeLooks;
        uint32_t script = wram::rom24(rom(looks) + uint16_t(look + (look >> 1)));
        start_animation(uint16_t(script), uint8_t(script >> 16));
    }
    if (Boss(kBossController).hurt_timer() && u16(0x08) != uint16_t(kEyeHurtScript + 1)) start_animation(kEyeHurtScript);
    follow_controller();
    draw();
}
