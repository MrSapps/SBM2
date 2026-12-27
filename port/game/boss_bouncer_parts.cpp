// What the 3-8 boss lets out, and its eye: see boss_bouncer.hpp.
#include "boss_bouncer.hpp"
#include "data.hpp"

#include "boss.hpp"
#include "boss_shared.hpp"
#include "stage.hpp"
#include "tiles.hpp"
#include "wram.hpp"

namespace {
using namespace boss_shared;

constexpr data::Ref kPartBox = data::Name::BossBouncerPartBox;            // contact with the player (shots and seekers)
// The screen a part may be on: x and y from -$10 to $FF (tested with $1000 added).
constexpr uint16_t kScreenBias = 0x1000, kScreenFrom = 0x0FF0, kScreenTo = 0x1100;
constexpr uint8_t kShotLayer = 0x04, kShotSheet = 0x10;
constexpr data::Ref kShotScript = data::Name::BossBouncerShotScript;
constexpr uint16_t kShotOffsetX = 0x10;
constexpr uint8_t kSeekerLayer = 0x06, kSeekerSheet = 0x12;
constexpr uint8_t kSeekerFirstHeading = 0x0C;    // up (in sixteenths of the circle)
constexpr data::Ref kSeekerScript = data::Name::BossBouncerSeekerScript, kSeekerBurstScript = data::Name::BossBouncerSeekerBurstScript;
constexpr uint16_t kSeekerOffsetX = 0x10;
constexpr uint16_t kSeekerTurnFrames = 0x10, kSeekerFirstTurn = 0x18, kSeekerLife = 0x140;
constexpr uint16_t kChaseFrames = 0x180;          // the body's chase a burst seeker starts
constexpr uint8_t kEyeLayer = 0x08, kEyeSheet = 0x14, kEyeDrawFlags = 0x20;
constexpr data::Ref kEyeScript = data::Name::BossBouncerEyeScript;
constexpr uint16_t kEyeOpenFrames = 0x180;
// While it opens, from $60 frames before the end, every 8 frames the next of its looks (24-bit
// script pointers).
constexpr data::Ref kEyeOpening = data::Name::BossBouncerEyeOpening;
constexpr uint16_t kEyeOpeningFrom = 0x61, kEyeOpeningStep = 7, kEyeOpeningMask = 0x78;
// It looks at the player every 16 frames (by the frame counter in $36): 8 looks by the angle, from
// one table or (the body chases) the other; the hurt look while the body flashes.
constexpr uint16_t kEyeLookEvery = 0x0F;
constexpr data::Ref kEyeLooks = data::Name::BossBouncerEyeLooks, kEyeChaseLooks = data::Name::BossBouncerEyeChaseLooks, kEyeHurtScript = data::Name::BossBouncerEyeHurtScript;
constexpr uint16_t kAngleRound = 8, kAngleEighths = 0x0E;
}  // namespace

bool BouncerPart::left_screen() const {
    uint16_t sx = uint16_t(r_->x + kScreenBias), sy = uint16_t(r_->y + kScreenBias);
    return sx < kScreenFrom || sx >= kScreenTo || sy < kScreenFrom || sy >= kScreenTo;
}

void BouncerShot::appear() const {
    set_sprites(kShotLayer, kShotSheet);
    r_->x = uint16_t(r_->x + kShotOffsetX);
    start_animation(kShotScript);
    enter(state<&BouncerShot::fly>);
}

void BouncerShot::fly() const {
    move_horizontally(r_->speed_x);
    move_vertically(r_->speed_y);
    draw();
    touch_player(kPartBox);
    if (left_screen()) remove();
}

void BouncerSeeker::appear() const {
    r_->heading = kSeekerFirstHeading;
    set_sprites(kSeekerLayer, kSeekerSheet);
    start_animation(kSeekerScript);
    r_->x = uint16_t(r_->x - kSeekerOffsetX);
    r_->turn_timer = kSeekerFirstTurn;
    r_->life = kSeekerLife;
    enter(state<&BouncerSeeker::seek>);
}

// (The original also tests the player against the part's box here and ignores the answer: the
// test leaves nothing but dead scratch.)
void BouncerSeeker::seek() const {
    if (r_->life && --r_->turn_timer == 0) {
        r_->turn_timer = kSeekerTurnFrames;
        turn_towards(direction_to_player());
    }
    uint32_t speed = kHeadingSpeeds + uint16_t((r_->heading & 0xF) * 4);
    move_horizontally(wram::rom16(speed));
    move_vertically(wram::rom16(speed + 2));
    draw();
    if (stage::Map::tile_under(r_->x, r_->y).tile == tile::Flame) {
        start_animation(kSeekerBurstScript);
        enter(state<&BouncerSeeker::burst>);
        return;
    }
    if (r_->life) {
        --r_->life;
        return;
    }
    if (left_screen()) remove();
}

void BouncerSeeker::burst() const {
    if (!draw()) return;
    Bouncer body(kBossController);
    if (!body->chase_timer) body->chase_timer = kChaseFrames;
    remove();
}

void BouncerEye::appear() const {
    r_->depth = kEyeDrawFlags;
    set_sprites(kEyeLayer, kEyeSheet);
    r_->open_timer = kEyeOpenFrames;
    start_animation(kEyeScript);
    enter(state<&BouncerEye::open>);
}

void BouncerEye::open() const {
    follow_controller();
    uint16_t left = r_->open_timer;
    if (left < kEyeOpeningFrom && !(left & kEyeOpeningStep)) {
        uint16_t step = (left & kEyeOpeningMask) >> 3;
        uint32_t script = wram::rom24(kEyeOpening + uint16_t(3 * step));
        start_animation(script);
    }
    draw();
    if (--r_->open_timer != 0) return;
    enter(state<&BouncerEye::watch>);
}

void BouncerEye::watch() const {
    if (!(g_state->frame.count & kEyeLookEvery)) {
        uint16_t look = uint16_t(direction_to_player() + kAngleRound) & kAngleEighths;
        const data::Ref looks = Boss(kBossController).does(state<&Bouncer::chase>) ? kEyeChaseLooks : kEyeLooks;
        uint32_t script = wram::rom24(looks + uint16_t(look + (look >> 1)));
        start_animation(script);
    }
    if (Boss(kBossController)->hurt_timer && !plays(kEyeHurtScript)) start_animation(kEyeHurtScript);
    follow_controller();
    draw();
}
