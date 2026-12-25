// The hunt of the mini-bosses.
#include "enemy_hunt.hpp"
#include "bombs.hpp"
#include "enemy_fields.hpp"
#include "rom.hpp"
#include "stage.hpp"
#include "tiles.hpp"

namespace enemy {
namespace {

constexpr uint16_t kListEnd = 0xFFFF;
constexpr uint16_t kMapSize = 0x2000;
constexpr uint16_t kSolid = 0x0080;
constexpr uint16_t kBombTile = 0x43;
constexpr uint16_t kFlameTile = 0x01;
constexpr uint32_t kHuntCleared = 0x7E5D9E;     // a word every decision clears
constexpr uint32_t kHuntWay = 0x7E5DAA;         // the heading it decided on
constexpr uint32_t kHuntState = 0x7E5DAC;       // the bits below
constexpr uint16_t kCornered = 0x4000;          // no way on: it stands (or tries the player's other side)
constexpr uint16_t kFleeing = 0x8000;           // in a blast or on a bomb: it looks for a corridor out
constexpr uint16_t kInCorridor = 0x2000;        // ... it walks one
constexpr uint16_t kHuntKeep = 0x0FFF;          // what a corridor walk keeps when it ends
constexpr uint32_t kTowardsPlayer = 0x7E5DB0;   // the heading towards the player on the further axis
constexpr uint32_t kTowardsPlayerX = 0x7E5DB2;  // ... along x
constexpr uint32_t kTowardsPlayerY = 0x7E5DB4;  // ... along y
constexpr uint32_t kRunRight = 0x7E5DA0, kRunLeft = 0x7E5DA2, kRunUp = 0x7E5DA4, kRunDown = 0x7E5DA6;
// The corridors out (C1:7CA9-7EB5): a word of flags (bit 15: it leads out; bit 1: a side exit,
// bit 0: on the second side) and the cells to its end.
struct Corridor { Heading heading; uint32_t flags, length; uint16_t step, side1, side2; bool bounded; };
constexpr Corridor kRightCorridor{Heading::Right, 0x7E5DB8, 0x7E5DBA, 0x0002, 0xFF80, 0x0080, false};
constexpr Corridor kLeftCorridor{Heading::Left, 0x7E5DBC, 0x7E5DBE, 0xFFFE, 0xFF80, 0x0080, false};
constexpr Corridor kUpCorridor{Heading::Up, 0x7E5DC0, 0x7E5DC2, 0xFF80, 0xFFFE, 0x0002, true};
constexpr Corridor kDownCorridor{Heading::Down, 0x7E5DC4, 0x7E5DC6, 0x0080, 0xFFFE, 0x0002, false};
constexpr uint16_t kLeadsOut = 0x8000, kSideExit = 0x0002, kSecondSide = 0x0001;
constexpr uint32_t kCorridorWay = 0x7E5DC8;     // the corridor it walks
constexpr uint32_t kCorridorFlags = 0x7E5DCA;   // ... its flags
constexpr uint16_t kWallTile = 0x0E, kBarsBombs = 0x0040;
constexpr uint16_t kBombCountdown = 0xEC;       // frames of free way to its next bomb ($FFFF: reload)
constexpr uint16_t kBombInterval = 0xEA;
constexpr uint16_t kBombsLeft = 0xF1;           // byte
constexpr uint16_t kBombRange = 0xF2;           // byte
constexpr uint16_t kBombsOut = 0xF8;            // byte
constexpr HeadingAnims kStandAnims{0x02, 0x06, 0x04, 0x00};
constexpr uint16_t kOccupyingKind = 0x0100, kOccupyingType = 0x29;
constexpr uint16_t kFirstObject = 0x8400;       // objects from here on can occupy a cell
// A bomb a mini-boss lays (C1:81BB).
constexpr uint16_t kLaidState = 0x8800, kLaidFuse = 0x48, kLaidOwner = 1, kLaidTimer = 1, kLaidAttr = 0x10;
// +$4A-$4E, +$6C/$6E, +$AC/$AE, +$BA-$BE and +$C0..$DF: what a reset clears.
constexpr uint16_t kHuntFields[] = {0x4A, 0x4C, 0x4E, 0x6C, 0x6E, 0xAC, 0xAE, 0xBA, 0xBC, 0xBE};
constexpr uint16_t kMoveBlock = 0xC0, kMoveBlockEnd = 0xE0;

bool free_cell(uint16_t cell) {
    uint16_t tile = wram::tile(cell);
    return !(tile & kSolid) && tile != kBombTile && !wram::blast_map(cell);
}
// The side cells of a corridor: also tile 1 stops it.
bool side_open(uint16_t cell) {
    uint16_t tile = wram::tile(cell);
    return tile != kBombTile && tile != kFlameTile && !(tile & kSolid) && !wram::blast_map(cell);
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
// C1:7FA0  The free run (cells to a blast or a solid tile) up, down, right and left of `cell`.
void measure_runs(uint16_t cell) {
    struct Run { uint32_t count; uint16_t step; };
    for (Run r : {Run{kRunUp, 0xFF80}, Run{kRunDown, 0x0080}, Run{kRunRight, 0x0002}, Run{kRunLeft, 0xFFFE}}) {
        wram::u16(r.count) = 0;
        for (uint16_t at = uint16_t(cell + r.step); !wram::blast_map(at) && !(wram::tile(at) & kSolid);
             at = uint16_t(at + r.step))
            wram::u16(r.count) = uint16_t(wram::u16(r.count) + 1);
    }
}
// C1:7CA9 / 7D5B / 7E08 / 7EB5  From `cell` along the corridor's step (while the cells are in a blast): its
// length, and whether it leads out (a cell out of the blast, or an open side cell).
void scan_corridor(uint16_t cell, const Corridor &c) {
    wram::u16(c.flags) = 0;
    wram::u16(c.length) = 0;
    for (uint16_t at = cell;;) {
        at = uint16_t(at + c.step);
        if (c.bounded && at >= kMapSize) return;
        uint16_t tile = wram::tile(at);
        if (tile == kWallTile || tile == kBombTile || tile == kFlameTile || (tile & kSolid)) return;
        wram::u16(c.length) = uint16_t(wram::u16(c.length) + 1);
        if (!wram::blast_map(at)) {
            wram::u16(c.flags) = uint16_t(wram::u16(c.flags) | kLeadsOut);
            return;
        }
        if (side_open(uint16_t(at + c.side1))) {
            wram::u16(c.flags) = uint16_t((wram::u16(c.flags) | kLeadsOut | kSideExit) & ~kSecondSide);
            return;
        }
        if (side_open(uint16_t(at + c.side2))) {
            wram::u16(c.flags) = uint16_t(wram::u16(c.flags) | kLeadsOut | kSideExit | kSecondSide);
            return;
        }
    }
}

}  // namespace

void Hunt::step() const {
    keep_to_lane();
    uint16_t tile = wram::tile(u16(off_target));
    if (tile == kBombTile || (tile & kSolid)) {
        stop_at_cell_centre();                              // blocked: it stopped and decides
        u16(off_target) = u16(Cell);
    } else {
        if (u16(Cell) != u16(off_target)) return;           // not on its target cell yet
        if (!near_cell_centre(rom::enemy_centre_tolerance(u16(off_speed)))) return;
    }
    decide();
    count_to_bomb();
}

void Hunt::decide() const {
    wram::u16(kHuntCleared) = 0;
    if (!(wram::u16(kHuntState) & (kCornered | kFleeing))) {
        aim();
        pick_way();
    }
    uint16_t state = wram::u16(kHuntState);
    if (state & kCornered) return escape();
    if (state & kFleeing) return flee();
    if (u16(off_heading) == wram::u16(kHuntWay)) {
        u16(off_target) = uint16_t(u16(Cell) + u16(off_step));
        return;
    }
    stop_at_cell_centre();
    head(way_of(wram::u16(kHuntWay)));
}

void Hunt::aim() const {
    uint16_t dx = uint16_t(u16(X) - first_player().u16(X));
    uint16_t towards_x = uint16_t(Heading::Left);
    if (dx & 0x8000) {
        dx = uint16_t(-dx);
        towards_x = uint16_t(Heading::Right);
    }
    wram::u16(kTowardsPlayerX) = towards_x;
    uint16_t dy = uint16_t(u16(Y) - first_player().u16(Y));
    uint16_t towards_y = uint16_t(Heading::Up);
    if (dy & 0x8000) {
        dy = uint16_t(-dy);
        towards_y = uint16_t(Heading::Down);
    }
    wram::u16(kTowardsPlayerY) = towards_y;
    uint16_t way = dy >= dx ? towards_y : towards_x;
    wram::u16(kTowardsPlayer) = way;
    wram::u16(kHuntWay) = way;
}

void Hunt::pick_way() const {
    wram::u16(kHuntState) = 0;
    const uint16_t cell = u16(Cell);
    measure_runs(cell);
    if (free_cell(uint16_t(cell + step_of(wram::u16(kTowardsPlayer))))) return;
    uint16_t other = wram::u16(kTowardsPlayerX);
    if (other == wram::u16(kTowardsPlayer)) other = wram::u16(kTowardsPlayerY);
    if (free_cell(uint16_t(cell + step_of(other)))) {
        wram::u16(kHuntWay) = other;
        return;
    }
    if (!wram::blast_map(cell) && wram::tile(cell) != kBombTile) {
        stand_still();
        wram::u16(kHuntState) = kCornered;
        u16(kBombCountdown) = 0xFFFF;
        return;
    }
    wram::u16(kHuntState) = kFleeing;
}

void Hunt::stand_still() const {
    stop_at_cell_centre();
    u16(AnimNumber) = heads(Heading::Right) ? kStandAnims.right
                    : heads(Heading::Left)  ? kStandAnims.left
                    : heads(Heading::Down)  ? kStandAnims.down
                                            : kStandAnims.up;
    u16(Timer) = 0;
    u16(AnimFlags) &= uint16_t(~kRestartAnim);
}

void Hunt::head(Heading heading) const {
    u16(off_heading) = uint16_t(heading);
    u16(AnimNumber) = kChaseAnims.of(heading);
    uint16_t step = step_of(uint16_t(heading));
    u16(off_step) = step;
    u16(off_target) = uint16_t(u16(Cell) + step);
    stage::CellCentre at = stage::Map::centre(u16(Cell));
    u16(X) = at.x;
    u16(Y) = at.y;
    u16(AnimFlags) &= uint16_t(~kRestartAnim);
    set_velocity();
}

void Hunt::corner_check() const {
    const uint16_t cell = u16(Cell);
    uint16_t walls = 0;
    for (uint16_t step : {uint16_t(0x0002), uint16_t(0xFFFE), uint16_t(0x0080), uint16_t(0xFF80)}) {
        uint16_t tile = wram::tile(uint16_t(cell + step));
        if ((tile & kSolid) || tile == kBombTile) walls++;
    }
    if (walls == 3) lay_bomb();
}

void Hunt::escape() const {
    corner_check();
    const uint16_t cell = u16(Cell);
    if (wram::tile(cell) == kBombTile || wram::blast_map(cell)) {
        wram::u16(kHuntState) = kFleeing;
        flee();
        return;
    }
    uint16_t way = wram::u16(kTowardsPlayerX);
    if (!free_cell(uint16_t(cell + step_of(way)))) {
        way = wram::u16(kTowardsPlayerY);
        if (!free_cell(uint16_t(cell + step_of(way)))) return;
    }
    wram::u16(kHuntWay) = way;
    wram::u16(kHuntState) = wram::u16(kHuntState) & uint16_t(~kCornered);
    stop_at_cell_centre();
    u16(kBombCountdown) = 1;
    head(way_of(way));
}

void Hunt::flee() const {
    if (!(wram::u16(kHuntState) & kInCorridor)) return find_corridor();
    if (wram::u16(kCorridorFlags) & kSideExit) take_side_exit();
    wram::u16(kHuntState) = wram::u16(kHuntState) & kHuntKeep;
}

void Hunt::find_corridor() const {
    for (const Corridor *c : {&kRightCorridor, &kLeftCorridor, &kUpCorridor, &kDownCorridor})
        scan_corridor(u16(Cell), *c);
    for (const Corridor *c : {&kRightCorridor, &kLeftCorridor, &kDownCorridor, &kUpCorridor}) {
        if (!(wram::u16(c->flags) & kLeadsOut)) continue;
        wram::u16(kHuntState) = wram::u16(kHuntState) | kInCorridor;
        // C1:7BC9 / 7C01 / 7C39 / 7C71  Walk it to its end.
        if (u16(off_heading) != uint16_t(c->heading)) stop_at_cell_centre();
        head(c->heading);
        u16(off_target) = uint16_t(u16(Cell) + wram::u16(c->length) * c->step);    // (a length of 0: 65536 steps)
        wram::u16(kCorridorWay) = uint16_t(c->heading);
        wram::u16(kCorridorFlags) = wram::u16(c->flags);
        return;
    }
    stand_still();
    wram::u16(kHuntState) = kCornered;
}

void Hunt::take_side_exit() const {
    stop_at_cell_centre();
    bool second = wram::u16(kCorridorFlags) & kSecondSide;
    if (wram::u16(kCorridorWay) < uint16_t(Heading::Down))
        head(second ? Heading::Down : Heading::Up);
    else
        head(second ? Heading::Right : Heading::Left);
}

bool Hunt::way_blocked() const {
    uint16_t at = u16(Cell);
    for (int n = 0; n < 2; n++) {
        at = uint16_t(at + u16(off_step));
        uint16_t tile = wram::tile(at);
        if (tile == kBombTile || tile == kFlameTile || (tile & kSolid) || wram::blast_map(at)) return true;
    }
    return false;
}

void Hunt::count_to_bomb() const {
    if (way_blocked()) return;
    uint16_t count = u16(kBombCountdown);
    if (count) {
        if (count & 0x8000) {
            count = u16(kBombInterval);
            u16(kBombCountdown) = count;
        }
        count--;
        if (count) {
            u16(kBombCountdown) = count;
            return;
        }
    }
    lay_bomb();
}

void Hunt::lay_bomb() const {
    if (u16(off_action)) return;                            // it carries something
    if (!u8(kBombsLeft)) return;
    const uint16_t cell = u16(Cell);
    if (wram::tile(cell) & kBarsBombs) return;
    // An item or a type $29 object on the cell bars the bomb.
    for (uint16_t pos = 0;; pos += 2) {
        uint16_t o = wram::u16(wram::addr::ObjectList + pos);
        if (o == kListEnd) break;
        if (o < kFirstObject) continue;
        uint16_t kind = Object(o).u16(Kind);
        if (!(kind & kOccupyingKind) && (kind & 0x3F) != kOccupyingType) continue;
        if (Object(o).u16(Cell) == cell) return;
    }
    u16(kBombCountdown) = u16(kBombInterval);
    u8(kBombsLeft) = uint8_t(u8(kBombsLeft) - 1);
    u8(kBombsOut) = uint8_t(u8(kBombsOut) + 1);
    uint16_t gfx = note_gfx_cell();
    auto bomb = bombs::Bomb::allocate();
    if (!bomb) return;                                      // no free bomb slot (its counts went all the same)
    uint32_t base = bomb->base();
    bomb->state() = kLaidState;
    bomb->gfx() = gfx;
    bomb->cell() = cell;
    wram::u16(base + bombs::off::Fuse) = kLaidFuse;
    wram::u16(base + bombs::off::Timer) = kLaidTimer;
    bomb->range() = u8(kBombRange);
    bomb->owner() = kLaidOwner;
    wram::u16(base + bombs::off::Attr) = kLaidAttr;
    for (bombs::Side side : {bombs::Side::Up, bombs::Side::Down, bombs::Side::Left, bombs::Side::Right})
        bomb->extend(side);
    wram::tile(cell) = kBombTile;
}

void Hunt::reset() const {
    for (uint16_t f : kHuntFields) u16(f) = 0;
    for (uint16_t f = kMoveBlock; f < kMoveBlockEnd; f += 2) u16(f) = 0;
}

}  // namespace enemy
