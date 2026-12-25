// The stage's map: see stage.hpp.
#include "stage.hpp"

#include <initializer_list>
#include "dead_scratch.h"

extern "C" {
#include "hook.h"
}

namespace stage {
namespace {

namespace addr = wram::addr;

constexpr uint16_t kRowMask = 0x3F0;            // pixel rows / columns of the 64 x 64 cell space
constexpr uint16_t kColumnsPerHalf = 0x40;      // byte offsets of columns 32-63 (right half)
constexpr uint16_t kFoldMask = 0xFFBF;
constexpr uint16_t kCellMask = 0x0FFF;
constexpr uint16_t kGfxRowMask = 0x1F0, kGfxMask = 0x7FF;
constexpr uint16_t kCellColumns = 0x7F, kCellRows = 0x0F80;
constexpr uint16_t kScreenMask = 0x1FF;
constexpr uint16_t kCentreX = 8, kCentreY = 7;  // from a cell's top left corner to its centre
constexpr uint16_t kMapPixels = 0x200, kPixelStep = 0x10;
constexpr uint16_t kListEnd = 0xFFFF;

// The cell index before the right half is folded onto the left.
uint16_t cell_index(uint16_t x, uint16_t y) {
    uint16_t row = uint16_t((y + wram::u16(addr::StageOriginY)) & kRowMask) << 3;
    uint16_t col = uint16_t((x + wram::u16(addr::StageOriginX)) & kRowMask) >> 3;
    return uint16_t(col + row);
}

uint32_t layer_base(Layer l) { return l == Layer::Tile ? addr::TileMap : addr::CellItems; }

}  // namespace

uint16_t Map::cell_at(uint16_t x, uint16_t y) {
    uint16_t index = cell_index(x, y);
    if ((index & kCellColumns) >= kColumnsPerHalf) index &= kFoldMask;
    return index & kCellMask;
}

uint16_t Map::gfx_index_at(uint16_t x, uint16_t y) {
    uint16_t py = uint16_t(wram::u16(addr::StageOriginY) + y) & kRowMask;
    uint16_t px = uint16_t(wram::u16(addr::StageOriginX) + x) & kRowMask;
    return uint16_t(((px & kGfxRowMask) >> 3) + ((py & kGfxRowMask) << 2)) & kGfxMask;
}

CellCentre Map::centre(uint16_t cell) {
    uint16_t x = uint16_t(((cell & kCellColumns) << 3) - wram::u16(addr::StageOriginX) + kCentreX) & kScreenMask;
    uint16_t before = uint16_t(((cell & kCellRows) >> 3) - wram::u16(addr::StageOriginY));
    uint16_t y = uint16_t(before + kCentreY) & kScreenMask;
    // the carry and overflow of the last add (the y position before masking, plus 7)
    uint32_t sum = uint32_t(before) + kCentreY;
    return {x, y, sum > 0xFFFF, (~(before ^ kCentreY) & (before ^ sum) & 0x8000) != 0};
}

TileUnder Map::tile_under(uint16_t x, uint16_t y) {
    uint16_t index = cell_index(x, y);
    uint16_t cell = cell_at(x, y);
    return {index, cell, wram::tile(cell), (index & kCellColumns) >= kColumnsPerHalf};
}

void Map::restore(uint16_t cell, uint16_t gfx_index) {
    wram::tile(cell) = wram::cell_item(cell);
    wram::blast_map(cell) = 0;
    wram::tile_gfx(gfx_index) = wram::tile_gfx_saved(gfx_index);
}

uint16_t Map::find(Layer layer, uint16_t code, uint32_t list) {
    uint16_t n = 0;
    for (uint16_t y = 0; y < kMapPixels; y += kPixelStep)
        for (uint16_t x = 0; x < kMapPixels; x += kPixelStep) {
            uint16_t cell = cell_at(x, y);
            if (wram::u16(layer_base(layer) + cell) != code) continue;
            wram::u16(list + n) = cell;
            wram::u16(list + n + 2) = gfx_index_at(x, y);
            n += 4;
        }
    wram::u16(list + n) = kListEnd;
    return n;
}

namespace {

constexpr uint16_t kGoldPanelTile[2] = {0x69, 0x74};
constexpr uint16_t kPanelDoneTile = 0x70;
constexpr uint16_t kExitGateCode = 0xC9;
constexpr uint32_t kPanelList = 0x7F6000, kGateList = 0x7E30F0;
constexpr uint32_t kPanelBuilder = 0xC125B3;    // GoldPanels from the list at kPanelList
constexpr uint16_t kNone = 0xFFFF, kAllDone = 0x8000, kPanelEntry = 8;
enum PanelOff : uint32_t { PanelState = 0, PanelCell = 2 };

// What the original leaves in the search's scratch.
void search(Layer layer, uint16_t code, uint32_t list) {
    wram::u16(0x94) = code;
    wram::u16(0x97) = uint16_t(list);
    wram::u8(0x99) = uint8_t(list >> 16);
    wram::u16(0x50) = Map::find(layer, code, list);   // (the list size, left in $50)
}

}  // namespace

void Exit::find_gold_panels() {
    for (uint16_t mode = 0; mode < 2; mode++) {
        search(Layer::Tile, kGoldPanelTile[mode], kPanelList);
        if (wram::u16(kPanelList) == kNone) continue;
        wram::u16(addr::Exit_PanelState) = mode;
        CallLong(kPanelBuilder);
        return;
    }
    wram::u16(addr::GoldPanels) = kNone;
    wram::u16(addr::Exit_PanelState) = kNone;
}

Exit::Checked Exit::check_gold_panels() {
    Checked r;
    uint16_t panels = wram::u16(addr::GoldPanels);
    if (panels & kAllDone) { r.a = panels; return r; }
    uint16_t state = wram::u16(addr::Exit_PanelState);
    if (state & kAllDone) { r.a = state; return r; }
    bool second_mode = state & 1;
    wram::u16(0x97) = uint16_t(addr::GoldPanels);
    wram::u8(0x99) = uint8_t(addr::GoldPanels >> 16);
    uint32_t p = addr::GoldPanels;
    for (;; p += kPanelEntry) {
        uint16_t entry = wram::u16(p + PanelState);
        if (entry == kNone) break;
        r.compared = true; r.cmp_lhs = entry; r.cmp_rhs = kNone;
        if (second_mode) {
            if (!(entry & 1)) { r.a = entry; r.z_set = true; return r; }
        } else {
            uint16_t cell = wram::u16(p + PanelCell);
            uint16_t tile = wram::tile(cell);
            r.sets_xy = true; r.x = cell; r.y = PanelCell;
            r.a = tile; r.cmp_lhs = tile; r.cmp_rhs = kPanelDoneTile;
            if (tile != kPanelDoneTile) return r;
        }
        wram::u16(0x97) = uint16_t(p + kPanelEntry);
        r.advanced = true;
    }
    r.compared = true; r.cmp_lhs = kNone; r.cmp_rhs = kNone;      // (the loop ended on the end entry)
    r.a = state | kAllDone;
    r.finished = true;
    wram::u16(addr::Exit_PanelState) = r.a;
    return r;
}

void Exit::find_gate() {
    search(Layer::Floor, kExitGateCode, kGateList);
    uint16_t cell = wram::u16(kGateList);
    wram::u16(addr::ExitGateCell) = cell;
    CellCentre c = Map::centre(cell);
    wram::u16(0x40) = cell;
    wram::u16(0x42) = c.x;
    wram::u16(0x44) = c.y;
}

namespace {

constexpr uint32_t kTileItemList = 0x7FE000, kScratchMap = 0x7F6000, kUnpacked = 0x7F2000;
constexpr uint32_t kCellBytes = 0x2000;          // 64 x 64 cells of 2 bytes
constexpr uint32_t kBlastCellType = 0x7E5BEE;    // reused as the scratch map's write offset
constexpr uint32_t kRunsOffset = 0x7E5D62;
constexpr uint16_t kRows = 0x100, kRowWords = 0x10;
constexpr uint16_t kTileC2 = 0xC2, kC2Capacity = 0x80;
constexpr uint16_t kPieceMask = 0x03FF;
constexpr uint32_t kMarkerFlag = 0xBC;           // (the run marker is left in this flag byte too)
enum TilesetOff : uint32_t { TilesetGfx = 2, TilesetType = 4 };
enum Dp : uint32_t { Tileset = 0x76, RunsPtr = 0x7C, RunsBank = 0x7E, TableIndex = 0x7F, TableOffset = 0x4E, UnpackPtr = 0x6D };

// A run-length coded block: after the marker word, rows of 16 words, each either "marker, value"
// (the value 16 times) or 16 words as they are.
class Runs {
public:
    explicit Runs(uint32_t at) : at_(at) {}
    uint32_t at() const { return at_; }
    uint16_t last_head() const { return head_; }     // the first word of the row read last
    uint16_t word() { uint16_t w = PeekLong16(at_); at_ += 2; return w; }
    // The next row to `put`.
    template <class Put> void row(uint16_t marker, Put put) {
        uint16_t w = PeekLong16(at_);
        head_ = w;
        if (w == marker) {
            at_ += 2;
            uint16_t v = word();
            for (uint16_t i = 0; i < kRowWords; i++) put(v);
        } else {
            for (uint16_t i = 0; i < kRowWords; i++) put(word());
        }
    }
private:
    uint32_t at_;
    uint16_t head_ = 0;
};

}  // namespace

void Setup::list_c2_tiles() {
    uint16_t found = 0;
    for (uint16_t scan = 0;; scan += 2) {
        uint16_t cell = scan & 0x0FFF;
        if (wram::u16(addr::TileMap + cell) != kTileC2) continue;
        wram::u16(kTileItemList + found) = cell;
        found += 2;
        if (found >= kC2Capacity * 2) return;
    }
}

uint16_t Setup::unpack_runs(bool* carry) {
    Runs r(wram::ptr24(UnpackPtr));
    uint16_t marker = r.word();
    uint32_t out = kUnpacked;
    uint16_t last = 0;
    for (uint16_t i = 0; i < kRows; i++)
        r.row(marker, [&](uint16_t v) { wram::u16(out) = last = v; out += 2; });
    wram::u16(UnpackPtr) = uint16_t(r.at());
    *carry = r.last_head() >= marker;      // (left by the last row's comparison with the marker)
    return last;
}

}  // namespace stage

