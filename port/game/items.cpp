#include "items.hpp"

#include "bombs.hpp"
#include "objects.hpp"
#include "stage.hpp"
#include "thrown.hpp"
#include "tiles.hpp"
#include "wram.hpp"

// The tables in the ROM that only this file reads.
namespace rom {
// One of the four directions (pad bits), by a random number 0-3.
inline uint16_t ember_data(uint16_t i) { return wram::rom16(0xC2DC89u + i * 2u); }
}  // namespace rom

namespace items {
namespace {

using wram::u16;

// --- panels ---

constexpr uint32_t kSwitchState = 0x7E5AAC;      // bit 15: no switch panel; bit 0: which way
constexpr uint32_t kSwitchCell = 0x7E5AAE;
constexpr uint32_t kSwitchGfx = 0x7E5AB0;        // its graphics cell
constexpr uint32_t kSwitchDrawn = 0x7E5AB2;      // the graphics code last drawn
constexpr uint16_t kSwitchOn = 0x106E, kSwitchOff = 0x106C;

constexpr uint32_t kGoldPanels = 0x7E5B56;       // entries of 8 bytes: state, cell, gfx cell
constexpr uint16_t kGoldEntry = 8;
constexpr uint32_t kPanelMode = 0x7E5D94;        // bit 15: all done; bit 0: gold panels flip
constexpr uint16_t kGoldOn = 0x1248, kGoldOff = 0x1246;

// --- push blocks ---

constexpr uint32_t kPushBlockSprite = 0x7E5D7A;   // graphics of the block, set up by the stage
constexpr uint32_t kPushBlockAnim = 0x7E5D7C;
constexpr uint32_t kMovingCells = 0x7F0300;       // cells other effects move over; 0 ends the list
constexpr uint32_t kObjectCells = 0x7E26A0;       // the cell of each object; negative ends the list
constexpr uint16_t kPushBlockKind = 0xE2;
constexpr uint32_t kPushBlockCode = 0xC29956;     // its per-frame code
namespace pushed {                                // fields of the sliding block's object
constexpr uint16_t Dir = 0xC2, Step = 0xC4, Sprite = 0x2A, SpriteCopy = 0x06, Anim = 0x88;
}

// The cell beyond may take the block: a hole (it fills it) or an empty cell that nothing stands
// on or moves over.
bool push_target_free(uint16_t target) {
    uint16_t t = wram::tile(target);
    if (t == tile::Hole) return true;
    if (t != 0) return false;
    for (uint32_t a = kMovingCells; u16(a) != 0; a += 2)
        if (u16(a) == target) return false;
    for (uint32_t a = kObjectCells; !(u16(a) & 0x8000); a += 2)
        if (u16(a) == target) return false;
    return true;
}

void toggle_switch_panel(uint16_t cell) {
    uint16_t state = u16(kSwitchState);
    if (state & 0x8000) return;
    if (u16(kSwitchCell) != cell) return;
    uint16_t gfx = (state & 1) ? kSwitchOn : kSwitchOff;
    wram::tile_gfx(u16(kSwitchGfx)) = gfx;
    u16(kSwitchDrawn) = gfx;
    u16(kSwitchState) = state ^ 1;
}

void toggle_gold_panels(uint16_t cell) {
    if (u16(kGoldPanels) & 0x8000) return;           // none on this stage
    uint16_t mode = u16(kPanelMode);
    if ((mode & 0x8000) || !(mode & 1)) return;
    uint16_t t = wram::tile(cell);
    if (t != tile::GoldPanel && t != tile::GoldPanelUp) return;
    for (uint32_t e = kGoldPanels; u16(e) != 0xFFFF; e += kGoldEntry) {
        if (u16(e + 2) != cell) continue;
        uint16_t gfx = (u16(e) & 1) ? kGoldOn : kGoldOff;
        wram::tile_gfx(u16(e + 4)) = gfx;
        wram::tile_gfx_saved(u16(e + 4)) = gfx;
        u16(e) ^= 1;
    }
}

// --- burning cells ---

constexpr uint32_t kBurnQueue = 0x7F0000;        // 32 records of 16 bytes: gfx, cell, type, 3, attr
constexpr uint16_t kBurnRecord = 0x10;
constexpr int kBurnSlots = 0x20;
constexpr uint32_t kLastBurnGfx = 0x7E5C10;      // (read by the dissolve effect)
constexpr uint32_t kWorkCell = 0x7E5C0E;         // the cell several routines work on in turn
constexpr uint16_t kTrapBurnGfx = 0x1808;        // what a burnt trap's cell looks like afterwards
constexpr uint16_t kDissolvingBlock = 0x020A;    // graphics code of the block that dissolves

// The ember object (C1:28D2): the fields it starts with.
namespace ember {
constexpr uint16_t Owner = 0x06, OwnerCopy = 0x2A, Timer = 0x08, Script = 0x40, ScriptLow = 0x46,
                   ScriptHigh = 0x48, Heat = 0x88, FramePointer = 0xA5;
}
constexpr uint16_t kEmberState = 0x9000, kEmberFlags = 0x0C00, kEmberOwner = 5, kEmberKind = 0xDE;
constexpr uint32_t kEmberHeat = 0x7E5D6C;        // a word the stage keeps for the embers
constexpr uint32_t kEmberFrames = 0xC286B6, kEmberCode = 0xC29B28;

}  // namespace

void push_block(uint16_t cell, uint16_t dir, uint16_t step) {
    if (!push_target_free(uint16_t(cell + step))) return;
    auto o = Object::allocate();
    if (!o) return;
    o->clear();
    o->u16(Object::State) = 0x9000;
    o->u16(Object::Flags) = 0x0C00;
    o->u16(pushed::Dir) = dir;
    o->u16(pushed::Step) = step;
    o->u16(Object::Cell) = cell;
    stage::CellCentre at = stage::Map::centre(cell);
    o->u16(Object::X) = at.x;
    o->u16(Object::Y) = at.y;
    o->u16(pushed::Sprite) = u16(kPushBlockSprite);
    o->u16(pushed::SpriteCopy) = u16(kPushBlockSprite);
    o->u16(Object::Kind) = kPushBlockKind;
    o->u16(pushed::Anim) = u16(kPushBlockAnim);
    o->set_ai(kPushBlockCode);
}

void flame_over_ember(uint16_t cell) {
    if (wram::tile(cell) != tile::Ember) return;
    auto o = Object::allocate();
    if (!o) return;
    o->clear();
    o->u16(Object::State) = kEmberState;
    o->u16(Object::Flags) = kEmberFlags;
    stage::CellCentre at = stage::Map::centre(cell);
    o->u16(Object::X) = at.x;
    o->u16(Object::Y) = at.y;
    o->u16(ember::Owner) = kEmberOwner;
    o->u16(ember::OwnerCopy) = kEmberOwner;
    o->u16(Object::Kind) = kEmberKind;
    o->u16(ember::Heat) = u16(kEmberHeat);
    o->u16(ember::Timer) = 1;
    for (int i = 0; i < 3; i++) o->u8(ember::FramePointer + i) = uint8_t(kEmberFrames >> (8 * i));
    o->set_ai(kEmberCode);
    o->u16(ember::Script) = rom::ember_data(0);
    o->u16(ember::Script + 2) = rom::ember_data(1);
    o->u16(ember::Script + 4) = rom::ember_data(2);
    o->u16(ember::ScriptLow) = rom::ember_data(3) & 0x00FF;
    o->u16(ember::ScriptHigh) = rom::ember_data(3) & 0xFF00;
}

void flame_left_cell(uint16_t cell) {
    toggle_switch_panel(cell);
    toggle_gold_panels(cell);
}

void flame_meets_bomb(uint16_t gfx, uint16_t opposite_list) {
    for (int i = 0; i < bombs::kSlots; i++) {
        bombs::Bomb b = bombs::Bomb::slot(i);
        if (!b.state() || !b.ticking() || b.gfx() != gfx) continue;
        b.state() |= bombs::state::TicksAlways | bombs::state::TicksInPause;
        b.fuse() = 2;
        wram::u16(b.base() + opposite_list) = 0xFFFF;
        return;
    }
}

void flame_meets_item(uint16_t type, uint16_t cell, uint16_t gfx, bombs::Bomb source) {
    if (type == tile_type::Trap) {
        type = tile_type::Item;
        wram::tile_gfx_saved(gfx) = kTrapBurnGfx;
        wram::cell_item(cell) = 0;
    }
    u16(kLastBurnGfx) = gfx;
    if (type == tile_type::Item && (wram::tile_gfx(gfx) & 0x03FF) == kDissolvingBlock) {
        u16(kWorkCell) = cell;
        thrown::Thrown::debris_of(cell, gfx, bombs::list_position(source));
        return;
    }
    for (int i = 0; i < kBurnSlots; i++) {
        uint32_t rec = kBurnQueue + i * kBurnRecord;
        uint16_t queued = u16(rec);
        if (queued & 0x8000) {                       // a free record: queue the cell
            u16(rec) = gfx;
            u16(rec + 2) = cell;
            u16(rec + 4) = type;
            u16(rec + 6) = 3;
            u16(rec + 8) = source.attr();
            return;
        }
        if (queued == gfx) return;                   // already burning
    }
}

}  // namespace items
