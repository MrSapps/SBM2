// What a player has collected, and how it loses it (player.hpp): a bomb that hits the player knocks
// skulls and other items out of it.
#include "player.hpp"
#include "wram.hpp"
#include "sound.hpp"
#include "stage.hpp"
#include "thrown.hpp"
#include "tiles.hpp"
#include "data.hpp"

// The tables in the ROM that only this file reads.
namespace rom {
// The disease that presses the bomb button: frames pressed (bit 15) or not.
constexpr uint16_t kRhythmEnd = 0xFFFF, kRhythmPressed = 0x8000, kRhythmFrames = 0x7FFF;
inline uint16_t press_rhythm(uint8_t step) { return wram::rom16(data::at(data::Name::PlayerItemsPressRhythm) + uint8_t(step * 2u)); }
// Items: what a player gets from a skull (by a random number under 16; other lists for a player with a
// heart and for the battle stage without speed), and a dead player's things: the field that counts
// them (0: none, kReturningEnd: no more) and their picture.
inline uint8_t disease(uint16_t random) { return wram::rom8(data::at(data::Name::PlayerItemsDisease) + random); }
inline uint8_t disease_without_speed(uint16_t random) { return wram::rom8(data::at(data::Name::PlayerItemsDiseaseWithoutSpeed) + random); }
inline uint8_t disease_with_heart(uint16_t random) { return wram::rom8(data::at(data::Name::PlayerItemsDiseaseWithHeart) + random); }
// What a player who is knocked down loses: how many things, and the sort (Player::lose_one) a turn takes.
inline uint8_t losses(uint16_t turn) { return wram::rom8(data::at(data::Name::PlayerItemsLosses) + turn) & 0x0F; }
inline uint16_t loss_sort(uint16_t turn) { return wram::rom16(data::at(data::Name::PlayerItemsLossSort) + turn * 2u) / 4; }
}  // namespace rom

