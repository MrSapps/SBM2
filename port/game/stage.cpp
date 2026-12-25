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

Expanded expand_to_scratch(Runs& r, uint16_t marker, uint16_t rows, uint32_t start) {
    uint16_t offset = wram::u16(kBlastCellType), last = 0;
    uint32_t count = rows ? rows : 0x10000;      // (a count of 0 runs the loop 65536 times)
    for (uint32_t i = 0; i < count; i++)
        r.row(marker, [&](uint16_t v) { wram::u16(kScratchMap + offset) = last = v; offset += 2; });
    return {offset, last, uint16_t(r.at() - start), r.last_head() >= marker};
}

// What the callers read of the original's result: A the last word, X the scratch map offset, Y
// the data position, carry from the last row's comparison with the marker.
void leave(const Expanded& e) {
    g_cpu->a = e.last;
    g_cpu->x = e.offset;
    g_cpu->y = e.data_end;
    SetNZ16(0);
    SetFlag(FC, e.carry);
}

}  // namespace

uint16_t Setup::tile_layers_init() {
    uint16_t code = 0;
    for (uint32_t x = 0; x < kCellBytes; x += 2) {
        code = wram::u16(addr::TileMap + x) & 0xFF;
        wram::u16(addr::TileMap + x) = code;
        wram::u16(kTileItemList + x) = code;
        wram::u16(kScratchMap + x) = uint16_t(code + 1);
    }
    return code;
}

Setup::Listed Setup::list_c2_tiles() {
    uint16_t found = 0;
    for (uint16_t scan = 0;; scan += 2) {
        uint16_t cell = scan & 0x0FFF;
        if (wram::u16(addr::TileMap + cell) != kTileC2) continue;
        wram::u16(kTileItemList + found) = cell;
        found += 2;
        if (found >= kC2Capacity * 2) return {uint16_t(found - 2), cell};
    }
}

Setup::Built Setup::build_cell_maps() {
    uint32_t desc = wram::ptr24(Tileset);
    uint32_t bank = desc & 0xFF0000;
    uint32_t gfx = bank | PeekLong16(desc + TilesetGfx);
    uint32_t types = bank | PeekLong16(desc + TilesetType);
    // Four quadrants of 32 x 32 cells: rows of 32 cells go to the left half of the graphics map,
    // then the right half; the bottom pair starts at $1000.
    uint16_t cell_at = 0, left = 0, right = 0x0800;
    Built last{0, 0, 0};
    for (int half = 0; half < 2; half++) {
        if (half) { left = 0x1000; right = 0x1800; }
        for (int row = 0; row < 32; row++)
            for (uint16_t* out : {&left, &right})
                for (int i = 0; i < 32; i++) {
                    uint16_t piece = wram::u16(kTileItemList + cell_at) & kPieceMask;
                    wram::u8(addr::TileMap + cell_at) = PeekLong8(types + piece);
                    uint16_t word = PeekLong16(gfx + piece * 2u);
                    wram::u16(addr::TileGfxMap + *out) = word;
                    last = {word, *out, uint16_t(piece << 1)};
                    *out += 2;
                    cell_at += 2;
                }
    }
    return last;
}

Expanded Setup::decode_cell_runs() {
    uint32_t entry = wram::ptr24(TableIndex) + wram::u16(TableOffset);   // (a 3-byte pointer, in ROM)
    uint32_t block = PeekLong24(entry);
    wram::u16(RunsPtr) = uint16_t(block);
    wram::u8(RunsBank) = uint8_t(block >> 16);
    Runs r(block);
    uint16_t marker = r.word();
    wram::u16(kMarkerFlag) = marker;
    return expand_to_scratch(r, marker, kRows, block);
}

