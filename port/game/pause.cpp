#include "pause.hpp"

#include <cstdint>

#include "flow.hpp"
#include "hud.hpp"
#include "pads.hpp"
#include "sound.hpp"
#include "tiles.hpp"
#include "state.hpp"
#include "wram_names.hpp"

namespace pause {
namespace {

// Bit 0: the game is held. Bit 7 and down, a pad each: its start button was down when last seen.
constexpr uint16_t kHeld = 0x0001, kPad1Down = 0x0080;
constexpr uint16_t kBrightEnough = 8;

// True when the pad's start button has just gone down. A pad that isn't there changes nothing.
bool start_pressed(int pad) {
    constexpr uint16_t kNoPad = 0xFFFF, kStart = 0x1000;
    if (!g_state->pads.plugged[pad]) return false;
    const uint16_t buttons = g_state->pads.buttons[pad], down = kPad1Down >> pad;
    if (buttons == kNoPad) return false;
    if (!(buttons & kStart)) {
        g_state->pause.latch &= uint16_t(~down);
        return false;
    }
    if (g_state->pause.latch & down) return false;
    g_state->pause.latch |= down;
    return true;
}

// The first pad that says so is enough: the ones after it aren't looked at.
bool any_start_pressed() {
    for (int pad = 0; pad < kMostPads; pad++)
        if (start_pressed(pad)) return true;
    return false;
}

bool can_pause() {
    return !(g_state->mode.flags & game_mode::Demo)
        && (g_state->frame.brightness & 0x0F) >= kBrightEnough
        && !g_state->pause.locked && !g_state->player.held;
}

// Looks at the pads. True while the game is held.
bool is_held() {
    if (!can_pause()) return false;
    if (any_start_pressed()) {
        g_state->pause.latch ^= kHeld;
        sound::play(sound::Effect::PauseToggled);
    }
    return g_state->pause.latch & kHeld;
}

}  // namespace

void check() {
    if (is_held()) flow::next_frame(flow::Step::Paused);
}

void go_on() {
    hud::PauseText::draw();
    core::Pads::update();
    check();
}

}  // namespace pause
