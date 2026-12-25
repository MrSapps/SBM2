// Players that push each other: see crowd.hpp.
#include "crowd.hpp"

#include "objects.hpp"
#include "player.hpp"
#include "sound.hpp"
#include "sprites.hpp"
#include "tiles.hpp"
#include "wram.hpp"

// The tables in the ROM that only this file reads.
namespace rom {
// Arena 2: which players belong together, by the pairs that touch: four bits a player, 0 alone, 1 or 2 its crowd.
inline uint16_t crowds(uint16_t contacts) { return wram::rom16(0xC5EA65u + contacts * 2u); }
}  // namespace rom

namespace crowd {
namespace {

using player::Player;
namespace off = player::off;

constexpr int kPlayers = 4;
constexpr uint32_t kDrawList = 0x7E2A70;          // borrowed to put the members in order
constexpr uint16_t kListEnd = 0xFFFF;
constexpr uint16_t kHindered = 0xCA;              // of a player: the ways it cannot go, and who pushed it
constexpr uint16_t kNoWay = 0x00F0;               // cannot go anywhere

// A way along an axis. On an axis the members are listed from the far (Plus) end to the near one.
enum Way { Plus = 0, Minus = 1 };
constexpr Way opposite(Way way) { return way == Plus ? Minus : Plus; }

struct Axis {
    uint16_t position;
    uint16_t pad[2];                              // by Way, as are the next two
    uint16_t wall[2];                             // kHindered bits
    uint16_t cell_step[2];
    uint16_t pushed;                              // kHindered bit
    uint16_t runs_minus;                          // State bit
    uint16_t speed, speed_frac, wanted, wanted_frac;
    uint32_t order;                               // the members in order: player | position
};
constexpr Axis kX = {Object::X, {heading::Right, heading::Left}, {0x10, 0x20}, {2, uint16_t(-2)}, 0x0100, Object::RunsLeft,
                     Object::XSpeed, Object::XSpeedFrac, off::FastX, off::FastXFrac, 0x7E3F98};
constexpr Axis kY = {Object::Y, {heading::Down, heading::Up}, {0x40, 0x80}, {0x80, uint16_t(-0x80)}, 0x0200, Object::RunsUp,
                     Object::YSpeed, Object::YSpeedFrac, off::FastY, off::FastYFrac, 0x7E3F88};
constexpr const Axis &across(const Axis &axis) { return &axis == &kX ? kY : kX; }

bool presses(const Player &p, const Axis &axis, Way way) { return p.u16(off::Pad) & axis.pad[way]; }
bool hindered(const Player &p, const Axis &axis, Way way) { return p.u16(kHindered) & axis.wall[way]; }

// ---- one player ----

void walk(const Player &p, const Axis &axis) {
    p.u16(axis.speed) = p.u16(axis.wanted);
    p.u16(axis.speed_frac) = p.u16(axis.wanted_frac);
}

void walk_if_free(const Player &p, const Axis &axis, Way way) {
    if (presses(p, axis, way) && !hindered(p, axis, way)) walk(p, axis);
}

void walk_aside(const Player &p, const Axis &axis) {
    if (presses(p, axis, Minus)) walk_if_free(p, axis, Minus);
    else walk_if_free(p, axis, Plus);
}

void shift(const Player &p, const Axis &axis, Way way) {
    constexpr uint16_t kHalfPixel = 0x8000;
    p.u16(axis.speed) = 0;
    p.u16(axis.speed_frac) = kHalfPixel;
    p.u16(off::State) = way == Minus ? p.u16(off::State) | axis.runs_minus : p.u16(off::State) & ~axis.runs_minus;
}

// C0:6FE3  Which ways the arena itself is closed for it.
void feel_walls(const Player &p) {
    constexpr uint16_t kInCell = 0x0F;
    auto ways = p.u16(kHindered);
    if (p.u16(off::Status) & player::status::Stunned) {
        ways |= kNoWay;
        return;
    }
    const auto off_centre = [&](const Axis &axis) { return (p.u16(axis.position) & kInCell) != 0; };
    for (const Axis *axis : {&kX, &kY})
        for (Way way : {Plus, Minus}) {
            const uint16_t next = wram::tile(uint16_t(p.u16(off::Cell) + axis->cell_step[way]));
            const bool shut = next & tile::Solid ? !off_centre(*axis) : (next & tile::TypeMask) == tile_type::Bomb;
            if (shut || off_centre(across(*axis))) ways |= axis->wall[way];
            else ways &= uint16_t(~axis->wall[way]);
        }
}

// ---- a crowd ----

// The members along an axis.
class Line {
public:
    explicit Line(const Axis &axis) : axis_(axis) {}

