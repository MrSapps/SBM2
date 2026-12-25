// The rules around the players: see match.hpp.
#include "match.hpp"

#include <utility>

#include "dead_scratch.h"
#include "objects.hpp"
#include "player.hpp"
#include "sound.hpp"
#include "tiles.hpp"
#include "wram.hpp"

namespace match {
namespace {

namespace addr = wram::addr;
namespace off = player::off;
using player::Player;

constexpr int kPlayers = 4;

// GameModeFlags.
constexpr uint16_t kDemo = 0x1000, kTeamBattle = 0x2000, kOver = 0x4000;
constexpr uint32_t kFramesToClose = 0xBE;             // a battle that is over plays on for this long
constexpr uint16_t kCloseFrames = 0x100, kDemoCloseFrames = 0x10;

constexpr uint32_t kMeetings = 0x7E5C5E;              // a bit a pair of players: on one cell since the swap
constexpr uint32_t kGoldenBomberOption = 0x7E5C5C;
constexpr uint32_t kLastWinner = 0x7E5C3C;            // its number, $8n00 once it is crowned, or kNobody
constexpr uint32_t kWinner = 0x7E5C3E;
constexpr uint32_t kDemoFrames = 0x7E5C6C;
constexpr uint32_t kExitFrames = 0x7E5E5C;            // a stage that is left goes on for this long
constexpr uint32_t kPauseBlocked = 0x7E5E20;
constexpr uint32_t kContinues = 0x7E5DCC;             // (cleared with the score)

// Player fields.
constexpr uint16_t kOwnSpeed = 0xE0, kOwnRange = 0xE2, kDiseaseTime = 0xE9, kPressCount = 0xF9, kDiseaseClock = 0xFC;
constexpr uint16_t kLocked = 0x0001;                  // off::Status
constexpr uint16_t kGolden = 0x0100;                  // off::Flags
constexpr uint16_t kLeftStage = 0x4000;               // off::Mode
constexpr uint16_t kAnimationOver = 0x0FFF;
constexpr uint16_t kGoldenAnimation = 2;

// What a player suffers from (off::Kind). 1 and 2 change neither its bombs nor its speed.
enum Disease : uint8_t { Healthy = 0, NoBombs = 3, TooFast = 4, TooSlow = 5, OneSmallBomb = 6 };
constexpr uint8_t kSlowest = 0, kFastest = 6;

Player player_at(int n) { return Player(uint16_t(addr::Player1 + n * 0x100)); }
bool is_dead(int n) { return player_at(n).u16(off::State) & player::state::Dying; }
bool is_locked(int n) { return player_at(n).u16(off::Status) & kLocked; }
uint16_t mode() { return wram::u16(addr::GameModeFlags); }

// C0:01EE  A player's powers follow from what it collected and its disease.
void apply_disease(const Player &p) {
    p.u8(kPressCount) = 0;
    p.u16(kDiseaseClock) = 0;
    p.u16(off::Flags) &= uint16_t(~player::flag::Armed);

    const uint8_t disease = p.u8(off::Kind);
    switch (disease) {
    case 1:
    case TooFast:
        p.u8(off::Range) = p.u8(kOwnRange);
        p.u8(off::BombsLeft) = uint8_t(p.u8(off::MaxBombs) - p.u8(off::Placed));
        break;
    case NoBombs:
        p.u8(off::BombsLeft) = 0;
        break;
    case OneSmallBomb:
        p.u8(off::BombsLeft) = p.u8(off::Placed) ? 0 : 1;
        p.u8(off::Range) = 0;
        break;
    default:
        break;
    }
    p.u8(off::Level) = disease == TooSlow ? kSlowest : disease == TooFast ? kFastest : uint8_t(p.u8(kOwnSpeed));
    p.apply_input();
}

void swap_bytes(const Player &a, const Player &b, uint16_t field) {
    const uint8_t kept = a.u8(field);
    a.u8(field) = uint8_t(b.u8(field));
    b.u8(field) = kept;
}

void meet(int n, int other, uint16_t pair) {
    if (is_dead(other) || is_locked(other)) return;
    const Player a = player_at(n), b = player_at(other);
    auto meetings = wram::u16(kMeetings);
    if (a.u16(off::Cell) != b.u16(off::Cell)) {
        meetings &= uint16_t(~pair);
        return;
    }
    if (meetings & pair) return;
    meetings |= pair;
    swap_bytes(a, b, off::Kind);
    swap_bytes(a, b, kDiseaseTime);
    apply_disease(a);
    apply_disease(b);
}

// C0:0A27  The bell after the last second.
void count_down_bell() {
    const uint16_t left = wram::u16(addr::TimeNotUp);
    if (left != 0 && left != 0xFFFF) --wram::u16(addr::TimeNotUp);
}

// Whether the demo ends now: a button, or its time is up.
bool demo_ends() {
    return (mode() & kDemo) && (wram::u16(addr::Joy1Raw) || --wram::u16(kDemoFrames) == 0);
}

void close_battle(uint16_t frames) {
    wram::u16(addr::GameModeFlags) |= kOver;
    wram::u16(kPauseBlocked) = 0x8000;
    wram::u16(kFramesToClose) = frames;
}

bool team_is_dead(int team) { return is_dead(team * 2) && is_dead(team * 2 + 1); }

int players_dead() {
    int dead = 0;
    for (int n = 0; n < kPlayers; n++) dead += is_dead(n);
    return dead;
}

}  // namespace

void reset() {
    wram::u16(kLastWinner) = kNobody;
    wram::u16(kContinues) = 0;
    sound::play(sound::Effect::Silence);
    wram::u16(addr::ScoreHundreds) = 0;
}

void crown_last_winner() {
    if (!(mode() & game_mode::Battle) || (mode() & kTeamBattle) || !wram::u16(kGoldenBomberOption)) return;
    const uint16_t last = wram::u16(kLastWinner) | 0x80;
    const uint16_t object = uint16_t(last << 8 | last >> 8);   // the player's record
    wram::u16(kLastWinner) = object;
    if (object == kNobody) return;
    const Player p(object);
    p.u16(off::Flags) |= kGolden;
    p.u16(off::Anim) = kGoldenAnimation;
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
        --wram::u16(kFramesToClose);
        return;
    }
    if (demo_ends()) return close_battle(kDemoCloseFrames);
    count_down_bell();
    const bool over = mode() & kTeamBattle ? team_is_dead(0) || team_is_dead(1) : players_dead() >= kPlayers - 1;
    if (over) close_battle(kCloseFrames);
}

void check_stage_over() {
    const Player p = player_at(0);
    if (demo_ends() || (p.u16(off::Mode) & kLeftStage)) {
        auto frames = wram::u16(kExitFrames);
        if (frames > 1) {
            --frames;
            return;
        }
    } else {
        count_down_bell();
        if (!is_dead(0) || p.u16(Object::Timer) != kAnimationOver) return;
    }
    wram::u16(addr::GameModeFlags) |= kOver;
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
    wram::u16(kWinner) = winner;
}

}  // namespace match

// ---- hook adapters: the stage loops call them and load their own registers next ----

namespace {
void leave() {
    dead_scratch_poison(DEAD_MATCH);
    SetM8(0);
    Ret_RTL();
}
}  // namespace

extern "C" void Match_Reset(void) { match::reset(); leave(); }                         // C0:0D34
extern "C" void Match_CrownLastWinner(void) { match::crown_last_winner(); leave(); }   // C0:0B8A
extern "C" void Match_SwapDiseases(void) { match::swap_diseases(); leave(); }          // C0:05EA
extern "C" void Match_CheckBattleOver(void) { match::check_battle_over(); leave(); }   // C0:0A38
extern "C" void Match_CheckStageOver(void) { match::check_stage_over(); leave(); }     // C1:363E
