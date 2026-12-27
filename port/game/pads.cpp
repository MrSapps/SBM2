// The control pads: see pads.hpp.
#include "pads.hpp"

#include "player.hpp"
#include "tiles.hpp"
#include "wram.hpp"
#include "shared_constants.hpp"

namespace core {
namespace {

namespace addr = wram::addr;

// Direct page: a word of buttons a pad ($C3-$CC) and a byte that says whether it is plugged in ($CD-$D1).
constexpr uint32_t kButtons = 0xC3, kPlugged = 0xCD;
constexpr uint8_t kStandardPad = 0x01;

// Buttons.
constexpr uint16_t kLeftRight = 0x0300, kUpDown = 0x0C00, kAllButtons = 0xFFF0;

constexpr uint16_t kFrozen = 0x0001;                          // player flag and status bit

Input g_input;

wram::Ref<uint16_t> buttons(int pad) { return wram::u16(kButtons + pad * 2u); }

// Holding two opposite directions counts as holding neither.
uint16_t without_opposites(uint16_t held) {
    if ((held & kLeftRight) == kLeftRight) held &= uint16_t(~kLeftRight);
    if ((held & kUpDown) == kUpDown) held &= uint16_t(~kUpDown);
    return held;
}

}  // namespace

void Pads::hold(const Input &input) { g_input = input; }

void Pads::read() {
    for (int i = 0; i < Input::kPads; i++) {
        buttons(i) = g_input.held[i];
        wram::u8(kPlugged + i) = g_input.plugged[i] ? kStandardPad : 0;
    }
}

// A boss's scene holds buttons for player 1, once.
void Pads::apply_script() {
    if (!wram::u16(addr::BossObj) || !wram::u16(addr::BossForcedPad)) return;
    buttons(0) = wram::u16(addr::BossForcedPad) & kAllButtons;
    wram::u16(addr::BossForcedPad) = 0;
}

void Pads::give_to_player(int n) {
    using namespace player;
    const Player p(uint16_t(addr::Player1 + n * 0x100));
    if (p.u16(off::State) & state::Dying) return;
    if ((p.u16(off::Flags) & kFrozen) || (p.u16(off::Status) & kFrozen)) return;
    if (wram::u8(kPlugged + n) != kStandardPad) return;
    buttons(n) = without_opposites(buttons(n));
    p.u16(off::Pad) = buttons(n);
}

void Pads::update() {
    read();
    apply_script();
    const int players = wram::u16(addr::GameModeFlags) & game_mode::Battle ? kPlayers : 1;
    for (int n = 0; n < players; n++) give_to_player(n);
}

}  // namespace core