// ---------------------------------------------------------------------------------------------
// The hook adapters: the register contracts of the originals (many asm callers).

namespace {

constexpr uint32_t kPixelX = 0x4A, kPixelY = 0x4C, kCellOut = 0x4E;   // C0:BFE2 / A515 in and out
constexpr uint32_t kGfxOut = 0x46, kColumnOut = 0x48;
constexpr uint32_t kWantedCode = 0x94, kListPtr = 0x97, kListSize = 0x50;
constexpr uint32_t kCentreCell = 0x40, kCentreXOut = 0x42, kCentreYOut = 0x44;

void flags_c_v(bool c, bool v) { SetFlag(FC, c); SetFlag(FV, v); }

}  // namespace

static void Stage_TileAtCore(void);
static void Stage_CellCentreCore(void);

extern "C" void Stage_TileAt(void) {
    Stage_TileAtCore();
    Ret_RTL();
}

static void Stage_TileAtCore(void) {
    uint16_t x = wram::u16(kPixelX), y = wram::u16(kPixelY);
    stage::TileUnder t = stage::Map::tile_under(x, y);
    wram::u16(kCellOut) = t.index;
    g_cpu->x = t.cell;
    g_cpu->a = t.tile;
    SetNZ16(t.tile);
    flags_c_v(t.right_half, false);
}

