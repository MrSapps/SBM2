// What a player has collected, and how it loses it (player.hpp): a bomb that hits the player knocks
// skulls and other items out of it.
#include "dead_scratch.h"
#include "player.hpp"
#include "wram.hpp"
#include "sound.hpp"
#include "stage.hpp"
#include "thrown.hpp"
#include "tiles.hpp"

// The tables in the ROM that only this file reads.
namespace rom {
// The disease that presses the bomb button: frames pressed (bit 15) or not.
constexpr uint16_t kRhythmEnd = 0xFFFF, kRhythmPressed = 0x8000, kRhythmFrames = 0x7FFF;
inline uint16_t press_rhythm(uint8_t step) { return wram::rom16(0xC5EE5Du + uint8_t(step * 2u)); }
// Items: what a player gets from a skull (by a random number under 16; other lists for a player with a
// heart and for the battle stage without speed), and a dead player's things: the field that counts
// them (0: none, kReturningEnd: no more) and their picture.
inline uint8_t disease(uint16_t random) { return wram::rom8(0xC5EEB5u + random); }
inline uint8_t disease_without_speed(uint16_t random) { return wram::rom8(0xC5EEC5u + random); }
inline uint8_t disease_with_heart(uint16_t random) { return wram::rom8(0xC5EED5u + random); }
// What a player who is knocked down loses: how many things, and the sort (Player::lose_one) a turn takes.
inline uint8_t losses(uint16_t turn) { return wram::rom8(0xC5EDFFu + turn) & 0x0F; }
inline uint16_t loss_sort(uint16_t turn) { return wram::rom16(0xC5EDDDu + turn * 2u) / 4; }
}  // namespace rom

