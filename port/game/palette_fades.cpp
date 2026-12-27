#include "palette_fades.hpp"

#include <algorithm>
#include <iterator>

#include "wram.hpp"
#include "data.hpp"

namespace rom {
namespace {
// By the fade's speed: how much a channel changes in a step, and which frames have one.
inline uint8_t fade_step(uint8_t speed) { return wram::rom8(data::at(data::Name::PaletteFadeStep) + speed); }
inline uint8_t fade_frame_mask(uint8_t speed) { return wram::rom8(data::at(data::Name::PaletteFadeFrameMask) + speed); }
}  // namespace
}  // namespace rom

namespace palette_fades {
namespace {

constexpr uint8_t kChannelMax = 0x1F, kFirstSteps = 0x20;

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
void step(ColourFade &fade, uint16_t *colours) {
    const uint8_t pace = fade.speed & 0x0F;
    if (rom::fade_frame_mask(pace) & g_state->boss.frames) return;
    const uint8_t by = rom::fade_step(pace);
    const bool done = fade.left < by;
    fade.left = done ? 0 : fade.left - by;
    if (done) fade.running = false;
    for (int i = 0; i < 16; i++) colours[i] = done ? fade.to[i] : step_colour(colours[i], fade.to[i], by, fade.left);
}

ColourFade &begin(uint8_t palette, uint8_t speed) {
    ColourFade &fade = g_state->graphics.fades[palette & 0x0F];
    fade.speed = speed;
    fade.left = kFirstSteps;
    fade.running = true;
    return fade;
}

}  // namespace

void reset() {
    for (ColourFade &fade : g_state->graphics.fades) fade = {};
}

void start(uint8_t palette, uint32_t to, uint8_t speed) {
    ColourFade &fade = begin(palette, speed);
    for (uint32_t i = 0; i < 16; i++) fade.to[i] = wram::rom16(to + 2 * i);
}

void start(uint8_t palette, const uint16_t (&to)[16], uint8_t speed) {
    std::copy(std::begin(to), std::end(to), begin(palette, speed).to);
}

void step() {
    GraphicsState &graphics = g_state->graphics;
    for (int n = 0; n < 16; n++)
        if (graphics.fades[n].running) step(graphics.fades[n], graphics.colours + 16 * n);
}

}  // namespace palette_fades