extern "C" void Stage_GfxIndexAt(void) {
    using namespace stage;
    uint16_t x = wram::u16(kPixelX), y = wram::u16(kPixelY);
    uint16_t idx = Map::gfx_index_at(x, y);
    wram::u16(kCellOut) = uint16_t(wram::u16(wram::addr::StageOriginY) + y) & 0x3F0;
    wram::u16(kColumnOut) = uint16_t(wram::u16(wram::addr::StageOriginX) + x) & 0x3F0;
    wram::u16(kGfxOut) = idx;
    g_cpu->a = idx;
    SetNZ16(idx);
    flags_c_v(false, false);
    Ret_RTL();
}

static void Stage_CellCentreCore(void) {
    uint16_t cell = g_cpu->a;
    stage::CellCentre c = stage::Map::centre(cell);
    wram::u16(kCentreCell) = cell;
    wram::u16(kCentreXOut) = c.x;
    wram::u16(kCentreYOut) = c.y;
    flags_c_v(c.carry, c.overflow);
    g_cpu->a = c.y;
    SetNZ16(c.y);
}

extern "C" StageTile Stage_TileUnder(uint16_t x, uint16_t y) {
    stage::TileUnder t = stage::Map::tile_under(x, y);
    return {t.tile, t.cell, t.right_half};
}

