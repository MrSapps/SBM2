// The control pads: see pads.hpp.
#include "pads.hpp"

#include "boss_engine.hpp"
#include "player.hpp"
#include "tiles.hpp"
#include "state.hpp"
#include "shared_constants.hpp"

namespace core {
namespace {

// Buttons.
constexpr uint16_t kLeftRight = 0x0300, kUpDown = 0x0C00, kAllButtons = 0xFFF0;

constexpr uint16_t kFrozen = 0x0001;                          // player flag and status bit

Input g_input;

uint16_t &buttons(int pad) { return g_state->pads.buttons[pad]; }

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
        g_state->pads.plugged[i] = g_input.plugged[i];
    }
}

// A boss's scene holds buttons for player 1, once.
void Pads::apply_script() {
    if (!BossEngine::running() || !g_state->boss.forced_pad) return;
    buttons(0) = g_state->boss.forced_pad & kAllButtons;
    g_state->boss.forced_pad = 0;
}

void Pads::give_to_player(int n) {
    using namespace player;
    const Player p = Player::numbered(uint8_t(n));
    if (p->state & state::Dying) return;
    if ((p->flags & kFrozen) || (p->status & kFrozen)) return;
    if (!g_state->pads.plugged[n]) return;
    buttons(n) = without_opposites(buttons(n));
    p->pad = buttons(n);
}

void Pads::update() {
    read();
    apply_script();
    const int players = g_state->mode.flags & game_mode::Battle ? kPlayers : 1;
    for (int n = 0; n < players; n++) give_to_player(n);
}

}  // namespace core
