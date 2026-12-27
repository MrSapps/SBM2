// The rules around the players: see match.hpp.
#include "match.hpp"

#include <utility>

#include "objects.hpp"
#include "player.hpp"
#include "sound.hpp"
#include "tiles.hpp"
#include "wram.hpp"
#include "shared_constants.hpp"

namespace match {
namespace {

using player::Player;

// GameModeFlags.
constexpr uint16_t kDemo = 0x1000, kTeamBattle = 0x2000, kOver = 0x4000;
constexpr uint16_t kCloseFrames = 0x100, kDemoCloseFrames = 0x10;

// Player fields.
constexpr uint16_t kLocked = 0x0001;                  // ObjectRecord::status
constexpr uint16_t kGolden = 0x0100;                  // ObjectRecord::flags
constexpr uint16_t kLeftStage = 0x4000;               // ObjectRecord::mode
constexpr uint16_t kGoldenAnimation = 2;

Player player_at(int n) { return Player::numbered(uint8_t(n)); }
bool is_dead(int n) { return player_at(n)->state & player::state::Dying; }
bool is_locked(int n) { return player_at(n)->status & kLocked; }
uint16_t mode() { return g_state->mode.flags; }

void swap_bytes(const Player &a, const Player &b, PlayerKit::Count field) {
    const uint8_t kept = a->kit.*field;
    a->kit.*field = b->kit.*field;
    b->kit.*field = kept;
}

void meet(int n, int other, uint16_t pair) {
    if (is_dead(other) || is_locked(other)) return;
    const Player a = player_at(n), b = player_at(other);
    auto &meetings = g_state->battle.meetings;
    if (a->cell != b->cell) {
        meetings &= uint16_t(~pair);
        return;
    }
    if (meetings & pair) return;
    meetings |= pair;
    swap_bytes(a, b, &PlayerKit::disease);
    swap_bytes(a, b, &PlayerKit::skulls);
    a.apply_disease();
    b.apply_disease();
}

// C0:0A27  The bell after the last second.
void count_down_bell() {
    const uint16_t left = g_state->clock.runs;
    if (left != 0 && left != 0xFFFF) --g_state->clock.runs;
}

// Whether the demo ends now: a button, or its time is up.
bool demo_ends() {
    return (mode() & kDemo) && (g_state->pads.buttons[0] || --g_state->demo.frames == 0);
}

void close_battle(uint16_t frames) {
    g_state->mode.flags |= kOver;
    g_state->stage.over = 0x8000;
    g_state->mode.frames_to_close = frames;
}

bool team_is_dead(int team) { return is_dead(team * 2) && is_dead(team * 2 + 1); }

int players_dead() {
    int dead = 0;
    for (int n = 0; n < kPlayers; n++) dead += is_dead(n);
    return dead;
}

}  // namespace

void reset() {
    g_state->battle.options.champion = kNobody;
    g_state->player.continues = 0;
    sound::play(sound::Effect::Silence);
    g_state->player.score_hundreds = 0;
}

void crown_last_winner() {
    if (!(mode() & game_mode::Battle) || (mode() & kTeamBattle) || !g_state->battle.options.golden_bomber) return;
    const uint16_t last = g_state->battle.options.champion | 0x80;
    const uint16_t object = uint16_t(last << 8 | last >> 8);   // the player's record
    g_state->battle.options.champion = object;
    if (object == kNobody) return;
    const Player p(object);
    p->flags |= kGolden;
    p->animation = kGoldenAnimation;
}

void swap_diseases() {
    if (!(mode() & game_mode::Battle)) return;
    uint16_t pair = 1;
    for (int n = 0; n < kPlayers - 1; n++) {
        const bool meets = !is_dead(n) && !is_locked(n);
        for (int other = n + 1; other < kPlayers; other++, pair <<= 1)
            if (meets) meet(n, other, pair);
    }
}

void check_battle_over() {
    if (mode() & kOver) {
        --g_state->mode.frames_to_close;
        return;
    }
    if (demo_ends()) return close_battle(kDemoCloseFrames);
    count_down_bell();
    const bool over = mode() & kTeamBattle ? team_is_dead(0) || team_is_dead(1) : players_dead() >= kPlayers - 1;
    if (over) close_battle(kCloseFrames);
}

void check_stage_over() {
    const Player p = player_at(0);
    if (demo_ends() || (p->mode & kLeftStage)) {
        auto &frames = g_state->stage.leaving_frames;
        if (frames > 1) {
            --frames;
            return;
        }
    } else {
        count_down_bell();
        if (!is_dead(0) || p->timer != kAnimationOver) return;
    }
    g_state->mode.flags |= kOver;
}

void find_winner() {
    if (!(mode() & game_mode::Battle)) return;
    uint16_t winner = kNobody;
    if (mode() & kTeamBattle) {
        for (int team = 1; team >= 0; team--)
            if (!team_is_dead(team)) winner = uint16_t(team);
    } else {
        for (int n = kPlayers - 1; n >= 0; n--)
            if (!is_dead(n)) winner = uint16_t(n);
    }
    g_state->battle.winner = winner;
}

}  // namespace match
