// The player against the map (player.hpp): it walks until something solid is ahead, slips round the
// corners of blocks, kicks the bombs it runs into and pushes blocks.
//
// Replaces C0:A92A-AC4A, AC4B-AE98, AE99-B154, B252-BE75 without the bomb kick (thrown.cpp), BEFE-BFE1,
// and C1:0143-0244.
#include <optional>

#include "blocks.hpp"
#include "bombs.hpp"
#include "object_list.hpp"
#include "objects.hpp"
#include "player.hpp"
#include "wram.hpp"
#include "stage.hpp"
#include "thrown.hpp"
#include "tiles.hpp"
#include "shared_constants.hpp"
#include "data.hpp"

// The tables in the ROM that only this file reads.
namespace rom {
// The record a dissolving block's debris starts from, and the ember object's table.
constexpr data::Ref kPushedBlockRecord = data::Name::PlayerWallsPushedBlockRecord;
}  // namespace rom

namespace player {
namespace {

// Player fields.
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

constexpr uint16_t kSlidingKind = 0xEF, kRolls = 0x0020, kOnBelt = 0x0200;   // Kind, Status, Mode of a bomb on the move
constexpr uint16_t kAbsentFlag = 0x8000, kKindGroup = 0x0F00, kUntouchedGroup = 0x0400, kDead = 0x0800;   // Flags, Kind, Status
constexpr uint16_t kLetsBombsPass = 0x50;         // an occupied cell bombs roll onto all the same
constexpr uint16_t kPowerBomb = 0x0002;           // (of a bomb's animation set)
constexpr uint8_t kKickableFuse = 3;              // ticks a bomb must have left
constexpr uint16_t kBesides = 8, kTouches = 15;   // pixels: how near such a bomb has to be, across and ahead

uint16_t stage_number() { return g_state->stage.number; }
bool solid(uint16_t tile) { return tile & tile::Solid; }
bool holds_bomb(uint16_t tile) { return (tile & tile::TypeMask) == tile_type::Bomb; }

// One axis of the position; `was`: where the player was before this frame's step (Player::save_motion).
struct Axis {
    ObjectRecord::Word at, fraction;
    ObjectRecord::Word speed, speed_fraction;               // how fast it can go
    uint16_t GameState::Place::*was, GameState::Place::*was_fraction;
    uint16_t back, forth;                         // the Facing codes
};
constexpr Axis kX{&ObjectRecord::x, &ObjectRecord::x_fraction, &ObjectRecord::x_fast, &ObjectRecord::x_fast_fraction,
                    &GameState::Place::x, &GameState::Place::x_fraction, thrown::Left, thrown::Right};
constexpr Axis kY{&ObjectRecord::y, &ObjectRecord::y_fraction, &ObjectRecord::y_fast, &ObjectRecord::y_fast_fraction,
                    &GameState::Place::y, &GameState::Place::y_fraction, thrown::Up, thrown::Down};

// The corners of the player's body, and where it keeps the tile last seen there.
struct Corner { int16_t x, y; ObjectRecord::Byte seen; };
constexpr Corner kBottomRight{7, 8, &ObjectRecord::tile_bottom_right}, kTopRight{7, -7, &ObjectRecord::tile_top_right}, kTopLeft{-8, -7, &ObjectRecord::tile_top_left}, kBottomLeft{-8, 8, &ObjectRecord::tile_bottom_left};

// The four ways to walk.
struct Way {
    uint16_t facing;
    const Axis &along, &across;
    bool forth;
    int16_t edge;                                 // from the middle of the body
    ObjectRecord::Byte seen;                      // where it keeps the tile seen ahead
    uint16_t cell_step, gfx_step;
    const Corner &far_corner, &near_corner;       // of that side: the lower or right one, the upper or left one
};
constexpr Way kRight{thrown::Right, kX, kY, true, 7, &ObjectRecord::tile_right, 2, 2, kBottomRight, kTopRight};
constexpr Way kLeft{thrown::Left, kX, kY, false, -8, &ObjectRecord::tile_left, uint16_t(-2), uint16_t(-2), kBottomLeft, kTopLeft};
constexpr Way kDown{thrown::Down, kY, kX, true, 8, &ObjectRecord::tile_below, 0x80, 0x40, kBottomRight, kBottomLeft};
constexpr Way kUp{thrown::Up, kY, kX, false, -7, &ObjectRecord::tile_above, uint16_t(-0x80), uint16_t(-0x40), kTopRight, kTopLeft};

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
    for (const Object &o : object_list::all())
        if (matches(o)) return o;
    return std::nullopt;
}

// The kick leaves its bomb here (the slot after the last if there was none): a rolling bomb that hops
// over something takes its kind from it (Thrown::hop_over).
void note_kicked(const bombs::Bomb &bomb) { g_state->bombs.last_kicked = bomb.ptr(); }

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
    const uint8_t tile = uint8_t(cells::tile(cell));
    if ((tile & tile::Occupied) && tile != tile::Item && tile != kLetsBombsPass) return false;
    const auto there = find_object([&](Object o) {
        const bool counts = !(o->flags & kAbsentFlag) && (o->kind & kKindGroup) != kUntouchedGroup &&
                            !(o->status & kDead);
        return counts && o->cell == cell;
    });
    if (!there) return true;
    if (there->ptr() >= kFirstNonPlayer || !(bomb.state() & kPowerBomb)) return false;
    Player(there->ptr()).knock_down();
    return true;
}

