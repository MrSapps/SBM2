#include "pause.hpp"

#include <cstdint>

#include "flow.hpp"
#include "hud.hpp"
#include "pads.hpp"
#include "sound.hpp"
#include "tiles.hpp"
#include "wram.hpp"
#include "wram_names.hpp"

namespace pause {
namespace {

// Bit 0: the game is held. Bit 7 and down, a pad each: its start button was down when last seen.
constexpr uint32_t kLatch = 0x7E5E36;
constexpr uint16_t kHeld = 0x0001, kPad1Down = 0x0080;
constexpr uint32_t kPauseLock = 0x7E5E3A;              // the player is on the way out
constexpr uint16_t kBrightEnough = 8;

// True when the pad's start button has just gone down. A pad that isn't there changes nothing.
bool start_pressed(int pad) {
    constexpr uint32_t kButtons = 0xC3, kPlugged = 0xCD;
    constexpr uint8_t kPluggedMask = 0x1F, kStandardPad = 0x01;
    constexpr uint16_t kNoPad = 0xFFFF, kStart = 0x1000;
    if ((wram::u8(kPlugged + pad) & kPluggedMask) != kStandardPad) return false;
    const uint16_t buttons = wram::u16(kButtons + 2 * pad), down = kPad1Down >> pad;
    if (buttons == kNoPad) return false;
    if (!(buttons & kStart)) {
        wram::u16(kLatch) &= uint16_t(~down);
        return false;
    }
    if (wram::u16(kLatch) & down) return false;
    wram::u16(kLatch) |= down;
    return true;
}

// The first pad that says so is enough: the ones after it aren't looked at.
bool any_start_pressed() {
    constexpr uint32_t kMultitap = 0xC2;
    constexpr uint8_t kInPort2 = 0x40;
    const int pads = wram::u8(kMultitap) & kInPort2 ? 5 : 2;
    for (int pad = 0; pad < pads; pad++)
        if (start_pressed(pad)) return true;
    return false;
}

bool can_pause() {
    return !(wram::u16(wram::addr::GameModeFlags) & game_mode::Demo)
        && (wram::u8(wram::addr::Brightness) & 0x0F) >= kBrightEnough
        && !wram::u16(kPauseLock) && !wram::u16(wram::addr::PlayerCutsceneLock);
}

// Looks at the pads. True while the game is held.
bool is_held() {
    if (!can_pause()) return false;
    if (any_start_pressed()) {
        wram::u16(kLatch) ^= kHeld;
        sound::play(sound::Effect::PauseToggled);
    }
    return wram::u16(kLatch) & kHeld;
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
