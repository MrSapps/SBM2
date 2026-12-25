// The players as a stage or a battle starts: see stage_start.hpp.
#include "stage_start.hpp"

#include "dead_scratch.h"
#include "player.hpp"
#include "tiles.hpp"
#include "wram.hpp"
#include "wram_names.hpp"

namespace addr = wram::addr;
namespace off = player::off;
using player::Player;

namespace rom {
namespace {
// Of a battle: four players' x and y.
inline uint32_t start_places(bool teams, bool small_arena) {
    return teams ? (small_arena ? 0xC5E54C : 0xC5E53C) : (small_arena ? 0xC5E52C : 0xC5E51C);
}
// Which of the player's fields a prize of the lottery changes.
inline uint8_t prize_field(uint16_t prize, int n) { return wram::rom8(0xC5D5C2u + 4u * prize + 2u * n); }
}  // namespace
}  // namespace rom

namespace stage {
namespace {

constexpr uint8_t kPlayers = 4;
constexpr uint32_t kStartX = 0x7E5D38, kStartY = 0x7E5D3A;

// Player fields. What it owns lies in 16 bytes, what it has at the moment (a disease may change it) in the
// next 16.
constexpr uint16_t kKit = off::OwnLevel, kKitWords = 16, kNow = 0x10;
constexpr uint16_t kFlames = 0xE2, kFlamesKept = 0xE4;
constexpr uint16_t kX = 0x10, kY = 0x18, kAnimationTimer = 0x0C, kComputerLevel = 0xD2;
constexpr uint16_t kGloves = 0xFE, kKicks = 0xFF;

wram::Ref<uint16_t> mode() { return wram::u16(addr::GameModeFlags); }
uint16_t current_stage() { return wram::u16(addr::CurrentStage); }

void give(const Player &p, uint8_t level, uint8_t bombs, uint8_t flames) {
    for (uint16_t set : {uint16_t(0), kNow}) {
        p.u8(off::OwnLevel + set) = level;
        p.u8(off::MaxBombs + set) = bombs;
        p.u8(kFlames + set) = flames;
    }
}

// C0:1D7A, C0:1D63
void clear_field() {
    constexpr uint32_t kDissolvingBlocks = 0x7F0000, kAnimatedCells = 0x7E3D88;
    constexpr int kBombs = 40, kWords = 0x100;
    for (int n = 0; n < kBombs; n++) wram::u16(addr::Bombs + n * 0x100) = 0;
    for (int n = 0; n < kWords; n++) {
        wram::u16(kDissolvingBlocks + 2 * n) = 0xFFFF;
        wram::u16(kAnimatedCells + 2 * n) = 0xFFFF;
    }
}

// C1:0245  The demo is a battle of four computer players.
void set_up_demo() {
    constexpr uint32_t kDemoFrames = 0x7E5C6C;
    constexpr uint16_t kDemoLength = 0x0F00;
    wram::u16(kDemoFrames) = kDemoLength;
    for (uint8_t n = 0; n < kPlayers; n++) {
        const Player p = Player::numbered(n);
        give(p, 1, 1, 1);
        p.u8(off::BombKind) = 0;
        p.u8(off::Serial) = 0;
        p.u16(off::Flags) = p.u16(off::Flags) | player::flag::Computer;
    }
}

// ---- a stage ----

constexpr uint32_t kKeptKit = 0x7E5ECE;
constexpr uint32_t kContinues = 0x7E5DCC;
constexpr uint16_t kHasKeptKit = 0x8000;
wram::Ref<uint8_t> kept(uint16_t field) { return wram::u8(kKeptKit + field - kKit); }
wram::Ref<uint16_t> kept_word(uint16_t n) { return wram::u16(kKeptKit + 2 * n); }

// C1:3B9B  A game that starts from a password late in it gives more.
void take_kit(const Player &p) {
    constexpr uint16_t kLateStart = 5;
    if (wram::u16(kContinues) & kHasKeptKit) {
        for (uint16_t n = 0; n < kKitWords; n++) p.u16(kKit + 2 * n) = kept_word(n);
        return;
    }
    wram::u16(kContinues) = wram::u16(kContinues) | kHasKeptKit;
    if (wram::u16(addr::PasswordIndex) < kLateStart) return give(p, 1, 1, 0);
    give(p, 2, 6, 5);
    p.u8(off::BombKind) = 1;
    p.u8(kGloves) = 1;
}

// C1:3ACC  Before a boss it stands still.
void face_the_boss(const Player &p) {
    constexpr uint16_t kLevel = 0x0F, kFirstBossLevel = 6, kStandingUp = 0x1C;
    if ((current_stage() & kLevel) < kFirstBossLevel) return;
    p.u16(off::Sprite) = kStandingUp;
    p.u16(off::Ctrl) = (p.u16(off::Ctrl) | player::ctrl::NewAnimation) & player::ctrl::Mask;
    p.u16(kAnimationTimer) = 0;
    p.u16(off::Pad) = 0;
    p.u16(off::Flags) = p.u16(off::Flags) & uint16_t(~player::flag::Flashing);
}

// C1:3A7C  To the middle of the cell it starts in.
void place_at_start(const Player &p) {
    constexpr uint16_t kHalfCell = 8;
    const uint32_t record = window_record();
    const uint16_t x = uint16_t(wram::rom16(record) + kHalfCell - wram::u16(addr::StageOriginX));
    const uint16_t y = uint16_t(wram::rom16(record + 2) + kHalfCell - wram::u16(addr::StageOriginY));
    p.u16(kX) = x;
    wram::u16(kStartX) = x;
    p.u16(kY) = y;
    wram::u16(kStartY) = y;
}

// The other three are not there.
void put_away(const Player &p) {
    constexpr uint16_t kAnimationOver = 0x0FFF, kNowhere = 0x1FF;
    p.u16(kAnimationTimer) = kAnimationOver;
    p.u16(kX) = kNowhere;
    p.u16(kY) = kNowhere;
}

// ---- a battle ----

constexpr uint16_t kSlotKind = player::flag::Computer | 0x0002;     // of off::Flags
constexpr uint16_t kNobody = 0x0002;                                // ... an empty slot

// C0:190D
void give_battle_kit(const Player &p) {
    constexpr uint16_t kPowerArena = 4;               // everybody has nearly everything
    constexpr uint16_t kUnused = 0xE3;
    const bool power = current_stage() == kPowerArena;
    if (power) give(p, 2, 6, 6);
    else give(p, 1, 1, 1);
    p.u8(kUnused) = 0;
    p.u8(off::BombKind) = 0;
    if (power) {
        p.u8(kGloves) = 1;
        p.u8(kKicks) = 1;
    } else {
        p.u8(kFlamesKept) = 1;
    }
}

// C0:19CB  The golden bomber starts with what it won.
void award_prize() {
    constexpr uint32_t kLotteryWon = 0x7E5C5C, kLastWinner = 0x7E5C3C, kPrize = 0x7E5C42;
    constexpr uint16_t kNoWinner = 0xFFFF, kDoublePrizes = 2, kSetback = 5;   // (a setback takes two away)
    if (!wram::u16(kLotteryWon) || wram::u16(kLastWinner) == kNoWinner) return;
    const Player winner(wram::u16(kLastWinner));
    const uint16_t prize = wram::u16(kPrize);
    const int fields = prize < kDoublePrizes || prize == kSetback ? 2 : 1;
    for (int n = 0; n < fields; n++) {
        auto field = winner.u8(rom::prize_field(prize, n));
        if (prize == kSetback) --field;
        else ++field;
    }
}

// C0:1A38, C0:1AF3
void place_at_corners() {
    constexpr uint16_t kSmallArena = 5;
    uint32_t place = rom::start_places(mode() & game_mode::TeamBattle, current_stage() == kSmallArena);
    for (uint8_t n = 0; n < kPlayers; n++, place += 4) {
        Player::numbered(n).u16(kX) = wram::rom16(place);
        Player::numbered(n).u16(kY) = wram::rom16(place + 2);
    }
}

// A person, a computer player or nobody, as the menu has it.
void take_slot(uint8_t n) {
    constexpr uint32_t kSlots = 0x7E5C4C, kLevelOfComputers = 0x7E5C58;
    constexpr uint16_t kOffScreen = 0x2000, kBelowScreen = 0xF0;
    const Player p = Player::numbered(n);
    p.u8(off::Serial) = 0;
    p.u8(off::BombKind) = 0;
    p.u16(kComputerLevel) = wram::u16(kLevelOfComputers);
    p.u16(off::Flags) = uint16_t((p.u16(off::Flags) & ~kSlotKind) | wram::u16(kSlots + 2 * n));
    if (!(p.u16(off::Flags) & kNobody)) return;
    p.u16(off::State) = p.u16(off::State) | player::state::Live | kOffScreen | player::state::Dying;
    p.u16(kX) = 0;
    p.u16(kY) = kBelowScreen;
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
    p.u8(off::Serial) = 0;
    p.u16(off::Facing) = 0;
    p.u16(off::Flags) = p.u16(off::Flags) & uint16_t(~kSlotKind);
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
    constexpr uint16_t kDropped[] = {kFlamesKept, off::Kind, off::Serial, 0xF7, off::Placed, 0xF9, 0xFC, 0xFD};
    const Player p = Player::numbered(0);
    const bool died = p.u16(off::State) & player::state::Dying;
    for (uint16_t n = 0; n < kKitWords; n++) kept_word(n) = died ? uint16_t(0) : uint16_t(p.u16(kKit + 2 * n));
    if (died) {
        kept(off::OwnLevel) = 1;
        kept(off::MaxBombs) = p.u8(off::MaxBombs);
        kept(kFlames) = p.u8(kFlames);
    }
    for (uint16_t field : {off::OwnLevel, off::MaxBombs, kFlames}) kept(field + kNow) = kept(field);
    if (!died) for (uint16_t field : kDropped) kept(field) = 0;
}

}  // namespace stage

static void players_placed() { dead_scratch_poison(DEAD_STAGE_START); SetM8(0); Ret_RTL(); }
extern "C" void Stage_PlacePlayer(void) { stage::place_player(); players_placed(); }                          // C1:3C17
extern "C" void Stage_PlacePlayersForBattle(void) { stage::place_players_for_battle(); players_placed(); }    // C0:1B9B
extern "C" void Stage_KeepKit(void) { stage::keep_kit(); players_placed(); }                                  // C1:3B07