    int size() const {
        int n = 0;
        while (entry(n) != kListEnd) n++;
        return n;
    }
    Player operator[](int i) const { return Player(entry(i) & 0xFF00); }
    bool level(int i, int j) const { return uint8_t(entry(i)) == uint8_t(entry(j)); }
    bool all_level() const {
        for (int i = 1; entry(i) != kListEnd; i++)
            if (!level(0, i)) return false;
        return true;
    }

    // C0:7C7C, 7D29  Puts the members in order. (The original takes along what the draw list holds behind
    // the end, which nobody reads.)
    void arrange() const {
        for (int i = 0; i <= kPlayers; i++) {
            const uint16_t member = i < kPlayers ? uint16_t(wram::u16(kMembers + 2 * i)) : uint16_t(0);
            wram::u16(kDrawList + 2 * i) = member ? uint16_t(member | (Player(member & 0x8F00).u16(axis_.position) & 0xFF)) : kListEnd;
            if (!member) break;
        }
        sprites::sort_draw_list();
        for (int i = 0; i <= kPlayers; i++) {
            const uint16_t member = wram::u16(kDrawList + 2 * i);
            entry(i) = member;
            if (member == kListEnd) break;
        }
    }

private:
    wram::Ref<uint16_t> entry(int i) const { return wram::u16(axis_.order + 2 * i); }
    const Axis &axis_;
};

// C0:6CC4, 6D9A, 6E70, 6F46  Both move on slowly, unless the other one holds against it, gets out of the way by
// itself or cannot move.
void push(const Player &p, const Player &other, const Axis &axis, Way way) {
    if (presses(other, axis, opposite(way)) || presses(other, axis, way) || hindered(other, axis, way)) return;
    const Axis &aside = across(axis);
    for (Way side : {Plus, Minus})
        if (presses(other, aside, side) && !hindered(other, aside, side)) return;
    shift(p, axis, way);
    shift(other, axis, way);
    sound::play(sound::Effect::PlayersPush);
}

// C0:6C5A, 6D30, 6E06, 6EDC  One of two side by side on `axis`; `outward` leads away from the other.
void move_beside(const Player &p, const Player &other, const Axis &axis, Way outward) {
    if (presses(p, axis, outward)) walk(p, axis);
    else if (presses(p, axis, opposite(outward))) push(p, other, axis, opposite(outward));
    else walk_aside(p, across(axis));
}

// C0:6BF7, 6B94, 721C, 71B0  Not in line: only the outermost ones walk, outward.
void spread(const Axis &axis) {
    const Line line(axis);
    walk_if_free(line[0], axis, Plus);
    walk_if_free(line[line.size() - 1], axis, Minus);
}

void spread_out() {
    spread(kY);
    spread(kX);
}

// C0:6B1B  The original notes who of two presses against the other. One of its words lies where the last kick's
// step is kept, which bombs on the move read: whether the upper one presses down.
void note_opposed() {
    constexpr uint32_t kLastStep = 0x52;
    constexpr uint16_t kPresses = 0x8000;
    wram::u16(kLastStep) = presses(Line(kY)[1], kY, Plus) ? kPresses : uint16_t(0);
}

void arrange() {
    Line(kY).arrange();
    Line(kX).arrange();
}

void feel_walls() {
    for (int i = 0; i < kPlayers; i++)
        if (const uint16_t member = wram::u16(kMembers + 2 * i)) feel_walls(Player(member));
}

// C0:6AB2
void move_pair() {
    arrange();
    feel_walls();
    note_opposed();
    const Line by_x(kX), by_y(kY);
    const Axis *axis = by_y.level(0, 1) ? &kX : by_x.level(0, 1) ? &kY : nullptr;
    if (!axis) {
        spread_out();
        return;
    }
    const Line line(*axis);
    move_beside(line[0], line[1], *axis, Plus);
    move_beside(line[1], line[0], *axis, Minus);
}

// How hard a player presses along an axis: 1 the Plus way, -1 the Minus way.
int pressure(const Player &p, const Axis &axis) { return presses(p, axis, Plus) ? 1 : presses(p, axis, Minus) ? -1 : 0; }

// C0:7A7F-7AFC, 7AFD-7C7B  Which way the row pushes: each neighbour counts with each of its neighbours.
int balance(const Axis &axis) {
    const Line line(axis);
    int sum = 0;
    for (int i = 0; i + 1 < line.size(); i++) {
        const Player first = line[i], second = line[i + 1];
        const bool slip = &axis == &kY && i == 0 && presses(first, axis, Minus);
        if (!slip) sum += pressure(first, axis) + pressure(second, axis);
        // C0:7B64: a slip of the original: it asks whether the second one presses left or right.
        else sum -= pressure(second, kX) ? 2 : 1;
    }
    return sum;
}

// C0:74F8, 77F9, 737C, 7674  The row is pushed `way`. Whoever stands behind the first that pushes walks off
// if it likes to; from that one on everybody is shifted, and the one in front may run ahead.
void push_row(const Axis &axis, Way way) {
    const Line line(axis);
    const int last = line.size() - 1;
    const auto from_behind = [&](int i) { return line[way == Plus ? last - i : i]; };
    const Player front = from_behind(last);
    for (int i = 0; i < last; i++) {
        const Player p = from_behind(i);
        if (presses(p, axis, way)) {
            if (hindered(front, axis, way)) return;
            for (int j = i; j <= last; j++) {
                sound::play(sound::Effect::PlayersPush);
                shift(from_behind(j), axis, way);
                from_behind(j).u16(kHindered) |= axis.pushed;
            }
            if (presses(front, axis, way)) {
                walk(front, axis);
                front.u16(kHindered) &= uint16_t(~axis.pushed);
            }
            return;
        }
        if (presses(p, axis, opposite(way))) walk(p, axis);
    }
    if (presses(front, axis, way)) walk(front, axis);
}

// C0:72A1, 7288
void move_row(const Axis &axis) {
    const int to = balance(axis);
    if (to) push_row(axis, to > 0 ? Plus : Minus);
    const Line line(axis);
    for (int i = 0; i < line.size(); i++) walk_aside(line[i], across(axis));
}

// C0:7111
void move_crowd() {
    if (!wram::u16(kMembers + 4)) {
        move_pair();
        return;
    }
    feel_walls();
    arrange();
    if (Line(kY).all_level()) move_row(kX);
    else if (Line(kX).all_level()) move_row(kY);
    else spread_out();
}

// C0:7DD6  The contacts say who is in which crowd.
void share_out(uint16_t contacts) {
    constexpr uint16_t kSecond = 2;
    const uint16_t crowds = rom::crowds(contacts);   // four bits a player: 0 = alone
    wram::u16(kTwoCrowds) = 0;
    for (int i = 0; i < 6; i++) wram::u16(kMembers + 2 * i) = 0;
    uint32_t first = kMembers, second = kSecondPair;
    for (int n = 0; n < kPlayers; n++) {
        const uint16_t in = crowds >> (4 * n) & 0x0F;
        if (!in) continue;
        uint32_t &place = in == kSecond ? second : first;
        wram::u16(place) = Player::numbered(uint8_t(n)).ptr();
        place += 2;
        if (in == kSecond) wram::u16(kTwoCrowds) = 1;
    }
    for (int i = 0; i < 6; i++) wram::u16(kMembersKept + 2 * i) = wram::u16(kMembers + 2 * i);
}

// C0:80EC-81A0
void stop(int n) {
    constexpr uint32_t kUnread = 0x7E3FA8, kUnreadSize = 0x20;   // four words a player that nothing reads
    const Player p = Player::numbered(uint8_t(n));
    p.pick_speed();
    for (uint16_t f : {uint16_t(Object::XSpeed), uint16_t(Object::XSpeedFrac), uint16_t(Object::YSpeed), uint16_t(Object::YSpeedFrac), kHindered})
        p.u16(f) = 0;
    for (int i = 0; i < 4; i++) wram::u16(kUnread + n * kUnreadSize + 2 * i) = 0;
}

// C0:7EAE-8007
bool touch(const Player &a, const Player &b) {
    constexpr int kWidth = 13, kHeight = 15;
    if ((a.u16(off::State) | b.u16(off::State)) & player::state::Dying) return false;
    const auto apart = [&](uint16_t at) {
        const uint16_t d = uint16_t(b.u16(at) - a.u16(at));
        return d & 0x8000 ? uint16_t(-d) : d;
    };
    return apart(Object::X) < kWidth && apart(Object::Y) < kHeight;
}

}  // namespace

void move_players() {
    for (int n = 0; n < kPlayers; n++) stop(n);

    uint16_t contacts = 0, bit = 1, touching[kPlayers] = {};
    for (int a = 0; a < kPlayers; a++)
        for (int b = a + 1; b < kPlayers; b++, bit <<= 1) {
            if (!touch(Player::numbered(uint8_t(a)), Player::numbered(uint8_t(b)))) continue;
            contacts |= bit;
            touching[a] |= bit;
            touching[b] |= bit;
        }
    wram::u16(kContacts) = contacts;

    if (contacts) {
        share_out(contacts);
        move_crowd();
        if (wram::u16(kTwoCrowds)) {              // C0:6A97
            wram::u16(kMembers) = wram::u16(kSecondPair);
            wram::u16(kMembers + 2) = wram::u16(kSecondPair + 2);
            wram::u16(kMembers + 4) = 0;
            wram::u16(kMembers + 6) = 0;
            move_pair();
        }
    }
    for (int n = 0; n < kPlayers; n++)
        if (!touching[n]) Player::numbered(uint8_t(n)).apply_input();
}

}  // namespace crowd