// The step of one frame.
class Walk {
public:
    explicit Walk(const Player &p) : p_(p), o_(p.ptr()), x_(o_->x), y_(o_->y) {}

    void go(const Way &way);
    void go_diagonally(const Way &sideways, const Way &upright);

private:
    uint16_t tile_at(uint16_t x, uint16_t y) const;
    void look_ahead(const Way &way);
    uint16_t look_at(const Corner &corner) const;
    bool saw_wall(const Corner &corner) const { return solid(p_->*corner.seen); }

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
    return tile == tile::SoftBlock && p_->kit.block_pass ? kOpenedBlock : tile;
}

// C0:AE99, B2A3, B3D1, B819
void Walk::look_ahead(const Way &way) {
    const bool sideways = &way.along == &kX;
    ahead_ = tile_at(uint16_t(x_ + (sideways ? way.edge : 0)), uint16_t(y_ + (sideways ? 0 : way.edge)));
    p_->*way.seen = uint8_t(ahead_);
}

// C0:BEFE, BF37, BF70, BFA9
uint16_t Walk::look_at(const Corner &corner) const {
    const uint16_t tile = tile_at(uint16_t(o_->x + corner.x), uint16_t(o_->y + corner.y));
    p_->*corner.seen = uint8_t(tile);
    return uint8_t(tile);
}

// C0:B951, B968
void Walk::put_back(const Axis &axis) const {
    p_->*axis.fraction = g_state->player.before.*axis.was_fraction;
    p_->*axis.at = g_state->player.before.*axis.was;
}

// C0:AA13, AA93, AB0F, AB8B  A bomb that rolls or rides a belt right in front of it.
bool Walk::rolling_bomb_ahead(const Way &way) const {
    const uint16_t along = p_->*way.along.at, across = p_->*way.across.at;
    return find_object([&](Object bomb) {
        if (bomb.ptr() < kFirstNonPlayer) return false;
        const bool moves = bomb->kind == kSlidingKind || (bomb->status & kRolls) ||
                           (bomb->mode & kOnBelt);
        if (!moves) return false;
        uint16_t beside = uint16_t(bomb->*way.across.at - across);
        if (beside & 0x8000) beside = uint16_t(-beside);
        if (beside >= kBesides) return false;
        const uint16_t there = bomb->*way.along.at;
        const uint16_t gap = way.forth ? uint16_t(there - along) : uint16_t(along - there);
        return gap != 0 && gap < kTouches;
    }).has_value();
}

// C1:0169, 01A0, 01D7, 020E  It stands on a bomb. Unless it was on it before (or walks through bombs), it
// is put on the middle of the cell it came from.
void Walk::back_to_cell_before(const Axis &axis) const {
    if (p_->kit.bomb_pass) return;
    const uint16_t x = &axis == &kX ? g_state->player.before.*kX.was : p_->x;
    const uint16_t y = &axis == &kY ? g_state->player.before.*kY.was : p_->y;
    if (stage::Map::tile_under(x, y).tile == tile::BombTicking) return;
    stop_and_put_back(axis);
    o_.update_cell();
    o_.stop_y();
    o_.stop_x();
    const stage::CellCentre centre = stage::Map::centre(p_->cell);
    p_->x = centre.x;
    p_->y = centre.y;
    g_state->player.before.*axis.was_fraction = p_->*axis.fraction;
    g_state->player.before.*axis.was = p_->*axis.at;
}

