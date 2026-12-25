#include "palette_fades.hpp"

#include "dead_scratch.h"
#include "wram.hpp"
#include "wram_names.hpp"

namespace rom {
namespace {
// By the fade's speed: how much a channel changes in a step, and which frames have one.
inline uint8_t fade_step(uint8_t speed) { return wram::rom8(0xCCE93Eu + speed); }
inline uint8_t fade_frame_mask(uint8_t speed) { return wram::rom8(0xCCE94Eu + speed); }
}  // namespace
}  // namespace rom

namespace palette_fades {
namespace {

constexpr int kPalettes = 16, kColours = 16;
constexpr uint8_t kChannelMax = 0x1F, kFirstSteps = 0x20, kOn = 0x01;
constexpr uint32_t kShownColours = 0x7E2420;

struct Fade {
    uint32_t at;
    explicit Fade(int palette) : at(0x7F1000u + 8 * palette) {}
    wram::Ref<uint8_t> to_low() const { return wram::u8(at); }
    wram::Ref<uint8_t> speed() const { return wram::u8(at + 1); }
    wram::Ref<uint8_t> left() const { return wram::u8(at + 2); }        // (how far off a channel can still be)
    wram::Ref<uint8_t> flags() const { return wram::u8(at + 3); }
    wram::Ref<uint16_t> palette_offset() const { return wram::u16(at + 4); }
    wram::Ref<uint16_t> to_high() const { return wram::u16(at + 6); }
    uint32_t to() const { return uint32_t(to_high()) << 8 | to_low(); }

    void step() const;
};

// CC:E90F  A channel that gets brighter waits until the fade is so far that it arrives at the end of it.
uint8_t step_channel(uint8_t now, uint8_t to, uint8_t step, uint8_t left) {
    if (now < to) {
        if (to - now < left) return now;
        return now + step < kChannelMax ? now + step : to;
    }
    return now - step >= 0 && now != to ? now - step : to;
}

// CC:E88A
uint16_t step_colour(uint16_t now, uint16_t to, uint8_t step, uint8_t left) {
    uint16_t colour = 0;
    for (int shift = 0; shift < 15; shift += 5)
        colour |= step_channel(now >> shift & kChannelMax, to >> shift & kChannelMax, step, left) << shift;
    return colour;
}

// CC:E7D4
void Fade::step() const {
    const uint8_t pace = speed() & 0x0F;
    if (rom::fade_frame_mask(pace) & wram::u8(wram::addr::BossFrameCount)) return;
    const uint8_t by = rom::fade_step(pace);
    const uint32_t shown = kShownColours + palette_offset();
    const bool done = left() < by;
    left() = done ? 0 : left() - by;
    if (done) flags() &= uint8_t(~kOn);
    for (int i = 0; i < kColours; i++) {
        const uint16_t target = wram::rom16(to() + 2 * i);
        auto colour = wram::u16(shown + 2 * i);
        colour = done ? target : step_colour(colour, target, by, left());
    }
}

}  // namespace

void reset() {
    for (int n = 0; n < kPalettes; n++) {
        const Fade fade(n);
        wram::u16(fade.at) = 0;
        wram::u16(fade.at + 2) = 0;
        fade.to_high() = 0;
        fade.palette_offset() = 2 * kColours * n;
    }
}

void start(uint8_t palette, uint32_t to, uint8_t speed) {
    const Fade fade(palette & 0x0F);
    fade.to_low() = uint8_t(to);
    fade.speed() = speed;
    fade.left() = kFirstSteps;
    fade.flags() = kOn;
    fade.to_high() = uint16_t(to >> 8);
}

void step() {
    for (int n = 0; n < kPalettes; n++) {
        const Fade fade(n);
        if (!(fade.flags() & kOn)) continue;
        fade.flags() = kOn;
        fade.step();
    }
}

}  // namespace palette_fades

static void fades_done() { dead_scratch_poison(DEAD_PALETTE_FADES); SetM8(0); Ret_RTL(); }
extern "C" void PaletteFades_Reset(void) { palette_fades::reset(); fades_done(); }      // CC:E95E
extern "C" void PaletteFades_Step(void) { palette_fades::step(); fades_done(); }        // CC:E7AF
// CC:E998  A: the palette, Y: the speed, [$6A]: the colours. The screens go on with the last word stored.
extern "C" void PaletteFades_Start(void) {
    const uint32_t to = wram::ptr24(0x6A);
    palette_fades::start(uint8_t(g_cpu->a), to, uint8_t(g_cpu->y));
    SetM8(0);
    g_cpu->a = uint16_t(to >> 8);
    SetNZ16(g_cpu->x);
    SetFlag(FC, 0);
    Ret_RTL();
}