namespace player {
namespace {

constexpr uint8_t kMostSpeeds = 5, kMostBombs = 9, kMostFlames = 9;
constexpr uint16_t kBonus = 0x10, kBigBonus = 0x20;  // hundreds of points

// What a player suffers from (PlayerKit::disease).
enum Disease : uint8_t { Healthy = 0, BombsFallOut = 1, Mild = 2, NoBombs = 3, TooFast = 4, TooSlow = 5, OneSmallBomb = 6 };
constexpr uint8_t kSlowest = 0, kFastest = 6;
constexpr uint16_t kComputer = 0x0001, kIll = 0x0080;   // Flags

constexpr uint16_t kStageKeepsSpeed = 8;          // the battle stage nobody loses speed in
constexpr uint16_t kStageKeepsThings = 7;         // a world's last stage but one: nothing is lost
constexpr uint16_t kTurns = 16;

constexpr uint16_t kCarriesBomb = 0x0002, kStunned = 0x0001, kShielded = 0x0080;   // Status
constexpr uint16_t kStunnedSprite = 0x10, kStunnedAnim = 4;
constexpr uint16_t kFacesAway = 0x0100;           // Flags: the other half of the animation
constexpr uint16_t kFacesAwayFrame = 2;

// What a turn can take, as the ROM's list numbers it.
enum Sort : uint16_t { Speed, ExtraBomb, LongerFlame, FullFlame, Glove, Kick, Pierce, Remote, Power, Jelly, BombPass, BlockPass };

struct Single { PlayerKit::Count count; uint16_t picture; uint8_t bomb_kind; };
constexpr uint8_t kAnyBombs = 0;
constexpr Single kSingles[] = {                   // from Glove on
    {&PlayerKit::gloves, item_picture::Glove, kAnyBombs},       {&PlayerKit::kicks, item_picture::Kick, kAnyBombs},
    {&PlayerKit::pierce_bombs, item_picture::PierceBomb, 4},     {&PlayerKit::remote_bombs, item_picture::RemoteBomb, 1},
    {&PlayerKit::power_bombs, item_picture::PowerBomb, 2},       {&PlayerKit::jelly_bombs, item_picture::JellyBomb, 8},
    {&PlayerKit::bomb_pass, item_picture::BombPass, kAnyBombs},  {&PlayerKit::block_pass, item_picture::BlockPass, kAnyBombs},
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

bool Player::shielded() const { return r_->status & kShielded; }
bool Player::lifts_bomb() const { return r_->status & kCarriesBomb; }

// C0:8F5B-9130  One thing of this sort less; its picture, or nothing if there is none to spare.
std::optional<uint16_t> Collector::lose_one(uint16_t sort) const {
    auto spare = [](uint8_t count) { return count >= 2; };   // (one is what everybody starts with)
    switch (sort) {
    case Speed:
        if (g_state->stage.number == kStageKeepsSpeed || !spare(r_->kit.speeds)) return std::nullopt;
        --r_->kit.speeds;
        if (spare(r_->kit.level)) --r_->kit.level;
        return item_picture::Speed;
    case ExtraBomb:
        if (!spare(r_->kit.bombs)) return std::nullopt;
        --r_->kit.bombs;
        if (r_->kit.bombs_left) --r_->kit.bombs_left;
        else if (r_->kit.placed) --r_->kit.placed;
        return item_picture::ExtraBomb;
    case LongerFlame:
        if (r_->kit.full_flames) {
            if (!spare(r_->kit.flames_kept)) return std::nullopt;
            --r_->kit.flames_kept;
            return item_picture::LongerFlame;
        }
        if (!spare(r_->kit.flames)) return std::nullopt;
        --r_->kit.flames;
        --r_->kit.flames_kept;
        if (spare(r_->kit.range)) --r_->kit.range;
        return item_picture::LongerFlame;
    case FullFlame:
        if (!r_->kit.full_flames) return std::nullopt;
        --r_->kit.full_flames;
        if (!r_->kit.full_flames) {
            r_->kit.flames = r_->kit.flames_kept;
            r_->kit.range = r_->kit.flames_kept;
        }
        return item_picture::FullFlame;
    default: {
        const Single &s = kSingles[sort - Glove];
        if (!(r_->kit.*s.count)) return std::nullopt;
        --(r_->kit.*s.count);
        if (s.bomb_kind != kAnyBombs && r_->kit.bomb_kind == s.bomb_kind) r_->kit.bomb_kind = 0;   // plain bombs again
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
    uint16_t skulls = r_->kit.skulls;
    if (!skulls && r_->kit.disease) skulls = 1;
    for (uint16_t n = 0; n < skulls; n++) thrown::Thrown::item_from(Object(ptr()), item_picture::Skull, n);
    r_->kit.skulls = 0;
    r_->kit.disease = 0;
    return skulls;
}

void Player::scatter_things() const {
    const Collector self(*this);
    if (shielded()) return;
    r_->status |= kShielded;
    uint16_t turn = g_state->random.numbers[2] % kTurns;
    uint16_t due = rom::losses(turn), skulls = self.scatter_skulls();
    for (uint16_t n = 0; n + skulls < due; n++) {
        auto picture = self.lose_something(turn);
        if (!picture) return;
        thrown::Thrown::item_from(Object(ptr()), *picture, n);
    }
}

void Player::knock_down() const {
    if (shielded()) return;
    r_->status = kStunned;
    r_->animation_set = kStunnedSprite;
    r_->animation = kStunnedAnim;
    r_->animation_frame = r_->flags & kFacesAway ? kFacesAwayFrame : 0;
    r_->control = (r_->control | 0x3000) & 0x3FFF;
    r_->timer = 0;
    r_->pad = 0;
    bool battle = g_state->mode.flags & game_mode::Battle;
    if (battle || (g_state->stage.number & 0x0F) != kStageKeepsThings) scatter_things();
    sound::play(sound::Effect::PlayerKnockedDown);
}

void Player::throw_off_disease() const {
    if (!r_->kit.disease) return;
    r_->kit.disease = 0;
    if (r_->kit.skulls) --r_->kit.skulls;
    thrown::Thrown::item_from(Object(ptr()), item_picture::Skull, 0);
}

// ---------------------------------------------------------------------------------------------

void Player::apply_disease() const {
    r_->kit.press_count = 0;
    r_->kit.disease_clock = 0;
    r_->flags &= uint16_t(~flag::Armed);

    const uint8_t disease = r_->kit.disease;
    switch (disease) {
    case BombsFallOut:
    case TooFast:
        r_->kit.range = r_->kit.flames;
        r_->kit.bombs_left = uint8_t(r_->kit.bombs - r_->kit.placed);
        break;
    case NoBombs:
        r_->kit.bombs_left = 0;
        break;
    case OneSmallBomb:
        r_->kit.bombs_left = r_->kit.placed ? 0 : 1;
        r_->kit.range = 0;
        break;
    default:
        break;
    }
    r_->kit.level = disease == TooSlow ? kSlowest : disease == TooFast ? kFastest : uint8_t(r_->kit.speeds);
    apply_input();
}

// C0:362B  The bomb button is pressed and let go in the rhythm of a list in the ROM.
void Collector::press_by_itself() const {
    const uint16_t left = r_->kit.disease_clock;
    if (left > 1) {
        r_->kit.disease_clock = left - 1;
        return;
    }
    uint8_t at = r_->kit.press_count;
    if (rom::press_rhythm(at) == rom::kRhythmEnd) at = 0;
    const uint16_t step = rom::press_rhythm(at);
    r_->kit.press_count = at + 1;
    r_->kit.disease_clock = step & rom::kRhythmFrames;
    r_->flags &= uint16_t(~flag::Armed);
    if (step & rom::kRhythmPressed) r_->flags |= flag::Armed;
}

void Player::suffer() const {
    const Collector self(*this);
    if (!(r_->state & state::Live)) return;
    const uint8_t disease = r_->kit.disease;
    if (disease) {
        if (disease == BombsFallOut) self.press_by_itself();
        r_->flags |= kIll;
        return;
    }
    if (!(r_->flags & kIll)) return;
    r_->flags &= uint16_t(~(kIll | flag::Armed));
    r_->kit.level = r_->kit.speeds;
    r_->kit.range = r_->kit.flames;
    r_->kit.bombs_left = uint8_t(r_->kit.bombs - r_->kit.placed);
}

// C0:99DF  A computer player does not get the one that takes the bombs away.
void Collector::catch_disease() const {
    const uint16_t random = g_state->random.numbers[0] & 0x0F;
    uint8_t disease = g_state->stage.number == kStageKeepsSpeed ? rom::disease_without_speed(random)
                      : r_->kit.hearts                                ? rom::disease_with_heart(random)
                                                                   : rom::disease(random);
    if (disease == NoBombs && (r_->flags & kComputer)) disease = Mild;
    r_->kit.disease = disease;
    ++r_->kit.skulls;
    apply_disease();
}

void Player::uncover_flames() const {
    if (r_->kit.full_flames) r_->kit.flames = r_->kit.flames_kept;
}

// C0:98C2-9C78  (It has no disease at this point: pick_up_item.)
void Collector::collect(uint16_t picture) const {
    auto one_more = [](uint8_t &count, uint8_t most) { if (count < most) ++count; };
    auto bombs_become = [this](uint8_t kind, uint8_t &count) { r_->kit.bomb_kind = kind; ++count; };
    auto score = [](uint16_t hundreds) { g_state->player.score_hundreds += hundreds; };
    auto effect = sound::Effect::ItemPicked;
    switch (picture) {
    case item_picture::ExtraBomb:
        one_more(r_->kit.bombs, kMostBombs);
        r_->kit.bombs_left = uint8_t(r_->kit.bombs - r_->kit.placed);
        break;
    case item_picture::LongerFlame:
        one_more(r_->kit.flames, kMostFlames);
        one_more(r_->kit.flames_kept, kMostFlames);
        r_->kit.range = r_->kit.flames;
        break;
    case item_picture::FullFlame:
        ++r_->kit.full_flames;
        r_->kit.flames = kMostFlames;
        r_->kit.range = kMostFlames;
        break;
    case item_picture::Speed:
        one_more(r_->kit.speeds, kMostSpeeds);
        r_->kit.level = r_->kit.speeds;
        apply_input();
        break;
    case item_picture::PierceBomb: bombs_become(4, r_->kit.pierce_bombs); break;
    case item_picture::RemoteBomb: bombs_become(1, r_->kit.remote_bombs); break;
    case item_picture::PowerBomb: bombs_become(2, r_->kit.power_bombs); break;
    case item_picture::JellyBomb: bombs_become(8, r_->kit.jelly_bombs); break;
    case item_picture::BombPass: ++r_->kit.bomb_pass; break;
    case item_picture::BlockPass: ++r_->kit.block_pass; break;
    case item_picture::Glove: ++r_->kit.gloves; break;
    case item_picture::Heart: ++r_->kit.hearts; break;
    case item_picture::BigBonus: score(kBigBonus); break;
    case item_picture::Kick:
        ++r_->kit.kicks;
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
    if ((r_->tile & tile::TypeMask) != tile_type::Item) return;
    throw_off_disease();
    const uint16_t gfx = r_->place;
    self.collect(uint16_t(item_picture::ExtraBomb | (cells::picture(gfx) & 0xFF)));
    stage::Map::restore(r_->cell, gfx);
}

}  // namespace player
