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
    uint16_t y = uint16_t(((cell & kCellRows) >> 3) - wram::u16(addr::StageOriginY) + kCentreY) & kScreenMask;
    return {x, y};
}

TileUnder Map::tile_under(uint16_t x, uint16_t y) {
    uint16_t index = cell_index(x, y);
    uint16_t cell = cell_at(x, y);
    return {index, cell, wram::tile(cell)};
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

constexpr uint16_t kPanelDoneTile = 0x70;
constexpr uint16_t kNone = 0xFFFF, kAllDone = 0x8000, kPanelEntry = 8;
enum PanelOff : uint32_t { PanelState = 0, PanelCell = 2 };

}  // namespace

void Exit::check_gold_panels() {
    if (wram::u16(addr::GoldPanels) & kAllDone) return;
    const uint16_t state = wram::u16(addr::Exit_PanelState);
    if (state & kAllDone) return;
    const bool second_mode = state & 1;
    for (uint32_t p = addr::GoldPanels; wram::u16(p + PanelState) != kNone; p += kPanelEntry) {
        const bool done = second_mode ? wram::u16(p + PanelState) & 1
                                      : wram::tile(wram::u16(p + PanelCell)) == kPanelDoneTile;
        if (!done) return;
    }
    wram::u16(addr::Exit_PanelState) = state | kAllDone;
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

}  // namespace

extern "C" void Stage_TileAt(void) {
    const stage::TileUnder t = stage::Map::tile_under(wram::u16(kPixelX), wram::u16(kPixelY));
    wram::u16(kCellOut) = t.index;
    Ret_RTL();
}

extern "C" void Stage_GfxIndexAt(void) {
    wram::u16(kGfxOut) = stage::Map::gfx_index_at(wram::u16(kPixelX), wram::u16(kPixelY));
    Ret_RTL();
}

extern "C" void Stage_CellCentre(void) {
    const stage::CellCentre c = stage::Map::centre(g_cpu->a);
    wram::u16(kCentreXOut) = c.x;
    wram::u16(kCentreYOut) = c.y;
    Ret_RTL();
}

static void find(stage::Layer layer) {
    wram::u16(kListSize) = stage::Map::find(layer, wram::u16(kWantedCode), wram::ptr24(kListPtr));
    Ret_RTL();
}
extern "C" void Stage_FindTile(void) { find(stage::Layer::Tile); }
extern "C" void Stage_FindItem(void) { find(stage::Layer::Floor); }
extern "C" void Stage_CheckGoldPanels(void) { stage::Exit::check_gold_panels(); Ret_RTL(); }

#define STAGE_SETUP_ADAPTER(NAME, CALL) \
    extern "C" void NAME(void) { stage::Setup::CALL(); dead_scratch_poison(DEAD_STAGE_SETUP); Ret_RTL(); }
extern "C" void Stage_UnpackRuns(void) { bool carry; uint16_t last = stage::Setup::unpack_runs(&carry); SetFlag(FC, carry); SetM8(0); g_cpu->a = last; g_cpu->y = 0x2000; SetNZ16(0); dead_scratch_poison(DEAD_STAGE_SETUP); Ret_RTL(); }

