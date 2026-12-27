// The players as a stage or a battle starts: see stage_start.hpp.
#include "stage_start.hpp"

#include "player.hpp"
#include "tiles.hpp"
#include "wram.hpp"
#include "wram_names.hpp"
#include "shared_constants.hpp"
#include "data.hpp"

using player::Player;

namespace rom {
namespace {
// Of a battle: four players' x and y.
inline uint32_t start_places(bool teams, bool small_arena) {
    return teams ? (small_arena ? data::at(data::Name::StartPlacesTeamsSmallArena) : data::at(data::Name::StartPlacesTeams)) : (small_arena ? data::at(data::Name::StartPlacesSmallArena) : data::at(data::Name::StartPlaces));
}
// Which of the player's fields a prize of the lottery changes.
inline uint8_t prize_field(uint16_t prize, int n) { return wram::rom8(data::at(data::Name::PlayerStartPrizeField) + 4u * prize + 2u * n); }
}  // namespace
}  // namespace rom

namespace stage {
namespace {

uint16_t &mode() { return g_state->mode.flags; }
uint16_t current_stage() { return g_state->stage.number; }

void give(const Player &p, uint8_t level, uint8_t bombs, uint8_t flames) {
    p->kit.speeds = p->kit.level = level;
    p->kit.bombs = p->kit.bombs_left = bombs;
    p->kit.flames = p->kit.range = flames;
}

// C0:1D7A, C0:1D63
void clear_field() {
    for (BombRecord &bomb : g_state->bombs.records) bomb = {};
    for (DissolvingCell &cell : g_state->field.dissolving) cell = {};
    for (AnimatedFloor &cell : g_state->field.animated) cell = {};
}

// C1:0245  The demo is a battle of four computer players.
void set_up_demo() {
    constexpr uint16_t kDemoLength = 0x0F00;
    g_state->demo.frames = kDemoLength;
    for (uint8_t n = 0; n < kPlayers; n++) {
        const Player p = Player::numbered(n);
        give(p, 1, 1, 1);
        p->kit.bomb_kind = 0;
        p->kit.serial &= 0xFF00;
        p->flags = p->flags | player::flag::Computer;
    }
}

// ---- a stage ----

constexpr uint16_t kHasKeptKit = 0x8000;

// C1:3B9B  A game that starts from a password late in it gives more.
void take_kit(const Player &p) {
    constexpr uint16_t kLateStart = 5;
    if (g_state->player.continues & kHasKeptKit) {
        p->kit = g_state->player.kept_kit;
        return;
    }
    g_state->player.continues = g_state->player.continues | kHasKeptKit;
    if (g_state->password.index < kLateStart) return give(p, 1, 1, 0);
    give(p, 2, 6, 5);
    p->kit.bomb_kind = 1;
    p->kit.gloves = 1;
}

}  // namespace

void face_the_boss(const Player &p) {
    constexpr uint16_t kLevel = 0x0F, kFirstBossLevel = 6, kStandingUp = 0x1C;
    if ((current_stage() & kLevel) < kFirstBossLevel) return;
    p->animation_set = kStandingUp;
    p->control = (p->control | player::ctrl::NewAnimation) & player::ctrl::Mask;
    p->timer = 0;
    p->pad = 0;
    p->flags = p->flags & uint16_t(~player::flag::Flashing);
}

namespace {

// C1:3A7C  To the middle of the cell it starts in.
void place_at_start(const Player &p) {
    constexpr uint16_t kHalfCell = 8;
    const uint32_t record = window_record();
    const uint16_t x = uint16_t(wram::rom16(record) + kHalfCell - g_state->scroll.stage_x);
    const uint16_t y = uint16_t(wram::rom16(record + 2) + kHalfCell - g_state->scroll.stage_y);
    p->x = x;
    g_state->scroll.seen_x = x;
    p->y = y;
    g_state->scroll.seen_y = y;
}

// The other three are not there.
void put_away(const Player &p) {
    constexpr uint16_t kNowhere = 0x1FF;
    p->timer = kAnimationOver;
    p->x = kNowhere;
    p->y = kNowhere;
}

// ---- a battle ----

constexpr uint16_t kSlotKind = player::flag::Computer | 0x0002;     // of ObjectRecord::flags
constexpr uint16_t kNobody = 0x0002;                                // ... an empty slot

// C0:190D
void give_battle_kit(const Player &p) {
    constexpr uint16_t kPowerArena = 4;               // everybody has nearly everything
    const bool power = current_stage() == kPowerArena;
    if (power) give(p, 2, 6, 6);
    else give(p, 1, 1, 1);
    p->kit.unused_3 = 0;
    p->kit.bomb_kind = 0;
    if (power) {
        p->kit.gloves = 1;
        p->kit.kicks = 1;
    } else {
        p->kit.flames_kept = 1;
    }
}

// C0:19CB  The golden bomber starts with what it won.
void award_prize() {
    constexpr uint16_t kNoWinner = 0xFFFF, kDoublePrizes = 2, kSetback = 5;   // (a setback takes two away)
    if (!g_state->battle.options.golden_bomber || g_state->battle.options.champion == kNoWinner) return;
    const Player winner(g_state->battle.options.champion);
    const uint16_t prize = g_state->battle.options.prize;
    const int fields = prize < kDoublePrizes || prize == kSetback ? 2 : 1;
    for (int n = 0; n < fields; n++) {
        uint8_t &count = winner->kit.numbered(rom::prize_field(prize, n));
        if (prize == kSetback) --count;
        else ++count;
    }
}

// C0:1A38, C0:1AF3
void place_at_corners() {
    constexpr uint16_t kSmallArena = 5;
    uint32_t place = rom::start_places(mode() & game_mode::TeamBattle, current_stage() == kSmallArena);
    for (uint8_t n = 0; n < kPlayers; n++, place += 4) {
        Player::numbered(n)->x = wram::rom16(place);
        Player::numbered(n)->y = wram::rom16(place + 2);
    }
}

// A person, a computer player or nobody, as the menu has it.
void take_slot(uint8_t n) {
    constexpr uint16_t kOffScreen = 0x2000, kBelowScreen = 0xF0;
    const Player p = Player::numbered(n);
    p->kit.serial &= 0xFF00;
    p->kit.bomb_kind = 0;
    p->computer_level = g_state->battle.options.level_of_computers;
    p->flags = uint16_t((p->flags & ~kSlotKind) | g_state->battle.options.played_by[n]);
    if (!(p->flags & kNobody)) return;
    p->state = p->state | player::state::Live | kOffScreen | player::state::Dying;
    p->x = 0;
    p->y = kBelowScreen;
}

}  // namespace

void place_player() {
    const Player p = Player::numbered(0);
    const bool demo = mode() & game_mode::Demo;
    clear_field();
    if (demo) mode() = game_mode::Battle | game_mode::Demo;
    take_kit(p);
    face_the_boss(p);
    place_at_start(p);
    if (demo) return set_up_demo();
    p->kit.serial &= 0xFF00;
    p->facing = 0;
    p->flags = p->flags & uint16_t(~kSlotKind);
    for (uint8_t n = 1; n < kPlayers; n++) put_away(Player::numbered(n));
}

void place_players_for_battle() {
    const bool demo = mode() & game_mode::Demo;
    clear_field();
    if (demo) mode() = game_mode::Battle | game_mode::Demo;
    for (uint8_t n = 0; n < kPlayers; n++) give_battle_kit(Player::numbered(n));
    award_prize();
    place_at_corners();
    if (demo) return set_up_demo();
    for (uint8_t n = 0; n < kPlayers; n++) take_slot(n);
}

// A player that died keeps its bombs and flames only. Diseases and the bombs that are out are not kept.
void keep_kit() {
    const Player p = Player::numbered(0);
    PlayerKit &kept = g_state->player.kept_kit;
    if (p->state & player::state::Dying) {
        kept = {};
        kept.speeds = 1;
        kept.bombs = p->kit.bombs;
        kept.flames = p->kit.flames;
    } else {
        kept = p->kit;
        kept.flames_kept = 0;
        kept.disease = 0;
        kept.serial = 0;
        kept.placed = kept.press_count = 0;
        kept.disease_clock = 0;
    }
    kept.level = kept.speeds;
    kept.bombs_left = kept.bombs;
    kept.range = kept.flames;
}

}  // namespace stage
