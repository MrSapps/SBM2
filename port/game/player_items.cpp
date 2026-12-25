// What a player has collected, and how it loses it (player.hpp): a bomb that hits the player knocks
// skulls and other items out of it.
#include "dead_scratch.h"
#include "player.hpp"
#include "rom.hpp"
#include "sound.hpp"
#include "thrown.hpp"
#include "tiles.hpp"

namespace player {
namespace {

// How many of each it has collected (bytes), next to what it makes of them (off::Level, BombsLeft, Range).
constexpr uint16_t kSpeeds = 0xE0, kBombs = off::MaxBombs, kFlames = 0xE2, kFlamesKept = 0xE4;
constexpr uint16_t kPierceBombs = 0xE5, kRemoteBombs = 0xE6, kPowerBombs = 0xE7, kJellyBombs = 0xE8, kSkulls = 0xE9;
constexpr uint16_t kFullFlames = 0xF4;            // while there is one, kFlamesKept holds the flames it covers
constexpr uint16_t kBombPass = 0xFA, kBlockPass = 0xFB, kGloves = 0xFE, kKicks = 0xFF;

constexpr uint32_t kThirdRandom = 0x0404;
constexpr uint32_t kCurrentStage = 0x1A;
constexpr uint16_t kStageKeepsSpeed = 8;          // the battle stage nobody loses speed in
constexpr uint16_t kStageKeepsThings = 7;         // a world's last stage but one: nothing is lost
constexpr uint16_t kTurns = 16;

constexpr uint16_t kCarriesBomb = 0x0002, kStunned = 0x0001, kShielded = 0x0080;   // Status
constexpr uint16_t kStunnedSprite = 0x10, kStunnedAnim = 4;
constexpr uint16_t kFacesAway = 0x0100;           // Flags: the other half of the animation
constexpr uint16_t kFacesAwayFrame = 2;
constexpr uint16_t kAnimClock = 0x0C;

// What a turn can take, as the ROM's list numbers it.
enum Sort : uint16_t { Speed, ExtraBomb, LongerFlame, FullFlame, Glove, Kick, Pierce, Remote, Power, Jelly, BombPass, BlockPass };

struct Single { uint16_t count, picture; uint8_t bomb_kind; };
constexpr uint8_t kAnyBombs = 0;
constexpr Single kSingles[] = {                   // from Glove on
    {kGloves, item_picture::Glove, kAnyBombs},       {kKicks, item_picture::Kick, kAnyBombs},
    {kPierceBombs, item_picture::PierceBomb, 4},     {kRemoteBombs, item_picture::RemoteBomb, 1},
    {kPowerBombs, item_picture::PowerBomb, 2},       {kJellyBombs, item_picture::JellyBomb, 8},
    {kBombPass, item_picture::BombPass, kAnyBombs},  {kBlockPass, item_picture::BlockPass, kAnyBombs},
};

}  // namespace

bool Player::shielded() const { return u16(off::Status) & kShielded; }
bool Player::lifts_bomb() const { return u16(off::Status) & kCarriesBomb; }

// C0:8F5B-9130  One thing of this sort less; its picture, or nothing if there is none to spare.
std::optional<uint16_t> Player::lose_one(uint16_t sort) const {
    auto spare = [this](uint16_t field) { return u8(field) >= 2; };   // (one is what everybody starts with)
    switch (sort) {
    case Speed:
        if (wram::u16(kCurrentStage) == kStageKeepsSpeed || !spare(kSpeeds)) return std::nullopt;
        --u8(kSpeeds);
        if (spare(off::Level)) --u8(off::Level);
        return item_picture::Speed;
    case ExtraBomb:
        if (!spare(kBombs)) return std::nullopt;
        --u8(kBombs);
        if (u8(off::BombsLeft)) --u8(off::BombsLeft);
        else if (u8(off::Placed)) --u8(off::Placed);
        return item_picture::ExtraBomb;
    case LongerFlame:
        if (u8(kFullFlames)) {
            if (!spare(kFlamesKept)) return std::nullopt;
            --u8(kFlamesKept);
            return item_picture::LongerFlame;
        }
        if (!spare(kFlames)) return std::nullopt;
        --u8(kFlames);
        --u8(kFlamesKept);
        if (spare(off::Range)) --u8(off::Range);
        return item_picture::LongerFlame;
    case FullFlame:
        if (!u8(kFullFlames)) return std::nullopt;
        --u8(kFullFlames);
        if (!u8(kFullFlames)) {
            u8(kFlames) = u8(kFlamesKept);
            u8(off::Range) = u8(kFlamesKept);
        }
        return item_picture::FullFlame;
    default: {
        const Single &s = kSingles[sort - Glove];
        if (!u8(s.count)) return std::nullopt;
        --u8(s.count);
        if (s.bomb_kind != kAnyBombs && u8(off::BombKind) == s.bomb_kind) u8(off::BombKind) = 0;   // plain bombs again
        return s.picture;
    }
    }
}

// C0:8F02  The next sort from `turn` on that it can lose one of (the turn stays there).
std::optional<uint16_t> Player::lose_something(uint16_t &turn) const {
    for (uint16_t tried = 0; tried < kTurns; tried++) {
        if (auto picture = lose_one(rom::loss_sort(turn))) return picture;
        turn = (turn + 1) % kTurns;
    }
    return std::nullopt;
}

// C0:91BB  Every skull it has; a disease without one makes one.
uint16_t Player::scatter_skulls() const {
    uint16_t skulls = u8(kSkulls);
    if (!skulls && u8(off::Kind)) skulls = 1;
    for (uint16_t n = 0; n < skulls; n++) thrown::Thrown::item_from(Object(ptr()), item_picture::Skull, n);
    u8(kSkulls) = 0;
    u8(off::Kind) = 0;
    return skulls;
}

void Player::scatter_things() const {
    if (shielded()) return;
    u16(off::Status) |= kShielded;
    uint16_t turn = wram::u16(kThirdRandom) % kTurns;
    uint16_t due = rom::losses(turn), skulls = scatter_skulls();
    for (uint16_t n = 0; n + skulls < due; n++) {
        auto picture = lose_something(turn);
        if (!picture) return;
        thrown::Thrown::item_from(Object(ptr()), *picture, n);
    }
}

void Player::knock_down() const {
    if (shielded()) return;
    u16(off::Status) = kStunned;
    u16(off::Sprite) = kStunnedSprite;
    u16(off::Anim) = kStunnedAnim;
    u16(off::AnimFrame) = u16(off::Flags) & kFacesAway ? kFacesAwayFrame : 0;
    u16(off::Ctrl) = (u16(off::Ctrl) | 0x3000) & 0x3FFF;
    u16(kAnimClock) = 0;
    u16(off::Pad) = 0;
    bool battle = wram::u16(wram::addr::GameModeFlags) & game_mode::Battle;
    if (battle || (wram::u16(kCurrentStage) & 0x0F) != kStageKeepsThings) scatter_things();
    sound::play(sound::Effect::PlayerKnockedDown);
}

void Player::throw_off_disease() const {
    if (!u8(off::Kind)) return;
    u8(off::Kind) = 0;
    if (u8(kSkulls)) --u8(kSkulls);
    thrown::Thrown::item_from(Object(ptr()), item_picture::Skull, 0);
}

}  // namespace player

// ---------------------------------------------------------------------------------------------
// The hook adapters: the kick (C0:B1F8) goes on with registers of its own, and so does what an item does
// (C0:986A).

extern "C" void Player_KnockDown(void) {
    player::Player(wram::u16(0x82)).knock_down();
    dead_scratch_poison(DEAD_ITEM_LOSS);
    SetM8(0);
    Ret_RTL();
}

extern "C" void Player_ThrowOffDisease(void) {
    player::Player(wram::u16(0x6A)).throw_off_disease();
    dead_scratch_poison(DEAD_ITEM_LOSS);
    SetM8(0);
    Ret_RTL();
}