// Whether it is about to walk into a bomb. One that stands on a bomb looks at the cell after that.
bool Walk::bomb_ahead(const Way &way) const {
    if (!holds_bomb(p_->tile)) return holds_bomb(ahead_);
    back_to_cell_before(way.along);
    return holds_bomb(cells::tile(uint16_t(p_->cell + way.cell_step)));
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
    if (bomb_ahead(way) && (p_.kick() || !p_->kit.bomb_pass)) {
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
    p_->*way.along.at = at;
}

// C0:B97B, BAA4, BBCD, BCF6  With one corner at a wall it goes round the block, at the speed it walks at.
void Walk::slip_round(const Way &way) const {
    p_->pushed = way.facing;
    const bool far_blocked = saw_wall(way.far_corner);
    if (!far_blocked && !saw_wall(way.near_corner)) return;
    const Axis &axis = way.across;
    if (solid(ahead_)) {
        put_back(way.along);
        p_->pushed = far_blocked ? axis.back : axis.forth;
    }
    const uint32_t was = uint32_t((g_state->player.before.*axis.was)) << 16 | (g_state->player.before.*axis.was_fraction);
    const uint32_t speed = uint32_t(p_->*axis.speed) << 16 | p_->*axis.speed_fraction;
    const uint32_t now = far_blocked ? was - speed : was + speed;
    p_->*axis.fraction = uint16_t(now);
    p_->*axis.at = uint16_t(now >> 16);
    // The corner on the other side must not end up in the next wall.
    const Corner &corner = far_blocked ? way.near_corner : way.far_corner;
    while (true) {
        const uint16_t tile = look_at(corner);
        if (tile == tile::BombTicking) {
            if (p_->kit.bomb_pass) return;
            p_->pushed = way.facing;
            o_.stop_y();
            o_.stop_x();
            const stage::CellCentre centre = stage::Map::centre(p_->cell);
            p_->x = centre.x;
            p_->y = centre.y;
            return;
        }
        if (!solid(tile)) return;
        p_->*axis.at += far_blocked ? 1 : uint16_t(-1);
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
        const bool faces_upright = p_->facing == upright.facing;
        const Way &other = faces_upright ? sideways : upright;
        const bool corner = saw_wall(other.far_corner) || saw_wall(other.near_corner);
        go_upright = faces_upright == corner;
    }
    stop_and_put_back(go_upright ? sideways.along : upright.along);
    go(go_upright ? upright : sideways);
}

// C0:AC4B, AC8D  A soft block that is not dissolving, with room for it behind.
bool Walk::block_can_move(const Way &way) const {
    const uint16_t cell = uint16_t(p_->cell + way.cell_step);
    if (uint8_t(cells::tile(cell)) != tile::SoftBlock || blocks::DissolvingBlock::on(cell)) return false;
    const uint16_t behind = uint16_t(cell + way.cell_step);
    const uint8_t tile = uint8_t(cells::tile(behind));
    if ((tile & tile::Occupied) && tile != tile::Item) return false;
    return !find_object([&](Object o) { return o->cell == behind; });
}

// C0:ACD4  In stage 1-2 the soft block it walks against moves off.
void Walk::push_block() const {
    if (stage_number() != kStagePushes) return;
    const Way *way = way_of(o_.heading());
    if (!way) return;
    g_state->objects.last_step = way->cell_step;
    if (!block_can_move(*way)) return;
    const uint16_t cell = uint16_t(p_->cell + way->cell_step), gfx = uint16_t(p_->place + way->gfx_step);
    auto spawned = Object::spawn_from(rom::kPushedBlockRecord);
    if (!spawned) return;
    const thrown::Thrown block(*spawned);
    block->place = gfx;
    block.roll_off(o_, cell, way->facing, way->cell_step);
    block->animation_set = kPushedBlockPicture;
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
    return r_->x != (g_state->player.before.*kX.was) || r_->y != (g_state->player.before.*kY.was);
}

// C0:A94F  On a shuttle the pad only turns the player: one direction, and the bomb button.
void AtWalls::steer_shuttle() const {
    const uint16_t held = r_->pad, across = held & kAcross;
    const uint16_t direction = across ? across : uint16_t(held & kUpDown);
    r_->pad = direction | (held & kBombPadBit);
    r_->pushed = facing_code(direction);
}

// C0:A98E
void Player::mind_the_walls() const {
    const AtWalls self(*this);
    const bool battle = g_state->mode.flags & game_mode::Battle;
    if (!battle && (r_->mode & mode::Absent)) {
        if (Object(r_->louie | 0x8000)->kind != kShuttle) return;
        self.steer_shuttle();
        self.turn();
        return;
    }
    const Object o(ptr());
    const uint16_t to = o.heading();
    if (!self.moved()) return;
    if (r_->tile == kHeldInPlace) {
        o.stop_x();
        o.stop_y();
        for (const Axis *axis : {&kX, &kY}) {
            r_->*axis->fraction = g_state->player.before.*axis->was_fraction;
            r_->*axis->at = g_state->player.before.*axis->was;
        }
        return;
    }
    r_->pushed = 0;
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
    if (r_->mode & kFacingFixed) return;
    const uint16_t held = r_->pad & heading::Any, stage = stage_number();
    const bool pad_only = stage == kStageIcy || stage == kStagePushes || stage == kStageOnRails;
    uint16_t to = pad_only ? 0 : r_->pushed;
    if (!to) to = facing_code(held & kAcross ? held & kAcross : held & kUpDown);
    if (!to || to == r_->facing) return;
    r_->facing = to;
    r_->animation_set = to;
    r_->control = (r_->control | kTurnBits) & kTurnMask;
}

// C0:AFAF, B1F8, B155  It stops at the bomb it ran into and, if it can, kicks it: whether the bomb rolls off.
bool Player::kick() const {
    const Object o(ptr());
    o.stop_x();
    o.stop_y();
    if (!r_->kit.kicks) return false;
    const Way *way = way_of(r_->pad & heading::Any);
    if (!way) return false;
    g_state->objects.last_step = way->cell_step;
    const auto bomb = bomb_on(uint16_t(r_->cell + way->cell_step));
    if (!bomb || bomb->fuse() < kKickableFuse) return false;
    if (!can_roll_onto(*bomb, uint16_t(bomb->cell() + way->cell_step))) return false;
    return thrown::Thrown::roll_from(*bomb, o, way->facing, way->cell_step).has_value();
}

}  // namespace player
