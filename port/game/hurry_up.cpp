// The clock's warning object: see hurry_up.hpp.
#include "hurry_up.hpp"

#include "sound.hpp"
#include "wram.hpp"
#include "data.hpp"

namespace stage {
namespace {

// The warning's state word ($7E5E34): bit 15 begun, bit 0 ended.
constexpr uint16_t kBegun = 0x8000, kEnded = 0x0001;

// The clock: minutes, tens of seconds and seconds, as words from TimerDigitVals.
constexpr uint16_t kWarnTens = 3, kWarnSeconds = 8;
// A mode of the stage that never warns.
constexpr uint16_t kNoWarningMode = 4;

// The object: the first of the extra ones.
ObjectRecord &object() { return g_state->objects.extra[0]; }
constexpr uint16_t kNewObject = 0x9000, kNewFlags = 0x0C00, kStartX = 0x0140, kStartY = 0x0070, kPalette = 6;
constexpr data::Ref kAnimations = data::Name::EffectAnimations;

// It slides to the left, 2 pixels a frame, until it is off the screen.
constexpr uint16_t kSlide = 2, kEndMask = 0x01F0, kEndX = 0x01A0;

void make_object() {
    ObjectRecord &o = object();
    o = {};
    o.state = kNewObject;
    o.flags = kNewFlags;
    o.x = kStartX;
    o.y = kStartY;
    o.palette = o.own_palette = kPalette;
    o.animations[0] = kAnimations;
}

}  // namespace

void HurryUp::check() {
    if (g_state->battle.options.time_limit == kNoWarningMode) return;
    if (g_state->clock.minute_digit != 0 || g_state->clock.ten_digit != kWarnTens || g_state->clock.second_digit != kWarnSeconds) return;
    make_object();
    g_state->clock.warning |= kBegun;
    sound::play(sound::Effect::HurryUp);
}

void HurryUp::tick() {
    const uint16_t warning = g_state->clock.warning;
    if (!(warning & kBegun)) { check(); return; }
    if (warning & kEnded) return;
    object().x = uint16_t(object().x - kSlide);
    if ((object().x & kEndMask) != kEndX) return;
    g_state->clock.warning |= kEnded;
    object().state = 0;
}

}  // namespace stage
