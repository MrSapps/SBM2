// The player against the map (player.hpp): it walks until something solid is ahead, slips round the
// corners of blocks, kicks the bombs it runs into and pushes blocks.
//
// Replaces C0:A92A-AC4A, AC4B-AE98, AE99-B154, B252-BE75 without the bomb kick (thrown.cpp), BEFE-BFE1,
// and C1:0143-0244.
#include <optional>

#include "blocks.hpp"
#include "bombs.hpp"
#include "objects.hpp"
#include "player.hpp"
#include "wram.hpp"
#include "stage.hpp"
#include "thrown.hpp"
#include "tiles.hpp"

// The tables in the ROM that only this file reads.
namespace rom {
// The record a dissolving block's debris starts from, and the ember object's table.
constexpr uint32_t kPushedBlockRecord = 0xC2016D;
}  // namespace rom

namespace player {
namespace {

namespace addr = wram::addr;

// Player fields.
constexpr uint16_t kPushed = 0x5C;                // the way the walls push it (a Facing code), 0: they do not
constexpr uint16_t kBombPass = 0xFA;              // byte: it walks through bombs
constexpr uint16_t kGfxCell = 0xAA;
constexpr uint16_t kFacingFixed = 0x0080;         // Mode: it does not turn
constexpr uint16_t kTurnBits = 0x3000, kTurnMask = 0x3FFF;   // Ctrl: the animation starts anew

constexpr uint16_t kHeldInPlace = 0xC1;           // the tile that holds a player
constexpr uint16_t kOpenedBlock = 0x40;           // what a soft block looks like to one that walks through them
constexpr uint16_t kShuttle = 0x00DC;
constexpr uint16_t kBombPadBit = 0x0080, kAcross = heading::Right | heading::Left, kUpDown = heading::Down | heading::Up;

constexpr uint16_t kStagePushes = 1;              // the stage whose soft blocks can be pushed
constexpr uint16_t kStageOnRails = 2;
constexpr uint16_t kStageIcy = 9;                 // here and in the two above the pad alone turns the player
constexpr uint16_t kPushedBlockPicture = 0x16;

constexpr uint16_t kListEnd = 0xFFFF, kFirstNonPlayer = 0x8400;
constexpr uint16_t kSlidingKind = 0xEF, kRolls = 0x0020, kOnBelt = 0x0200;   // Kind, Status, Mode of a bomb on the move
constexpr uint16_t kAbsentFlag = 0x8000, kKindGroup = 0x0F00, kUntouchedGroup = 0x0400, kDead = 0x0800;   // Flags, Kind, Status
constexpr uint16_t kLetsBombsPass = 0x50;         // an occupied cell bombs roll onto all the same
constexpr uint16_t kPowerBomb = 0x0002;           // (of a bomb's animation set)
constexpr uint8_t kKickableFuse = 3;              // ticks a bomb must have left
constexpr uint16_t kKicks = 0xFF;                 // byte: the kicks it has collected
constexpr uint32_t kListTag = 0x1C;               // the update loop's list position
constexpr uint32_t kLastStep = 0x52;              // the step of the last kick or push (Thrown::slide_from copies it)
constexpr uint16_t kBesides = 8, kTouches = 15;   // pixels: how near such a bomb has to be, across and ahead

uint16_t stage_number() { return wram::u16(addr::CurrentStage); }
bool solid(uint16_t tile) { return tile & tile::Solid; }
bool holds_bomb(uint16_t tile) { return (tile & tile::TypeMask) == tile_type::Bomb; }

// One axis of the position; `was`: where the player was before this frame's step (Player::save_motion).
struct Axis {
    uint16_t at, fraction;
    uint16_t speed, speed_fraction;               // how fast it can go
    uint32_t was, was_fraction;
    uint16_t back, forth;                         // the Facing codes
};
constexpr Axis kX{Object::X, Object::XFrac, off::FastX, off::FastXFrac, 0x7E5C2C, 0x7E5C2A, thrown::Left, thrown::Right};
constexpr Axis kY{Object::Y, Object::YFrac, off::FastY, off::FastYFrac, 0x7E5C30, 0x7E5C2E, thrown::Up, thrown::Down};

// The corners of the player's body, and where it keeps the tile last seen there.
struct Corner { int16_t x, y; uint16_t seen; };
constexpr Corner kBottomRight{7, 8, 0xB0}, kTopRight{7, -7, 0xB1}, kTopLeft{-8, -7, 0xB2}, kBottomLeft{-8, 8, 0xB3};

// The four ways to walk.
struct Way {
    uint16_t facing;
    const Axis &along, &across;
    bool forth;
    int16_t edge;                                 // from the middle of the body
    uint16_t seen;                                // where it keeps the tile seen ahead
    uint16_t cell_step, gfx_step;
    const Corner &far_corner, &near_corner;       // of that side: the lower or right one, the upper or left one
};
constexpr Way kRight{thrown::Right, kX, kY, true, 7, 0xB5, 2, 2, kBottomRight, kTopRight};
constexpr Way kLeft{thrown::Left, kX, kY, false, -8, 0xB6, uint16_t(-2), uint16_t(-2), kBottomLeft, kTopLeft};
constexpr Way kDown{thrown::Down, kY, kX, true, 8, 0xB8, 0x80, 0x40, kBottomRight, kBottomLeft};
constexpr Way kUp{thrown::Up, kY, kX, false, -7, 0xB7, uint16_t(-0x80), uint16_t(-0x40), kTopRight, kTopLeft};

// The way of one heading (Object::heading or pad bits); nothing for none, or for two at once.
const Way *way_of(uint16_t direction) {
    switch (direction) {
    case heading::Right: return &kRight;
    case heading::Left: return &kLeft;
    case heading::Down: return &kDown;
    case heading::Up: return &kUp;
    default: return nullptr;
    }
}
constexpr uint16_t facing_code(uint16_t direction) { return direction >> 7; }

// The first live object `matches` accepts.
template <class Matches>
std::optional<Object> find_object(Matches matches) {
    for (uint32_t entry = addr::ObjectList;; entry += 2) {
        const uint16_t p = wram::u16(entry);
        if (p == kListEnd) return std::nullopt;
        if (matches(Object(p))) return Object(p);
    }
}

// The kick leaves its bomb here (the slot after the last if there was none): a rolling bomb that hops
// over something takes its kind from it (Thrown::hop_over).
constexpr uint32_t kLastKicked = 0x82;
constexpr uint8_t kBombBank = 0x7F;
void note_kicked(const bombs::Bomb &bomb) {
    wram::u16(kLastKicked) = bomb.ptr();
    wram::u8(kLastKicked + 2) = kBombBank;
}

// C0:B1F8  The bomb on `cell`, if it lies still.
std::optional<bombs::Bomb> bomb_on(uint16_t cell) {
    note_kicked(bombs::Bomb::slot(bombs::kSlots));
    for (int i = 0; i < bombs::kSlots; i++) {
        const bombs::Bomb bomb = bombs::Bomb::slot(i);
        const uint16_t state = bomb.state();
        if (!(state & bombs::state::Live)) continue;
        if (state & (bombs::state::AltAnim | bombs::state::Exploding | bombs::state::Frozen)) continue;
        if (bomb.cell() != cell) continue;
        note_kicked(bomb);
        return bomb;
    }
    return std::nullopt;
}

// C0:B155  Whether a kicked bomb gets onto `cell`. A power bomb knocks over the player who stands there.
bool can_roll_onto(const bombs::Bomb &bomb, uint16_t cell) {
    const uint8_t tile = uint8_t(wram::tile(cell));
    if ((tile & tile::Occupied) && tile != tile::Item && tile != kLetsBombsPass) return false;
    const auto there = find_object([&](Object o) {
        const bool counts = !(o.u16(Object::Flags) & kAbsentFlag) && (o.u16(Object::Kind) & kKindGroup) != kUntouchedGroup &&
                            !(o.u16(Object::Status) & kDead);
        return counts && o.u16(Object::Cell) == cell;
    });
    if (!there) return true;
    if (there->ptr() >= kFirstNonPlayer || !(bomb.state() & kPowerBomb)) return false;
    Player(there->ptr()).knock_down();
    return true;
}

// The step of one frame.
class Walk {
public:
    explicit Walk(const Player &p) : p_(p), o_(p.ptr()), x_(o_.u16(Object::X)), y_(o_.u16(Object::Y)) {}

