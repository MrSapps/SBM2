// The mini-bosses $A4-$A8: the walk out of the gate while the intro runs, and the frame round the hunt.
#include "enemy_mini_boss.hpp"
#include "enemy_fields.hpp"
#include "enemy_hunt.hpp"
#include "stage.hpp"

namespace enemy {
namespace {

constexpr uint32_t kIntroRunning = 0x7E5E48;    // the stage's intro runs (the mini-bosses wait)
constexpr uint32_t kWalkInState = 0x7E5E4A;     // the walk's progress (the bits below)
constexpr uint32_t kWalkInQuarter = 0x7E5E4C;   // the quarter of the screen it started in
constexpr uint16_t kWalkInStarted = 0x0001;
constexpr uint16_t kAsideOver = 0x0002;
constexpr uint16_t kAcrossOver = 0x0004;
constexpr uint16_t kAcrossPosed = 0x0200;       // the animation of a leg was set
constexpr uint16_t kAsidePosed = 0x0400;
constexpr uint16_t kUpPosed = 0x0800;
constexpr uint16_t kRightQuarter = 1, kBottomQuarter = 2;
constexpr uint16_t kRightHalfX = 0x90, kBottomHalfY = 0x88;
constexpr uint16_t kMiddleX = 0x82;             // the column it walks across to
constexpr uint16_t kIntroGate = 0x8400;         // the gate object: its cell solid, the boss waits
constexpr uint16_t kFirstSpawned = 0x8500;      // the first spawned object (the intro ends it)
constexpr uint16_t kGateSideOpen = 0xC2;        // a cell beside the column of this tile is open
constexpr uint16_t kSolid = 0x0080;
constexpr uint16_t kTileCode = 0x003F, kArrivalCode = 0x09;
constexpr uint16_t kNormalPalette = field::NormalPalette;
// The frame round the hunt.
constexpr uint32_t kLingerCount = 0x7E5E22;     // frames on one cell
constexpr uint32_t kLingerCell = 0x7E5E24;      // ... that cell
constexpr uint32_t kLingerMark = 0x7E5E26;      // the cell it marked (0: none)
constexpr uint16_t kLingerLimit = 0xC0;
constexpr uint16_t kMarked = 0xFFFF;            // BlastMap: a blast reaches it
constexpr int16_t kBorderReach = 6;             // px the border looks reach
constexpr uint16_t kBorderTile = 0xC6;
constexpr uint16_t kTouchCleared[] = {0xD0, 0xC0, 0x68, 0xDA};
constexpr uint16_t kHeldFields = 0xBA, kHeldWords = 0x13;      // [$97]+$BA.. (19 words)

}  // namespace

void MiniBoss::start_walk_in() const {
    wram::u16(kWalkInState) = wram::u16(kWalkInState) | kWalkInStarted;
    for (const Object &o : {Object(ptr()), first_player()}) {
        o.u16(Flags) = uint16_t(o.u16(Flags) & ~kFlashing);
        o.u16(field::Palette) = o.u16(kNormalPalette);
    }
    stop_on_cell_centre();
    uint16_t quarter = u16(X) >= kRightHalfX ? kRightQuarter : 0;
    if (u16(Y) >= kBottomHalfY) quarter |= kBottomQuarter;
    wram::u16(kWalkInQuarter) = quarter;
}

void MiniBoss::walk_in() const {
    if (!(wram::u16(kWalkInState) & kWalkInStarted)) start_walk_in();
    if (wram::tile(Object(kIntroGate).u16(Cell)) & kSolid) return;      // the gate is shut: it waits
    // The quarters: 0 top left, 1 top right, 2 bottom left, any other bottom right.
    uint16_t quarter = wram::u16(kWalkInQuarter);
    bool right = quarter != 0 && quarter != kBottomQuarter;
    bool bottom = quarter >= kBottomQuarter;
    wram::Ref<uint16_t> state = wram::u16(kWalkInState);
    if (!(state & kAsideOver)) {                            // along the gate's column until the way to the middle is open
        uint16_t tile = wram::tile(uint16_t(u16(Cell) + (right ? 0xFFFE : 2)));
        if (tile == kGateSideOpen || !(tile & kSolid)) {
            state = state | kAsideOver;
            stop_on_cell_centre();
            return;
        }
        if (!(state & kAsidePosed)) {
            state = state | kAsidePosed;
            u16(AnimFlags) = 0;
            u16(AnimNumber) = bottom ? kChaseAnims.up : kChaseAnims.down;
        }
        u16(Y) = uint16_t(u16(Y) + (bottom ? 0xFFFF : 1));
        return;
    }
    if (!(state & kAcrossOver)) {                           // along the row to the middle column
        bool there = right ? u16(X) <= kMiddleX : u16(X) >= kMiddleX;
        if (there) {
            state = state | kAcrossOver;
            stop_on_cell_centre();
            return;
        }
        if (!(state & kAcrossPosed)) {
            state = state | kAcrossPosed;
            u16(AnimFlags) = 0;
            u16(AnimNumber) = right ? kChaseAnims.left : kChaseAnims.right;
        }
        u16(X) = uint16_t(u16(X) + (right ? 0xFFFF : 1));
        return;
    }
    if (!(state & kUpPosed)) {                              // up until it stands on a tile of code 9: the intro is over
        state = state | kUpPosed;
        u16(AnimFlags) = 0;
        u16(AnimNumber) = kChaseAnims.up;
    }
    u16(Y) = uint16_t(u16(Y) - 1);
    if ((wram::tile(u16(Cell)) & kTileCode) == kArrivalCode) {
        Object(kFirstSpawned).u16(State) = 0;
        wram::u16(kIntroRunning) = 0;
    }
}

bool MiniBoss::intro_tick() const {
    if (!wram::u16(kIntroRunning)) return false;
    update_tile();
    flash();
    walk_in();
    return true;
}

void MiniBoss::linger() const {
    if (has(Move::Hurt)) return;
    const uint16_t cell = u16(Cell);
    if (cell != wram::u16(kLingerCell)) {                   // on another cell: the count starts again
        wram::u16(kLingerCell) = cell;
        wram::u16(kLingerCount) = 0;
        uint16_t mark = wram::u16(kLingerMark);
        if (mark) wram::blast_map(mark) = 0;                // the old mark goes
        return;
    }
    uint16_t count = uint16_t(wram::u16(kLingerCount) + 1);
    wram::u16(kLingerCount) = count;
    if (count < kLingerLimit) {
        wram::u16(kLingerMark) = 0;
        return;
    }
    if (wram::u16(kLingerMark)) return;                     // already marked
    wram::u16(kLingerMark) = cell;
    wram::blast_map(cell) = kMarked;
}

void MiniBoss::look_for_border() const {
    struct Look { int16_t dx, dy; };
    bool touched = false;
    for (Look l : {Look{kBorderReach, 0}, Look{int16_t(-kBorderReach), 0}, Look{0, int16_t(-kBorderReach)},
                   Look{0, kBorderReach}}) {
        if (stage::Map::tile_under(uint16_t(u16(X) + l.dx), uint16_t(u16(Y) + l.dy)).tile == kBorderTile) {
            touched = true;
            break;
        }
    }
    if (!touched) return;
    stop_on_cell_centre();
    for (uint16_t f : kTouchCleared) u16(f) = 0;
    u16(off_target) = u16(Cell);
    const uint32_t held = wram::u16(0x97) | uint32_t(wram::u8(0x99)) << 16;    // (what [$97] points at)
    for (uint16_t i = 0; i < kHeldWords; i++) wram::u16(held + kHeldFields + 2 * i) = 0;
}

void MiniBoss::update() const {
    if (intro_tick()) return;
    flame_and_tick();
    if (kind_ == MiniBossKind::Lifter) lift_contact();
    else play_bombs();
    linger();
    look_for_border();
    if (kind_ == MiniBossKind::Lifter && u16(off_action)) return;       // the lifter carries
    if (has(Move::Hurt)) {
        if (!has(Move::Recovered)) return;
        set_move_flags(Move::None);         // (the original keeps bits 14-15 first, then clears all)
        stop_on_cell_centre();
        Hunt(ptr()).reset();
    }
    if (has(Move::Moving)) return Hunt(ptr()).step();
    wander();
}

}  // namespace enemy