Expanded Setup::decode_runs_at_7c() {
    uint32_t start = wram::ptr24(RunsPtr);
    Runs r(start);
    uint16_t marker = r.word();
    uint16_t rows_word = r.word();
    wram::u16(kMarkerFlag) = marker;
    uint16_t t = uint16_t(rows_word << 2);
    wram::u16(kRunsOffset) = uint16_t(t << 8 | t >> 8);
    return expand_to_scratch(r, marker, uint16_t(rows_word << 5), start);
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

namespace {

constexpr uint32_t kCellBits = 0x7F6000;
enum CellBitsDp : uint32_t {
    Mask = 0x42, CellB = 0x44, CellA = 0x46, PatternPtr = 0x6A, SavedA = 0x76, SavedB = 0x73,
    RowA = 0x7C, RowB = 0x79, PairsLeft = 0x40, RowsLeft = 0x48, Parity = 0x5E, Bits = 0x7F
};
constexpr uint16_t kPatternA = 0x6100 - 0x6000, kPatternB = 0x6300 - 0x6000;   // offsets from $7F6000
constexpr uint16_t kRowPairs = 16, kCellsPerRow = 8, kBitsPerMask = 8;
constexpr uint16_t kFirstMask = 0x0101;
constexpr uint16_t kRowStep = 2, kRowStepOdd = 0x20, kRowOther = 0x10, kRowOtherOdd = 0x30;
constexpr uint16_t kCellRowStep = 0x10;

// 16-bit add as the CPU leaves its flags: the carry and signed overflow.
void add_flags(uint16_t a, uint16_t b, bool* carry, bool* overflow) {
    uint32_t sum = uint32_t(a) + b;
    *carry = sum > 0xFFFF;
    *overflow = (~(a ^ b) & (a ^ sum) & 0x8000) != 0;
}

}  // namespace

// C0:F117  If neither cell ($46, $44) already holds a bit of mask $42, merge the pattern rows at
// [$7C] and [$79] (masked) into them. The registers: X is the cell last looked at, Y the pattern
// row of the second merge (when it happened).
struct Merged { uint16_t x, y; bool y_set; };

Merged merge_cell_mask() {
    uint16_t cell_a = wram::u16(CellA), cell_b = wram::u16(CellB), mask = wram::u16(Mask);
    uint32_t pattern = wram::ptr24(PatternPtr);
    uint16_t a_bits = wram::u16(kCellBits + cell_a);
    wram::u16(SavedA) = a_bits;
    if (a_bits & mask) return {cell_a, 0, false};
    uint16_t b_bits = wram::u16(kCellBits + cell_b);
    wram::u16(SavedB) = b_bits;
    if (b_bits & mask) return {cell_b, 0, false};
    uint16_t row_a = wram::u16(RowA), row_b = wram::u16(RowB);
    wram::u16(kCellBits + cell_a) = uint16_t((PeekLong16(pattern + row_a) & mask) | a_bits);
    wram::u16(kCellBits + cell_b) = uint16_t((PeekLong16(pattern + row_b) & mask) | b_bits);
    return {cell_b, row_b, true};
}

CellBitmaps::Built CellBitmaps::build(Set which, uint16_t x_in, uint16_t y_in) {
    uint16_t pattern = which == Set::A ? kPatternA : kPatternB;
    uint16_t start = wram::u16(which == Set::A ? 0x4C : 0x4A);
    Built r{0, x_in, y_in, false, false};
    wram::u8(PatternPtr) = 0x00;
    wram::u8(PatternPtr + 1) = 0x60;
    wram::u8(PatternPtr + 2) = 0x7F;
    add_flags(pattern, wram::u16(PatternPtr), &r.carry, &r.overflow);
    wram::u16(PatternPtr) = uint16_t(pattern + wram::u16(PatternPtr));
    wram::u16(RowA) = 0;
    wram::u16(Parity) = 0;
    wram::u16(RowB) = kRowOther;
    wram::u16(RowsLeft) = kRowPairs;
    wram::u16(CellA) = start;
    add_flags(start, kCellRowStep, &r.carry, &r.overflow);
    wram::u16(CellB) = uint16_t(start + kCellRowStep);
    do {
        wram::u16(PairsLeft) = kCellsPerRow;
        do {
            wram::u16(Mask) = kFirstMask;
            wram::u16(Bits) = kBitsPerMask;
            do {
                Merged m = merge_cell_mask();
                r.x = m.x;
                if (m.y_set) r.y = m.y;
                wram::u16(Mask) = uint16_t(wram::u16(Mask) << 1);
                wram::u16(Bits) = uint16_t(wram::u16(Bits) - 1);
            } while (wram::u16(Bits));
            wram::u16(CellA) = uint16_t(wram::u16(CellA) + kRowStep);
            wram::u16(CellB) = uint16_t(wram::u16(CellB) + kRowStep);
            wram::u16(RowA) = uint16_t(wram::u16(RowA) + kRowStep);
            wram::u16(RowB) = uint16_t(wram::u16(RowB) + kRowStep);
            wram::u16(PairsLeft) = uint16_t(wram::u16(PairsLeft) - 1);
        } while (wram::u16(PairsLeft));
        uint16_t next_a = uint16_t(wram::u16(CellA) + kCellRowStep);
        add_flags(wram::u16(CellA), kCellRowStep, &r.carry, &r.overflow);
        wram::u16(CellA) = next_a;
        add_flags(next_a, kCellRowStep, &r.carry, &r.overflow);
        wram::u16(CellB) = uint16_t(next_a + kCellRowStep);
        wram::u16(Parity) = uint16_t(wram::u16(Parity) + 1);
        bool odd = wram::u16(Parity) & 1;
        wram::u16(RowA) = odd ? kRowStepOdd : 0;
        wram::u16(RowB) = odd ? kRowOtherOdd : kRowOther;
        r.a = odd ? kRowOtherOdd : kRowOther;
        wram::u16(RowsLeft) = uint16_t(wram::u16(RowsLeft) - 1);
    } while (wram::u16(RowsLeft));
    return r;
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
extern "C" void Stage_TileLayersInit(void) {
    g_cpu->a = stage::Setup::tile_layers_init();
    g_cpu->x = 0x2000;
    g_cpu->y = 0;
    SetNZ16(0);
    dead_scratch_poison(DEAD_STAGE_SETUP);
    Ret_RTL();
}
extern "C" void Stage_ListC2Tiles(void) {
    auto r = stage::Setup::list_c2_tiles();
    g_cpu->a = 0x100;
    g_cpu->x = r.slot;
    g_cpu->y = r.cell;
    SetNZ16(0);                 // (a compare of the list size with $100: equal)
    SetFlag(FC, 1);
    dead_scratch_poison(DEAD_STAGE_SETUP);
    dead_scratch_poison(DEAD_STAGE_CELLS);
    Ret_RTL();
}
extern "C" void Stage_BuildCellMaps(void) {
    auto r = stage::Setup::build_cell_maps();
    SetM8(0);
    g_cpu->a = r.a;
    g_cpu->x = r.x;
    g_cpu->y = r.y;
    SetNZ16(0);
    SetFlag(FC, 0);
    dead_scratch_poison(DEAD_STAGE_SETUP);
    dead_scratch_poison(DEAD_STAGE_CELLS);
    Ret_RTL();
}
extern "C" void Stage_DecodeCellRuns(void) { stage::leave(stage::Setup::decode_cell_runs()); dead_scratch_poison(DEAD_STAGE_SETUP); Ret_RTL(); }
extern "C" void Stage_DecodeRunsAt7C(void) { stage::leave(stage::Setup::decode_runs_at_7c()); dead_scratch_poison(DEAD_STAGE_SETUP); Ret_RTL(); }
extern "C" void Stage_UnpackRuns(void) { bool carry; uint16_t last = stage::Setup::unpack_runs(&carry); SetFlag(FC, carry); SetM8(0); g_cpu->a = last; g_cpu->y = 0x2000; SetNZ16(0); dead_scratch_poison(DEAD_STAGE_SETUP); Ret_RTL(); }

static void cell_bitmaps(stage::CellBitmaps::Set which) {
    auto r = stage::CellBitmaps::build(which, g_cpu->x, g_cpu->y);
    g_cpu->a = r.a;
    g_cpu->x = r.x;
    g_cpu->y = r.y;
    SetFlag(FC, r.carry);
    SetFlag(FV, r.overflow);
    SetNZ16(0);
    Ret_RTL();
}
extern "C" void Stage_CellBitmapsA(void) { cell_bitmaps(stage::CellBitmaps::Set::A); }
extern "C" void Stage_CellBitmapsB(void) { cell_bitmaps(stage::CellBitmaps::Set::B); }