    void go(const Way &way);
    void go_diagonally(const Way &sideways, const Way &upright);

private:
    uint16_t tile_at(uint16_t x, uint16_t y) const;
    void look_ahead(const Way &way);
    uint16_t look_at(const Corner &corner) const;
    bool saw_wall(const Corner &corner) const { return solid(p_.u8(corner.seen)); }

    void stop(const Axis &axis) const { &axis == &kX ? o_.stop_x() : o_.stop_y(); }
    void put_back(const Axis &axis) const;
    void stop_and_put_back(const Axis &axis) const { stop(axis); put_back(axis); }

    bool rolling_bomb_ahead(const Way &way) const;
    bool bomb_ahead(const Way &way) const;
    void back_to_cell_before(const Axis &axis) const;
    bool walled_in(const Way &way) const;
    void back_out(const Way &way);
    void slip_round(const Way &way) const;
    bool block_can_move(const Way &way) const;
    void push_block() const;

    Player p_;
    Object o_;
    uint16_t x_, y_;                              // where it stood when the step began
    uint16_t ahead_ = 0;                          // the tile ahead
};

// A tile as this player sees it.
uint16_t Walk::tile_at(uint16_t x, uint16_t y) const {
    const uint16_t tile = stage::Map::tile_under(x, y).tile;
    return tile == tile::SoftBlock && p_.u8(Object::SoftBlockOpened) ? kOpenedBlock : tile;
}

// C0:AE99, B2A3, B3D1, B819
void Walk::look_ahead(const Way &way) {
    const bool sideways = &way.along == &kX;
    ahead_ = tile_at(uint16_t(x_ + (sideways ? way.edge : 0)), uint16_t(y_ + (sideways ? 0 : way.edge)));
    p_.u8(way.seen) = uint8_t(ahead_);
}

// C0:BEFE, BF37, BF70, BFA9
uint16_t Walk::look_at(const Corner &corner) const {
    const uint16_t tile = tile_at(uint16_t(o_.u16(Object::X) + corner.x), uint16_t(o_.u16(Object::Y) + corner.y));
    p_.u8(corner.seen) = uint8_t(tile);
    return uint8_t(tile);
}

// C0:B951, B968
void Walk::put_back(const Axis &axis) const {
    p_.u16(axis.fraction) = wram::u16(axis.was_fraction);
    p_.u16(axis.at) = wram::u16(axis.was);
}

// C0:AA13, AA93, AB0F, AB8B  A bomb that rolls or rides a belt right in front of it.
bool Walk::rolling_bomb_ahead(const Way &way) const {
    const uint16_t along = p_.u16(way.along.at), across = p_.u16(way.across.at);
    return find_object([&](Object bomb) {
        if (bomb.ptr() < kFirstNonPlayer) return false;
        const bool moves = bomb.u16(Object::Kind) == kSlidingKind || (bomb.u16(Object::Status) & kRolls) ||
                           (bomb.u16(off::Mode) & kOnBelt);
        if (!moves) return false;
        uint16_t beside = uint16_t(bomb.u16(way.across.at) - across);
        if (beside & 0x8000) beside = uint16_t(-beside);
        if (beside >= kBesides) return false;
        const uint16_t there = bomb.u16(way.along.at);
        const uint16_t gap = way.forth ? uint16_t(there - along) : uint16_t(along - there);
        return gap != 0 && gap < kTouches;
    }).has_value();
}

// C1:0169, 01A0, 01D7, 020E  It stands on a bomb. Unless it was on it before (or walks through bombs), it
// is put on the middle of the cell it came from.
void Walk::back_to_cell_before(const Axis &axis) const {
    if (p_.u8(kBombPass)) return;
    const uint16_t x = &axis == &kX ? uint16_t(wram::u16(kX.was)) : uint16_t(p_.u16(kX.at));
    const uint16_t y = &axis == &kY ? uint16_t(wram::u16(kY.was)) : uint16_t(p_.u16(kY.at));
    if (stage::Map::tile_under(x, y).tile == tile::BombTicking) return;
    stop_and_put_back(axis);
    o_.update_cell();
    o_.stop_y();
    o_.stop_x();
    const stage::CellCentre centre = stage::Map::centre(p_.u16(off::Cell));
    p_.u16(kX.at) = centre.x;
    p_.u16(kY.at) = centre.y;
    wram::u16(axis.was_fraction) = p_.u16(axis.fraction);
    wram::u16(axis.was) = p_.u16(axis.at);
}

// Whether it is about to walk into a bomb. One that stands on a bomb looks at the cell after that.
bool Walk::bomb_ahead(const Way &way) const {
    if (!holds_bomb(p_.u8(off::Tile))) return holds_bomb(ahead_);
    back_to_cell_before(way.along);
    return holds_bomb(wram::tile(uint16_t(p_.u16(off::Cell) + way.cell_step)));
}

// C0:AED4, B2DE, B40C, B854
void Walk::go(const Way &way) {
    stop(way.across);
    if (rolling_bomb_ahead(way)) {
        put_back(kX);
        put_back(kY);
        return;
    }
    look_ahead(way);
    if (bomb_ahead(way) && (p_.kick() || !p_.u8(kBombPass))) {
        stop_and_put_back(way.along);
        return;
    }
    look_at(way.far_corner);
    look_at(way.near_corner);
    if (saw_wall(way.far_corner) && saw_wall(way.near_corner)) {
        back_out(way);
        o_.stop_x();
        o_.stop_y();
        push_block();
    } else {
        slip_round(way);
    }
}

// C0:B252, B380, B4B6, B8FE  Pixel by pixel out of the wall ahead.
void Walk::back_out(const Way &way) {
    uint16_t &at = &way.along == &kX ? x_ : y_;
    const uint16_t back = way.forth ? uint16_t(-1) : 1;
    const bool sideways = &way.along == &kX;
    while (solid(tile_at(uint16_t(x_ + (sideways ? way.edge : 0)), uint16_t(y_ + (sideways ? 0 : way.edge)))))
        at = uint16_t(at + back);
    p_.u16(way.along.at) = at;
}

// C0:B97B, BAA4, BBCD, BCF6  With one corner at a wall it goes round the block, at the speed it walks at.
void Walk::slip_round(const Way &way) const {
    p_.u16(kPushed) = way.facing;
    const bool far_blocked = saw_wall(way.far_corner);
    if (!far_blocked && !saw_wall(way.near_corner)) return;
    const Axis &axis = way.across;
    if (solid(ahead_)) {
        put_back(way.along);
        p_.u16(kPushed) = far_blocked ? axis.back : axis.forth;
    }
    const uint32_t was = uint32_t(wram::u16(axis.was)) << 16 | wram::u16(axis.was_fraction);
    const uint32_t speed = uint32_t(p_.u16(axis.speed)) << 16 | p_.u16(axis.speed_fraction);
    const uint32_t now = far_blocked ? was - speed : was + speed;
    p_.u16(axis.fraction) = uint16_t(now);
    p_.u16(axis.at) = uint16_t(now >> 16);
    // The corner on the other side must not end up in the next wall.
    const Corner &corner = far_blocked ? way.near_corner : way.far_corner;
    while (true) {
        const uint16_t tile = look_at(corner);
        if (tile == tile::BombTicking) {
            if (p_.u8(kBombPass)) return;
            p_.u16(kPushed) = way.facing;
            o_.stop_y();
            o_.stop_x();
            const stage::CellCentre centre = stage::Map::centre(p_.u16(off::Cell));
            p_.u16(kX.at) = centre.x;
            p_.u16(kY.at) = centre.y;
            return;
        }
        if (!solid(tile)) return;
        p_.u16(axis.at) += far_blocked ? 1 : uint16_t(-1);
    }
}

// C0:B505, B54E, B597, B5E2  Both corners of that side are at a wall: no step that way.
bool Walk::walled_in(const Way &way) const {
    look_at(way.far_corner);
    look_at(way.near_corner);
    if (!saw_wall(way.far_corner) || !saw_wall(way.near_corner)) return false;
    stop_and_put_back(way.along);
    return true;
}

// C0:B62D, B6A8, B723, B79E  It walks one of the two ways: the one that is open, or else it goes on the way
// it faces unless a corner is in the way.
void Walk::go_diagonally(const Way &sideways, const Way &upright) {
    look_ahead(sideways);
    look_ahead(upright);
    const bool side_shut = walled_in(sideways), upright_shut = walled_in(upright);
    if (side_shut && upright_shut) return;
    bool go_upright = side_shut;
    if (!side_shut && !upright_shut) {
        const bool faces_upright = p_.u16(off::Facing) == upright.facing;
        const Way &other = faces_upright ? sideways : upright;
        const bool corner = saw_wall(other.far_corner) || saw_wall(other.near_corner);
        go_upright = faces_upright == corner;
    }
    stop_and_put_back(go_upright ? sideways.along : upright.along);
    go(go_upright ? upright : sideways);
}

// C0:AC4B, AC8D  A soft block that is not dissolving, with room for it behind.
bool Walk::block_can_move(const Way &way) const {
    const uint16_t cell = uint16_t(p_.u16(off::Cell) + way.cell_step);
    if (uint8_t(wram::tile(cell)) != tile::SoftBlock || blocks::DissolvingBlock::on(cell)) return false;
    const uint16_t behind = uint16_t(cell + way.cell_step);
    const uint8_t tile = uint8_t(wram::tile(behind));
    if ((tile & tile::Occupied) && tile != tile::Item) return false;
    return !find_object([&](Object o) { return o.u16(Object::Cell) == behind; });
}

// C0:ACD4  In stage 1-2 the soft block it walks against moves off.
void Walk::push_block() const {
    if (stage_number() != kStagePushes) return;
    const Way *way = way_of(o_.heading());
    if (!way) return;
    wram::u16(kLastStep) = way->cell_step;
    if (!block_can_move(*way)) return;
    const uint16_t cell = uint16_t(p_.u16(off::Cell) + way->cell_step), gfx = uint16_t(p_.u16(kGfxCell) + way->gfx_step);
    auto spawned = Object::spawn_from(rom::kPushedBlockRecord, wram::u16(kListTag));
    if (!spawned) return;
    const thrown::Thrown block(*spawned);
    block.u16(kGfxCell) = gfx;
    block.roll_off(o_, cell, way->facing, way->cell_step);
    block.u16(thrown::Thrown::Sprite) = kPushedBlockPicture;
    stage::Map::restore(cell, gfx);
}


// A player that walks: the steps only this file needs.
class AtWalls : public Player {
public:
    explicit AtWalls(const Player &p) : Player(p) {}
    bool moved() const;
    void steer_shuttle() const;
    void turn() const;
};
}  // namespace

// C0:A92A  It moved in this frame (on rails that is not asked).
bool AtWalls::moved() const {
    if (stage_number() == kStageOnRails) return true;
    return u16(kX.at) != wram::u16(kX.was) || u16(kY.at) != wram::u16(kY.was);
}

// C0:A94F  On a shuttle the pad only turns the player: one direction, and the bomb button.
void AtWalls::steer_shuttle() const {
    const uint16_t held = u16(off::Pad), across = held & kAcross;
    const uint16_t direction = across ? across : uint16_t(held & kUpDown);
    u16(off::Pad) = direction | (held & kBombPadBit);
    u16(kPushed) = facing_code(direction);
}

// C0:A98E
void Player::mind_the_walls() const {
    const AtWalls self(*this);
    const bool battle = wram::u16(addr::GameModeFlags) & game_mode::Battle;
    if (!battle && (u16(off::Mode) & mode::Absent)) {
        if (Object(u16(off::Louie) | 0x8000).u16(Object::Kind) != kShuttle) return;
        self.steer_shuttle();
        self.turn();
        return;
    }
    const Object o(ptr());
    const uint16_t to = o.heading();
    if (!self.moved()) return;
    if (u8(off::Tile) == kHeldInPlace) {
        o.stop_x();
        o.stop_y();
        for (const Axis *axis : {&kX, &kY}) {
            u16(axis->fraction) = wram::u16(axis->was_fraction);
            u16(axis->at) = wram::u16(axis->was);
        }
        return;
    }
    u16(kPushed) = 0;
    const Way *sideways = way_of(to & kAcross), *upright = way_of(to & kUpDown);
    Walk walk(*this);
    if (sideways && upright) walk.go_diagonally(*sideways, *upright);
    else if (sideways && !(to & kUpDown)) walk.go(*sideways);
    else if (upright && !(to & kAcross)) walk.go(*upright);
    else return;
    self.turn();
}

// C0:AE25  It faces the way it is pushed, or the way the pad says.
void AtWalls::turn() const {
    if (u16(off::Mode) & kFacingFixed) return;
    const uint16_t held = u16(off::Pad) & heading::Any, stage = stage_number();
    const bool pad_only = stage == kStageIcy || stage == kStagePushes || stage == kStageOnRails;
    uint16_t to = pad_only ? 0 : uint16_t(u16(kPushed));
    if (!to) to = facing_code(held & kAcross ? held & kAcross : held & kUpDown);
    if (!to || to == u16(off::Facing)) return;
    u16(off::Facing) = to;
    u16(off::Sprite) = to;
    u16(off::Ctrl) = (u16(off::Ctrl) | kTurnBits) & kTurnMask;
}

// C0:AFAF, B1F8, B155  It stops at the bomb it ran into and, if it can, kicks it: whether the bomb rolls off.
bool Player::kick() const {
    const Object o(ptr());
    o.stop_x();
    o.stop_y();
    if (!u8(kKicks)) return false;
    const Way *way = way_of(u16(off::Pad) & heading::Any);
    if (!way) return false;
    wram::u16(kLastStep) = way->cell_step;
    const auto bomb = bomb_on(uint16_t(u16(off::Cell) + way->cell_step));
    if (!bomb || bomb->fuse() < kKickableFuse) return false;
    if (!can_roll_onto(*bomb, uint16_t(bomb->cell() + way->cell_step))) return false;
    return thrown::Thrown::roll_from(*bomb, o, way->facing, way->cell_step, wram::u16(kListTag)).has_value();
}

}  // namespace player