namespace player {
namespace {

// How many of each it has collected (bytes), next to what it makes of them (off::Level, BombsLeft, Range).
constexpr uint16_t kSpeeds = 0xE0, kBombs = off::MaxBombs, kFlames = 0xE2, kFlamesKept = 0xE4;
constexpr uint16_t kPierceBombs = 0xE5, kRemoteBombs = 0xE6, kPowerBombs = 0xE7, kJellyBombs = 0xE8, kSkulls = 0xE9;
constexpr uint16_t kFullFlames = 0xF4;            // while there is one, kFlamesKept holds the flames it covers
constexpr uint16_t kBombPass = 0xFA, kBlockPass = 0xFB, kGloves = 0xFE, kKicks = 0xFF;

constexpr uint16_t kHearts = off::Hearts;
constexpr uint16_t kPressCount = 0xF9, kDiseaseClock = 0xFC;   // of BombsFallOut: the step of its rhythm, the frames left of it
constexpr uint8_t kMostSpeeds = 5, kMostBombs = 9, kMostFlames = 9;
constexpr uint16_t kBonus = 0x10, kBigBonus = 0x20;  // hundreds of points

// What a player suffers from (off::Kind).
enum Disease : uint8_t { Healthy = 0, BombsFallOut = 1, Mild = 2, NoBombs = 3, TooFast = 4, TooSlow = 5, OneSmallBomb = 6 };
constexpr uint8_t kSlowest = 0, kFastest = 6;
constexpr uint16_t kComputer = 0x0001, kIll = 0x0080;   // Flags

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


// A player and its things: the steps only this file needs.
class Collector : public Player {
public:
    explicit Collector(const Player &p) : Player(p) {}
    void collect(uint16_t picture) const;
    void catch_disease() const;
    uint16_t scatter_skulls() const;
    std::optional<uint16_t> lose_one(uint16_t sort) const;
    std::optional<uint16_t> lose_something(uint16_t &turn) const;
    void press_by_itself() const;
};
}  // namespace

bool Player::shielded() const { return u16(off::Status) & kShielded; }
bool Player::lifts_bomb() const { return u16(off::Status) & kCarriesBomb; }

// C0:8F5B-9130  One thing of this sort less; its picture, or nothing if there is none to spare.
std::optional<uint16_t> Collector::lose_one(uint16_t sort) const {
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
std::optional<uint16_t> Collector::lose_something(uint16_t &turn) const {
    for (uint16_t tried = 0; tried < kTurns; tried++) {
        if (auto picture = lose_one(rom::loss_sort(turn))) return picture;
        turn = (turn + 1) % kTurns;
    }
    return std::nullopt;
}

// C0:91BB  Every skull it has; a disease without one makes one.
uint16_t Collector::scatter_skulls() const {
    uint16_t skulls = u8(kSkulls);
    if (!skulls && u8(off::Kind)) skulls = 1;
    for (uint16_t n = 0; n < skulls; n++) thrown::Thrown::item_from(Object(ptr()), item_picture::Skull, n);
    u8(kSkulls) = 0;
    u8(off::Kind) = 0;
    return skulls;
}

void Player::scatter_things() const {
    const Collector self(*this);
    if (shielded()) return;
    u16(off::Status) |= kShielded;
    uint16_t turn = wram::u16(kThirdRandom) % kTurns;
    uint16_t due = rom::losses(turn), skulls = self.scatter_skulls();
    for (uint16_t n = 0; n + skulls < due; n++) {
        auto picture = self.lose_something(turn);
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

// ---------------------------------------------------------------------------------------------

void Player::apply_disease() const {
    u8(kPressCount) = 0;
    u16(kDiseaseClock) = 0;
    u16(off::Flags) &= uint16_t(~flag::Armed);

    const uint8_t disease = u8(off::Kind);
    switch (disease) {
    case BombsFallOut:
    case TooFast:
        u8(off::Range) = u8(kFlames);
        u8(off::BombsLeft) = uint8_t(u8(kBombs) - u8(off::Placed));
        break;
    case NoBombs:
        u8(off::BombsLeft) = 0;
        break;
    case OneSmallBomb:
        u8(off::BombsLeft) = u8(off::Placed) ? 0 : 1;
        u8(off::Range) = 0;
        break;
    default:
        break;
    }
    u8(off::Level) = disease == TooSlow ? kSlowest : disease == TooFast ? kFastest : uint8_t(u8(kSpeeds));
    apply_input();
}

// C0:362B  The bomb button is pressed and let go in the rhythm of a list in the ROM.
void Collector::press_by_itself() const {
    const uint16_t left = u16(kDiseaseClock);
    if (left > 1) {
        u16(kDiseaseClock) = left - 1;
        return;
    }
    uint8_t at = u8(kPressCount);
    if (rom::press_rhythm(at) == rom::kRhythmEnd) at = 0;
    const uint16_t step = rom::press_rhythm(at);
    u8(kPressCount) = at + 1;
    u16(kDiseaseClock) = step & rom::kRhythmFrames;
    u16(off::Flags) &= uint16_t(~flag::Armed);
    if (step & rom::kRhythmPressed) u16(off::Flags) |= flag::Armed;
}

void Player::suffer() const {
    const Collector self(*this);
    if (!(u16(off::State) & state::Live)) return;
    const uint8_t disease = u8(off::Kind);
    if (disease) {
        if (disease == BombsFallOut) self.press_by_itself();
        u16(off::Flags) |= kIll;
        return;
    }
    if (!(u16(off::Flags) & kIll)) return;
    u16(off::Flags) &= uint16_t(~(kIll | flag::Armed));
    u8(off::Level) = u8(kSpeeds);
    u8(off::Range) = u8(kFlames);
    u8(off::BombsLeft) = uint8_t(u8(kBombs) - u8(off::Placed));
}

// C0:99DF  A computer player does not get the one that takes the bombs away.
void Collector::catch_disease() const {
    const uint16_t random = wram::u16(wram::addr::RandomWord) & 0x0F;
    uint8_t disease = wram::u16(kCurrentStage) == kStageKeepsSpeed ? rom::disease_without_speed(random)
                      : u8(kHearts)                                ? rom::disease_with_heart(random)
                                                                   : rom::disease(random);
    if (disease == NoBombs && (u16(off::Flags) & kComputer)) disease = Mild;
    u8(off::Kind) = disease;
    ++u8(kSkulls);
    apply_disease();
}

void Player::uncover_flames() const {
    if (u8(kFullFlames)) u8(kFlames) = u8(kFlamesKept);
}

// C0:98C2-9C78  (It has no disease at this point: pick_up_item.)
void Collector::collect(uint16_t picture) const {
    auto one_more = [this](uint16_t field, uint8_t most) { if (u8(field) < most) ++u8(field); };
    auto bombs_become = [this](uint8_t kind, uint16_t count) { u8(off::BombKind) = kind; ++u8(count); };
    auto score = [](uint16_t hundreds) { wram::u16(wram::addr::ScoreHundreds) += hundreds; };
    auto effect = sound::Effect::ItemPicked;
    switch (picture) {
    case item_picture::ExtraBomb:
        one_more(kBombs, kMostBombs);
        u8(off::BombsLeft) = uint8_t(u8(kBombs) - u8(off::Placed));
        break;
    case item_picture::LongerFlame:
        one_more(kFlames, kMostFlames);
        one_more(kFlamesKept, kMostFlames);
        u8(off::Range) = u8(kFlames);
        break;
    case item_picture::FullFlame:
        ++u8(kFullFlames);
        u8(kFlames) = kMostFlames;
        u8(off::Range) = kMostFlames;
        break;
    case item_picture::Speed:
        one_more(kSpeeds, kMostSpeeds);
        u8(off::Level) = u8(kSpeeds);
        apply_input();
        break;
    case item_picture::PierceBomb: bombs_become(4, kPierceBombs); break;
    case item_picture::RemoteBomb: bombs_become(1, kRemoteBombs); break;
    case item_picture::PowerBomb: bombs_become(2, kPowerBombs); break;
    case item_picture::JellyBomb: bombs_become(8, kJellyBombs); break;
    case item_picture::BombPass: ++u8(kBombPass); break;
    case item_picture::BlockPass: ++u8(kBlockPass); break;
    case item_picture::Glove: ++u8(kGloves); break;
    case item_picture::Heart: ++u8(kHearts); break;
    case item_picture::BigBonus: score(kBigBonus); break;
    case item_picture::Kick:
        ++u8(kKicks);
        effect = sound::Effect::BonusPicked;
        break;
    case item_picture::BonusA:
    case item_picture::BonusB:
    case item_picture::BonusC:
    case item_picture::BonusD:
    case item_picture::BonusE:
        score(kBonus);
        effect = sound::Effect::BonusPicked;
        break;
    case item_picture::Skull:
        catch_disease();
        effect = sound::Effect::SkullPicked;
        break;
    default:
        return;                                   // (nothing comes of the other pictures)
    }
    sound::play(effect);
}

void Player::pick_up_item() const {
    const Collector self(*this);
    if ((u8(off::Tile) & tile::TypeMask) != tile_type::Item) return;
    throw_off_disease();
    const uint16_t gfx = u16(off::Pos);
    self.collect(uint16_t(item_picture::ExtraBomb | (wram::tile_gfx(gfx) & 0xFF)));
    stage::Map::restore(u16(off::Cell), gfx);
}

}  // namespace player

// ---------------------------------------------------------------------------------------------
// The hook adapters: the kick (C0:B1F8) goes on with registers of its own.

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

// C0:3686 with the player in [$6A]
extern "C" void Player_Suffer(void) {
    player::Player(wram::u16(0x6A)).suffer();
    SetM8(0);
    Ret_RTL();
}
