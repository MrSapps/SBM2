// The hunt of the mini-bosses.
#include "enemy_hunt.hpp"
#include "bombs.hpp"
#include "enemy_fields.hpp"
#include "object_list.hpp"
#include "tables.hpp"
#include "stage.hpp"
#include "tiles.hpp"
#include "shared_constants.hpp"
#include "cells.hpp"

namespace enemy {
namespace {

constexpr uint16_t kMapSize = 0x2000;
constexpr uint16_t kSolid = 0x0080;
constexpr uint16_t kBombTile = 0x43;
constexpr uint16_t kFlameTile = 0x01;
constexpr uint16_t kCornered = 0x4000;          // no way on: it stands (or tries the player's other side)
constexpr uint16_t kFleeing = 0x8000;           // in a blast or on a bomb: it looks for a corridor out
constexpr uint16_t kInCorridor = 0x2000;        // ... it walks one
constexpr uint16_t kHuntKeep = 0x0FFF;          // what a corridor walk keeps when it ends
// The ways out of a blast: the cells along each, and those beside it.
struct Corridor { Heading heading; uint16_t step, side1, side2; bool bounded; };
constexpr Corridor kRightCorridor{Heading::Right, 0x0002, 0xFF80, 0x0080, false};
constexpr Corridor kLeftCorridor{Heading::Left, 0xFFFE, 0xFF80, 0x0080, false};
constexpr Corridor kUpCorridor{Heading::Up, 0xFF80, 0xFFFE, 0x0002, true};
constexpr Corridor kDownCorridor{Heading::Down, 0x0080, 0xFFFE, 0x0002, false};
// What was found in one: whether it leads out, by a side cell perhaps, the second one perhaps; the cells to its end.
constexpr uint16_t kLeadsOut = 0x8000, kSideExit = 0x0002, kSecondSide = 0x0001;
struct Found { uint16_t flags, length; };
constexpr uint16_t kWallTile = 0x0E, kBarsBombs = 0x0040;
constexpr HeadingAnims kStandAnims{0x02, 0x06, 0x04, 0x00};
constexpr uint16_t kOccupyingKind = 0x0100, kOccupyingType = 0x29;
constexpr uint16_t kFirstObject = 0x8400;       // objects from here on can occupy a cell
// A bomb a mini-boss lays.
constexpr uint16_t kLaidState = 0x8800, kLaidFuse = 0x48, kLaidOwner = 1, kLaidTimer = 1, kLaidAttr = 0x10;
// What a reset clears, as byte offsets in the record: 0x4A-0x4E, 0x6C / 0x6E, 0xAC / 0xAE, 0xBA-0xBE (and the
// range 0xC0-0xDF).
constexpr uint16_t kHuntFields[] = {0x4A, 0x4C, 0x4E, 0x6C, 0x6E, 0xAC, 0xAE, 0xBA, 0xBC, 0xBE};

bool free_cell(uint16_t cell) {
    uint16_t tile = cells::tile(cell);
    return !(tile & kSolid) && tile != kBombTile && !cells::blast(cell);
}
// The side cells of a corridor: also tile 1 stops it.
bool side_open(uint16_t cell) {
    uint16_t tile = cells::tile(cell);
    return tile != kBombTile && tile != kFlameTile && !(tile & kSolid) && !cells::blast(cell);
}
// The cell step of a set of heading bits (right, left, down, then up) and the heading itself.
uint16_t step_of(uint16_t bits) {
    return (bits & uint16_t(Heading::Right)) ? 0x0002
         : (bits & uint16_t(Heading::Left))  ? 0xFFFE
         : (bits & uint16_t(Heading::Down))  ? 0x0080
                                             : 0xFF80;
}
Heading way_of(uint16_t bits) {
    return (bits & uint16_t(Heading::Right)) ? Heading::Right
         : (bits & uint16_t(Heading::Left))  ? Heading::Left
         : (bits & uint16_t(Heading::Down))  ? Heading::Down
                                             : Heading::Up;
}
// From `cell` along the corridor's step while the cells are in a blast. It leads out at a cell out of the blast, or
// with an open side cell.
Found scan_corridor(uint16_t cell, const Corridor &c) {
    uint16_t length = 0;
    for (uint16_t at = cell;;) {
        at = uint16_t(at + c.step);
        if (c.bounded && at >= kMapSize) return {0, length};
        const uint16_t tile = cells::tile(at);
        if (tile == kWallTile || tile == kBombTile || tile == kFlameTile || (tile & kSolid)) return {0, length};
        ++length;
        if (!cells::blast(at)) return {kLeadsOut, length};
        if (side_open(uint16_t(at + c.side1))) return {kLeadsOut | kSideExit, length};
        if (side_open(uint16_t(at + c.side2))) return {kLeadsOut | kSideExit | kSecondSide, length};
    }
}

}  // namespace

void Hunt::step() const {
    keep_to_lane();
    uint16_t tile = cells::tile(r_->target);
    if (tile == kBombTile || (tile & kSolid)) {
        stop_at_cell_centre();                              // blocked: it stopped and decides
        r_->target = r_->cell;
    } else {
        if (r_->cell != r_->target) return;           // not on its target cell yet
        if (!near_cell_centre(tables::enemy_centre_tolerance(r_->speed))) return;
    }
    decide();
    count_to_bomb();
}

void Hunt::decide() const {
    g_state->hunt.cleared = 0;
    if (!(g_state->hunt.state & (kCornered | kFleeing))) {
        aim();
        pick_way();
    }
    uint16_t state = g_state->hunt.state;
    if (state & kCornered) return escape();
    if (state & kFleeing) return flee();
    if (r_->heading == g_state->hunt.way) {
        r_->target = uint16_t(r_->cell + r_->step);
        return;
    }
    stop_at_cell_centre();
    head(way_of(g_state->hunt.way));
}

void Hunt::aim() const {
    uint16_t dx = uint16_t(r_->x - first_player()->x);
    uint16_t towards_x = uint16_t(Heading::Left);
    if (dx & 0x8000) {
        dx = uint16_t(-dx);
        towards_x = uint16_t(Heading::Right);
    }
    g_state->hunt.towards_player_x = towards_x;
    uint16_t dy = uint16_t(r_->y - first_player()->y);
    uint16_t towards_y = uint16_t(Heading::Up);
    if (dy & 0x8000) {
        dy = uint16_t(-dy);
        towards_y = uint16_t(Heading::Down);
    }
    g_state->hunt.towards_player_y = towards_y;
    uint16_t way = dy >= dx ? towards_y : towards_x;
    g_state->hunt.towards_player = way;
    g_state->hunt.way = way;
}

void Hunt::pick_way() const {
    g_state->hunt.state = 0;
    const uint16_t cell = r_->cell;
    if (free_cell(uint16_t(cell + step_of(g_state->hunt.towards_player)))) return;
    uint16_t other = g_state->hunt.towards_player_x;
    if (other == g_state->hunt.towards_player) other = g_state->hunt.towards_player_y;
    if (free_cell(uint16_t(cell + step_of(other)))) {
        g_state->hunt.way = other;
        return;
    }
    if (!cells::blast(cell) && cells::tile(cell) != kBombTile) {
        stand_still();
        g_state->hunt.state = kCornered;
        r_->bomb_countdown = 0xFFFF;
        return;
    }
    g_state->hunt.state = kFleeing;
}

void Hunt::stand_still() const {
    stop_at_cell_centre();
    r_->animation_number = heads(Heading::Right) ? kStandAnims.right
                    : heads(Heading::Left)  ? kStandAnims.left
                    : heads(Heading::Down)  ? kStandAnims.down
                                            : kStandAnims.up;
    r_->timer = 0;
    r_->animation_flags &= uint16_t(~kRestartAnim);
}

void Hunt::head(Heading heading) const {
    r_->heading = uint16_t(heading);
    r_->animation_number = kChaseAnims.of(heading);
    uint16_t step = step_of(uint16_t(heading));
    r_->step = step;
    r_->target = uint16_t(r_->cell + step);
    stage::CellCentre at = stage::Map::centre(r_->cell);
    r_->x = at.x;
    r_->y = at.y;
    r_->animation_flags &= uint16_t(~kRestartAnim);
    set_velocity();
}

void Hunt::corner_check() const {
    const uint16_t cell = r_->cell;
    uint16_t walls = 0;
    for (uint16_t step : {uint16_t(0x0002), uint16_t(0xFFFE), uint16_t(0x0080), uint16_t(0xFF80)}) {
        uint16_t tile = cells::tile(uint16_t(cell + step));
        if ((tile & kSolid) || tile == kBombTile) walls++;
    }
    if (walls == 3) lay_bomb();
}

void Hunt::escape() const {
    corner_check();
    const uint16_t cell = r_->cell;
    if (cells::tile(cell) == kBombTile || cells::blast(cell)) {
        g_state->hunt.state = kFleeing;
        flee();
        return;
    }
    uint16_t way = g_state->hunt.towards_player_x;
    if (!free_cell(uint16_t(cell + step_of(way)))) {
        way = g_state->hunt.towards_player_y;
        if (!free_cell(uint16_t(cell + step_of(way)))) return;
    }
    g_state->hunt.way = way;
    g_state->hunt.state = g_state->hunt.state & uint16_t(~kCornered);
    stop_at_cell_centre();
    r_->bomb_countdown = 1;
    head(way_of(way));
}

void Hunt::flee() const {
    if (!(g_state->hunt.state & kInCorridor)) return find_corridor();
    if (g_state->hunt.corridor_flags & kSideExit) take_side_exit();
    g_state->hunt.state = g_state->hunt.state & kHuntKeep;
}

void Hunt::find_corridor() const {
    for (const Corridor *c : {&kRightCorridor, &kLeftCorridor, &kDownCorridor, &kUpCorridor}) {
        const Found found = scan_corridor(r_->cell, *c);
        if (!(found.flags & kLeadsOut)) continue;
        g_state->hunt.state = g_state->hunt.state | kInCorridor;
        // walk it to its end
        if (r_->heading != uint16_t(c->heading)) stop_at_cell_centre();
        head(c->heading);
        r_->target = uint16_t(r_->cell + found.length * c->step);
        g_state->hunt.corridor_way = uint16_t(c->heading);
        g_state->hunt.corridor_flags = found.flags;
        return;
    }
    stand_still();
    g_state->hunt.state = kCornered;
}

void Hunt::take_side_exit() const {
    stop_at_cell_centre();
    bool second = g_state->hunt.corridor_flags & kSecondSide;
    if (g_state->hunt.corridor_way < uint16_t(Heading::Down))
        head(second ? Heading::Down : Heading::Up);
    else
        head(second ? Heading::Right : Heading::Left);
}

bool Hunt::way_blocked() const {
    uint16_t at = r_->cell;
    for (int n = 0; n < 2; n++) {
        at = uint16_t(at + r_->step);
        uint16_t tile = cells::tile(at);
        if (tile == kBombTile || tile == kFlameTile || (tile & kSolid) || cells::blast(at)) return true;
    }
    return false;
}

void Hunt::count_to_bomb() const {
    if (way_blocked()) return;
    uint16_t count = r_->bomb_countdown;
    if (count) {
        if (count & 0x8000) {
            count = r_->bomb_interval;
            r_->bomb_countdown = count;
        }
        count--;
        if (count) {
            r_->bomb_countdown = count;
            return;
        }
    }
    lay_bomb();
}

void Hunt::lay_bomb() const {
    if (r_->action) return;                            // it carries something
    if (!r_->kit.bombs_left) return;
    const uint16_t cell = r_->cell;
    if (cells::tile(cell) & kBarsBombs) return;
    // An item or an object of kind kOccupyingType on the cell bars the bomb.
    for (const Object &o : object_list::all()) {
        if (o.ptr() < kFirstObject) continue;
        uint16_t kind = o->kind;
        if (!(kind & kOccupyingKind) && (kind & 0x3F) != kOccupyingType) continue;
        if (o->cell == cell) return;
    }
    r_->bomb_countdown = r_->bomb_interval;
    r_->kit.bombs_left = uint8_t(r_->kit.bombs_left - 1);
    r_->kit.placed = uint8_t(r_->kit.placed + 1);
    uint16_t gfx = note_gfx_cell();
    auto bomb = bombs::Bomb::allocate();
    if (!bomb) return;                                      // no free bomb slot (its counts went all the same)
    bomb->state() = kLaidState;
    bomb->gfx() = gfx;
    bomb->cell() = cell;
    bomb->fuse() = kLaidFuse;
    bomb->serial() = 0;
    bomb->timer() = kLaidTimer;
    bomb->frame() = 0;
    bomb->range() = r_->kit.range;
    bomb->owner() = kLaidOwner;
    bomb->attributes() = kLaidAttr;
    for (bombs::Side side : {bombs::Side::Up, bombs::Side::Down, bombs::Side::Left, bombs::Side::Right})
        bomb->extend(side);
    cells::tile(cell) = kBombTile;
}

void Hunt::reset() const {
    r_->step = r_->target = r_->wait = 0;
    r_->heading = r_->pad = 0;
    r_->flight = 0;
    r_->clear_own_fields();
}

}  // namespace enemy