extern "C" void Stage_CellCentre(void) {
    Stage_CellCentreCore();
    Ret_RTL();
}

extern "C" void Stage_FindCore(int floor_layer) {
    using namespace stage;
    uint16_t n = Map::find(floor_layer ? Layer::Floor : Layer::Tile, wram::u16(kWantedCode),
                           wram::ptr24(kListPtr));
    wram::u16(kListSize) = n;
    g_cpu->a = kListEnd;
    g_cpu->y = n;
    g_cpu->x = Map::cell_at(0x1F0, 0x1F0);     // (left at the last cell it looked at)
    SetNZ16(n);
    flags_c_v(false, false);
    dead_scratch_poison(DEAD_STAGE);
}

extern "C" void Stage_FindTile(void) {
    Stage_FindCore(0);
    Ret_RTL();
}

extern "C" void Stage_FindItem(void) {
    Stage_FindCore(1);
    Ret_RTL();
}

extern "C" void Stage_FindGoldPanels(void) { stage::Exit::find_gold_panels(); dead_scratch_poison(DEAD_STAGE); Ret_RTL(); }
extern "C" void Stage_CheckGoldPanels(void) {
    auto r = stage::Exit::check_gold_panels();
    g_cpu->a = r.a;
    if (r.sets_xy) { g_cpu->x = r.x; g_cpu->y = r.y; }
    if (r.compared) {
        uint16_t d = uint16_t(r.cmp_lhs - r.cmp_rhs);
        SetFlag(FC, r.cmp_lhs >= r.cmp_rhs);
        if (r.advanced) SetFlag(FV, 0);        // (a compare leaves V; the address add before it cleared it)
        SetNZ16(d);
        if (r.z_set) SetFlag(FZ, 1);
        if (r.finished) SetNZ16(r.a);
    } else {
        SetNZ16(r.a);
    }
    Ret_RTL();
}
extern "C" void Stage_FindExitGate(void) { stage::Exit::find_gate(); dead_scratch_poison(DEAD_STAGE); Ret_RTL(); }

#define STAGE_SETUP_ADAPTER(NAME, CALL) \
    extern "C" void NAME(void) { stage::Setup::CALL(); dead_scratch_poison(DEAD_STAGE_SETUP); Ret_RTL(); }
extern "C" void Stage_UnpackRuns(void) { bool carry; uint16_t last = stage::Setup::unpack_runs(&carry); SetFlag(FC, carry); SetM8(0); g_cpu->a = last; g_cpu->y = 0x2000; SetNZ16(0); dead_scratch_poison(DEAD_STAGE_SETUP); Ret_RTL(); }

