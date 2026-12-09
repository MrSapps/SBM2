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


// ---------------------------------------------------------------------------------------------
// The arena shrink.
namespace {
constexpr uint32_t kShrinkState = 0x7E5D0E;       // bit 0 running, 1 script done, 2 a script cell is current
constexpr uint32_t kShrinkWait = 0x7E5D10;        // calls to the next step
constexpr uint32_t kScriptPos = 0x7E5D12;
constexpr uint32_t kListPos = 0x7E5D14;           // index into the cell list
constexpr uint32_t kShrinkCell = 0x7E5D16;        // the script entry's cell and graphics index
constexpr uint32_t kShrinkGfx = 0x7E5D18;
constexpr uint32_t kBattleCellLists = 0x7F0B10, kBattleGfxLists = 0x7F0D10;
constexpr uint32_t kShrinkScript = 0xC5E1C9, kShrinkCells = 0xC5E25A;
constexpr uint16_t kRunning = 1, kScriptDone = 2, kCellCurrent = 4;
constexpr uint16_t kStepCalls = 3;
constexpr uint16_t kScriptEnd = 0xFF, kScriptNeedsPlayers = 0xFE;
constexpr uint16_t kCellListEnd = 0x8000;
constexpr uint32_t kPlayerCount = 0x1C68;
constexpr uint16_t kShrinkAt = 3;                 // timer digit: minutes 0, tens of seconds 3
constexpr uint32_t kTimerMinutes = 0x7E5E04, kTimerTens = 0x7E5E06, kTimerOnes = 0x7E5E08;
constexpr uint32_t kBattleMode = 0xB9;
constexpr uint16_t kBattleOn = 0x8000, kBattleOff = 0x4000;
constexpr uint32_t kStageClock = 0x7E5C54;
constexpr uint16_t kNoShrinkClock = 4;
constexpr uint16_t kSolid = 0xC1, kHardTile = 0x4C;
constexpr uint32_t kScratchCell = 0x40, kScratchGfx = 0x42;
constexpr uint32_t kFirstCall = 0xC0D52B, kPrepareGfx = 0xC0D7F3, kFoldGfx = 0xC0D7CC,
                   kBlockEffect = 0xC0D6A8, kAnnounce = 0xC3A4B5, kRedrawBlocks = 0xC10761;
constexpr uint16_t kShrinkSound = 0x72;
// The registers as the asm leaves them: each helper is the instruction of that name.
inline void lda(uint16_t v) { g_cpu->a = v; SetNZ16(v); }
inline void tax() { g_cpu->x = g_cpu->a; SetNZ16(g_cpu->a); }
inline void cmp(uint16_t v, uint16_t than) { SetFlag(FC, v >= than); SetNZ16(uint16_t(v - than)); }
inline void bit(uint16_t v, uint16_t mask) { SetFlag(FZ, !(v & mask)); }
inline void asl() { SetFlag(FC, g_cpu->a >> 15); lda(uint16_t(g_cpu->a << 1)); }
}  // namespace

void ArenaShrink::gate() {
    uint16_t mode = wram::u16(kBattleMode);
    lda(mode);
    if (!(mode & kBattleOn)) return;
    bit(mode, kBattleOff);
    if (mode & kBattleOff) return;
    uint16_t state = wram::u16(kShrinkState);
    lda(state);
    bit(state, kRunning);
    if (state & kRunning) {
        bit(state, kScriptDone);
        if (!(state & kScriptDone)) step();
        return;
    }
    uint16_t clock = wram::u16(kStageClock);
    lda(clock);
    cmp(clock, kNoShrinkClock);
    if (clock == kNoShrinkClock) return;
    lda(wram::u16(kTimerMinutes));
    if (g_cpu->a) return;
    uint16_t tens = wram::u16(kTimerTens);
    lda(tens);
    cmp(tens, kShrinkAt);
    if (tens != kShrinkAt) return;
    uint16_t ones = wram::u16(kTimerOnes);
    lda(ones);
    cmp(ones, kShrinkAt);
    if (ones != kShrinkAt) return;
    lda(wram::u16(kShrinkState) | kRunning);
    wram::u16(kShrinkState) = g_cpu->a;
}

void ArenaShrink::step() {
    CallLong(kFirstCall);
    lda(wram::u16(kShrinkWait));
    if (g_cpu->a) {
        lda(uint16_t(g_cpu->a - 1));
        if (g_cpu->a) { wram::u16(kShrinkWait) = g_cpu->a; return; }
    }
    lda(kStepCalls);
    wram::u16(kShrinkWait) = kStepCalls;
    lda(wram::u16(kShrinkState));
    bit(g_cpu->a, kCellCurrent);
    if (!(g_cpu->a & kCellCurrent)) {
        lda(g_cpu->a | kCellCurrent);
        wram::u16(kShrinkState) = g_cpu->a;
        for (;;) {
            lda(wram::u16(kScriptPos));
            tax();
            lda(uint16_t(g_cpu->a + 1));
            wram::u16(kScriptPos) = g_cpu->a;
            lda(wram::rom8(kShrinkScript + g_cpu->x));
            wram::u16(kScratchCell) = g_cpu->a;
            cmp(g_cpu->a, kScriptEnd);
            if (g_cpu->a == kScriptEnd) { script_done(); return; }
            cmp(g_cpu->a, kScriptNeedsPlayers);
            if (g_cpu->a == kScriptNeedsPlayers) {
                lda(wram::u16(kPlayerCount));
                if (!g_cpu->a) { script_done(); return; }
                continue;
            }
            lda(wram::u16(kScratchCell));
            asl();
            tax();
            lda(wram::u16(kBattleCellLists + g_cpu->x));
            wram::u16(kShrinkCell) = g_cpu->a;
            lda(wram::u16(kBattleGfxLists + g_cpu->x));
            wram::u16(kShrinkGfx) = g_cpu->a;
            break;
        }
    }
    lda(wram::u16(kListPos));
    asl();
    tax();
    lda(wram::rom16(kShrinkCells + g_cpu->x));
    if (g_cpu->a & kCellListEnd) {
        lda(0);
        wram::u16(kListPos) = 0;
        lda(wram::u16(kShrinkState) & uint16_t(~kCellCurrent));
        wram::u16(kShrinkState) = g_cpu->a;
        return;
    }
    wram::u16(kScratchGfx) = g_cpu->a;
    CallLong(kPrepareGfx);
    CallLong(kFoldGfx);
    lda(wram::u16(kShrinkCell));
    tax();
    lda(wram::tile(g_cpu->x));
    cmp(g_cpu->a, kHardTile);
    if (g_cpu->a != kHardTile) {
        uint16_t cell = g_cpu->x;
        lda(kSolid);
        wram::tile(cell) = kSolid;
        wram::cell_item(cell) = kSolid;
        lda(0);
        wram::blast_map(cell) = 0;
        lda(wram::u16(kShrinkGfx));
        tax();
        lda(wram::u16(kScratchGfx));
        wram::tile_gfx(g_cpu->x) = g_cpu->a;
        wram::tile_gfx_saved(g_cpu->x) = g_cpu->a;
        CallLong(kBlockEffect);
        lda(wram::u16(kListPos));
        if (!g_cpu->a) {
            lda(kShrinkSound);
            wram::u16(kScratchCell) = kShrinkSound;
            wram::u16(kScratchGfx) = 0;
            CallLong(kAnnounce);
        }
        CallLong(kRedrawBlocks);
    }
    lda(uint16_t(wram::u16(kListPos) + 1));
    wram::u16(kListPos) = g_cpu->a;
}

// The script is spent: the shrink is over (loc_C0D600).
void ArenaShrink::script_done() {
    lda(wram::u16(kShrinkState) | kScriptDone);
    wram::u16(kShrinkState) = g_cpu->a;
}

// ---------------------------------------------------------------------------------------------
// Block respawn: some stages grow their destroyed blocks back at random, one at a time.
namespace {
constexpr uint32_t kRespawnRecord = 0x7F0B00;     // the animation of one block: its graphics index, cell,
constexpr uint32_t kRespawnFrame = 0x7F0B04;      // frame table offset, delay between frames and delay left
constexpr uint32_t kRespawnCell = 0x7F0B02, kRespawnReset = 0x7F0B06, kRespawnWait = 0x7F0B07;
constexpr uint32_t kRespawnCells = 0x7F0300, kRespawnGfxList = 0x7F0700;   // the cells that may respawn, and their graphics indices
constexpr uint32_t kRespawnFrames = 0xC5E386, kRespawnDelays = 0xC5E366, kRespawnStages = 0xC5E2A6;
constexpr uint32_t kRespawnTimer = 0x7E5D0A, kRespawnCursor = 0x7E5D0C, kRespawnState = 0x7E5D7E;
constexpr uint32_t kRandomA = 0x400, kRandomB = 0x402;
constexpr uint32_t kCurrentStage = 0x1A, kScratchLast = 0x54, kScratchTarget = 0x52;
constexpr uint32_t kObjectList = 0x7E2620;
constexpr uint16_t kObjectCell = 0xA8, kObjectListEnd = 0xFFFF;
constexpr uint16_t kEmpty = 0xC2, kFirstTimer = 0x140, kAnimating = 0x8000, kFrameDelay = 4;
constexpr uint16_t kNeighbours[] = {0x0002, 0x0080};
constexpr uint16_t kStageGroupMask = 0xF0, kRandomStages = 0x20, kRandomMask = 0x1E;
constexpr uint32_t kPointer = 0x97, kPointerBank = 0x99, kSearchIndex = 0x40, kPickIndex = 0x42;

inline void ldx(uint16_t v) { g_cpu->x = v; SetNZ16(v); }
inline void ldy(uint16_t v) { g_cpu->y = v; SetNZ16(v); }
// adc / sbc on A with the carry in, setting all of C, V, N and Z.
inline void adc(uint16_t b) {
    uint16_t a = g_cpu->a;
    uint32_t sum = uint32_t(a) + b + (GetFlag(FC) ? 1 : 0);
    uint16_t r = uint16_t(sum);
    SetFlag(FC, sum > 0xFFFF);
    SetFlag(FV, (~(a ^ b) & (a ^ r) & 0x8000) != 0);
    lda(r);
}
inline void sbc(uint16_t b) {
    uint16_t a = g_cpu->a;
    int32_t diff = int32_t(a) - b - (GetFlag(FC) ? 0 : 1);
    uint16_t r = uint16_t(diff);
    SetFlag(FC, diff >= 0);
    SetFlag(FV, ((a ^ b) & (a ^ r) & 0x8000) != 0);
    lda(r);
}
// What happens once a free cell is chosen: the record starts its animation.
void start_record() {
    lda(wram::u16(kRespawnCursor));
    tax();
    lda(wram::u16(kRespawnGfxList + g_cpu->x));
    wram::u16(kRespawnRecord) = g_cpu->a;
    lda(wram::u16(kRespawnCursor));
    tax();
    lda(wram::u16(kRespawnCells + g_cpu->x));
    wram::u16(kRespawnCell) = g_cpu->a;
    lda(0);
    wram::u16(kRespawnFrame) = 0;
    lda(kFrameDelay);
    wram::u16(kRespawnReset) = kFrameDelay;
}
}  // namespace

// The carry the routine returns: the cell in $52 is the cell of an object (list $7E2620) or beside it
// (the object's cell is left in $54).
bool BlockRespawn::near_object() {
    g_cpu->a = uint16_t((g_cpu->a & 0xFF00) | 0x7E);
    SetNZ8(0x7E);
    wram::u8(kPointerBank) = 0x7E;
    wram::u16(kSearchIndex) = 0;
    for (;;) {
        ldx(wram::u16(kSearchIndex));
        lda(wram::u16(kObjectList + g_cpu->x));
        cmp(g_cpu->a, kObjectListEnd);
        if (g_cpu->a == kObjectListEnd) { SetFlag(FC, 0); return false; }
        wram::u16(kPointer) = g_cpu->a;
        ldy(kObjectCell);
        lda(wram::u16(0x7E0000u + wram::u16(kPointer) + kObjectCell));
        wram::u16(kScratchLast) = g_cpu->a;
        uint16_t target = wram::u16(kScratchTarget);
        cmp(g_cpu->a, target);
        if (g_cpu->a == target) { SetFlag(FC, 1); return true; }
        for (uint16_t step : kNeighbours) {
            SetFlag(FC, 0);
            adc(step);
            cmp(g_cpu->a, target);
            if (g_cpu->a == target) { SetFlag(FC, 1); return true; }
            lda(wram::u16(kScratchLast));
            SetFlag(FC, 1);
            sbc(step);
            cmp(g_cpu->a, target);
            if (g_cpu->a == target) { SetFlag(FC, 1); return true; }
            lda(wram::u16(kScratchLast));
        }
        wram::u16(kSearchIndex) = uint16_t(wram::u16(kSearchIndex) + 2);
    }
}

// C0:D88F  One frame of the animation: after its delay the next graphics word goes to the cell, the
// word with bit 15 ends it, and the cell then is empty ground.
void BlockRespawn::animate() {
    uint8_t wait = wram::u8(kRespawnWait);
    g_cpu->a = uint16_t((g_cpu->a & 0xFF00) | wait);
    SetNZ8(wait);
    if (wait) {
        wait--;
        g_cpu->a = uint16_t((g_cpu->a & 0xFF00) | wait);
        SetNZ8(wait);
        if (wait) { wram::u8(kRespawnWait) = wait; return; }
    }
    uint8_t reset = wram::u8(kRespawnReset);
    g_cpu->a = uint16_t((g_cpu->a & 0xFF00) | reset);
    SetNZ8(reset);
    wram::u8(kRespawnWait) = reset;
    lda(wram::u16(kRespawnFrame));
    tax();
    lda(wram::rom16(kRespawnFrames + g_cpu->x));
    wram::u16(kSearchIndex) = g_cpu->a;
    ldx(uint16_t(g_cpu->x + 2));
    lda(g_cpu->x);
    wram::u16(kRespawnFrame) = g_cpu->a;
    lda(wram::u16(kSearchIndex));
    if (g_cpu->a & kAnimating) {            // the end
        lda(0);
        wram::u16(kRespawnRecord) = 0;
        return;
    }
    lda(wram::u16(kRespawnRecord));
    tax();
    lda(wram::u16(kSearchIndex));
    wram::tile_gfx(g_cpu->x) = g_cpu->a;
    lda(wram::u16(kRespawnCell));
    tax();
    lda(kEmpty);
    wram::tile(g_cpu->x) = kEmpty;
    lda(0);
    wram::blast_map(g_cpu->x) = 0;
}

// C0:D98D  The first listed cell that is empty and clear of objects starts to respawn (stages 2x:
// a pass over the whole list at once).
void BlockRespawn::pick() {
    lda(kFirstTimer);
    wram::u16(kRespawnTimer) = kFirstTimer;
    wram::u16(kPickIndex) = 0;
    for (;;) {
        lda(wram::u16(kPickIndex));
        tax();
        wram::u16(kRespawnCursor) = g_cpu->a;
        lda(wram::u16(kRespawnCells + g_cpu->x));
        if (!g_cpu->a) {
            lda(0);
            wram::u16(kRespawnState) = 0;
            return;
        }
        tax();
        lda(wram::tile(g_cpu->x));
        wram::u16(kScratchTarget) = g_cpu->x;
        if (!g_cpu->a && !near_object()) {
            lda(kAnimating);
            wram::u16(kRespawnState) = kAnimating;
            start_record();
            return;
        }
        wram::u16(kPickIndex) = uint16_t(wram::u16(kPickIndex) + 2);
    }
}

// C0:D8E8  Every frame, on stages with a respawn table: runs the animation, or counts down to the
// next cell picked at random (stages 2x pick at once).
void BlockRespawn::tick() {
    lda(wram::u16(kCurrentStage));
    asl();
    tax();
    lda(wram::rom16(kRespawnStages + g_cpu->x));
    if (!g_cpu->a) return;
    lda(wram::u16(kRespawnRecord));
    if (g_cpu->a) { animate(); return; }
    lda(wram::u16(kRespawnState));
    if (!(g_cpu->a & kAnimating)) {
        lda(wram::u16(kRespawnTimer));
        if (g_cpu->a) {
            lda(uint16_t(g_cpu->a - 1));
            if (g_cpu->a) { wram::u16(kRespawnTimer) = g_cpu->a; return; }
        }
    }
    lda(wram::u16(kCurrentStage));
    lda(g_cpu->a & kStageGroupMask);
    cmp(g_cpu->a, kRandomStages);
    if (g_cpu->a == kRandomStages) { pick(); return; }
    lda(wram::u16(kRandomB));
    lda(g_cpu->a & kRandomMask);
    SetFlag(FC, 0);
    adc(wram::u16(kRespawnCursor));
    wram::u16(kRespawnCursor) = g_cpu->a;
    tax();
    lda(wram::u16(kRespawnCells + g_cpu->x));
    if (!g_cpu->a) {
        lda(0);
        wram::u16(kRespawnTimer) = 0;
        wram::u16(kRespawnCursor) = 0;
        return;
    }
    tax();
    wram::u16(kScratchTarget) = g_cpu->a;
    lda(wram::tile(g_cpu->x));
    if (g_cpu->a) return;
    if (near_object()) return;
    lda(wram::u16(kRandomA));
    lda(g_cpu->a & kRandomMask);
    tax();
    lda(wram::rom16(kRespawnDelays + g_cpu->x));
    wram::u16(kRespawnTimer) = g_cpu->a;
    start_record();
}

// C0:F415  Empties the table of respawnable cells ($7F0300, 2048 words).
void BlockRespawn::clear_list() {
    constexpr uint16_t kWords = 0x800;
    for (uint16_t i = 0; i < kWords; i++) wram::u16(kRespawnCells + 2u * i) = 0;
    ldx(2 * kWords);
    ldy(0);
    lda(0);
}

// C0:F428  On stages with a respawn table: lists the cells of the 32 x 32 map that are empty ground
// ($C2, no item) in $7F0300, and their graphics indices in $7F0700.
void BlockRespawn::build_list() {
    constexpr uint16_t kSide = 0x20, kStep = 0x10;
    constexpr uint32_t kTileY = 0x4C, kTileX = 0x4A, kCellScratch = 0x48, kGfxScratch = 0x46;
    constexpr uint32_t kCount = 0x50, kColumns = 0x58, kRows = 0x5E, kRow = 0x5C, kColumn = 0x5A;
    constexpr uint32_t kTileAt = 0xC0BFE2, kGfxIndexAt = 0xC0A515;
    lda(wram::u16(kCurrentStage));
    asl();
    tax();
    lda(wram::rom16(kRespawnStages + g_cpu->x));
    if (!g_cpu->a) return;
    clear_list();
    lda(kSide);
    wram::u16(kRows) = kSide;
    wram::u16(kColumns) = kSide;
    wram::u16(kRow) = 0;
    wram::u16(kColumn) = 0;
    wram::u16(kCount) = 0;
    for (;;) {
        lda(wram::u16(kRow));
        wram::u16(kTileY) = g_cpu->a;
        lda(wram::u16(kColumn));
        wram::u16(kTileX) = g_cpu->a;
        CallLong(kTileAt);
        wram::u16(kCellScratch) = g_cpu->x;
        lda(wram::tile(g_cpu->x));
        cmp(g_cpu->a, kEmpty);
        if (g_cpu->a == kEmpty) {
            lda(wram::cell_item(g_cpu->x));
            if (!g_cpu->a) {
                lda(wram::u16(kCellScratch));
                ldx(wram::u16(kCount));
                wram::u16(kRespawnCells + g_cpu->x) = g_cpu->a;
                lda(wram::u16(kRow));
                wram::u16(kTileY) = g_cpu->a;
                lda(wram::u16(kColumn));
                wram::u16(kTileX) = g_cpu->a;
                CallLong(kGfxIndexAt);
                lda(wram::u16(kGfxScratch));
                ldx(wram::u16(kCount));
                wram::u16(kRespawnGfxList + g_cpu->x) = g_cpu->a;
                SetNZ16(wram::u16(kCount) += 2);
            }
        }
        lda(wram::u16(kColumn));
        SetFlag(FC, 0);
        adc(kStep);
        wram::u16(kColumn) = g_cpu->a;
        uint16_t left = uint16_t(wram::u16(kColumns) - 1);
        wram::u16(kColumns) = left;
        SetNZ16(left);
        if (left) continue;
        lda(kSide);
        wram::u16(kColumns) = kSide;
        lda(wram::u16(kRow));
        SetFlag(FC, 0);
        adc(kStep);
        wram::u16(kRow) = g_cpu->a;
        wram::u16(kColumn) = 0;
        left = uint16_t(wram::u16(kRows) - 1);
        wram::u16(kRows) = left;
        SetNZ16(left);
        if (!left) return;
    }
}

// ---------------------------------------------------------------------------------------------
// Block destroy: a soft block that was hit dissolves through a frame table, then is gone.
// The record of the block ([$6A], a list $7E2860 object): +0 graphics index, +2 cell, +4 type,
// +5 offset into the frame table, +6 delay between frames, +7 delay left, +8 graphics high byte.
namespace {
constexpr uint16_t kBlockGfx = 0, kBlockCell = 2, kBlockType = 4, kBlockFrame = 5, kBlockDelay = 6,
                   kBlockWait = 7, kBlockPriority = 8;
constexpr uint16_t kDissolving = 0xC2, kHeldOpen = 0x41, kOpenedType = 4;
constexpr uint16_t kFinal = 0xC1, kReplaced = 0x44, kQueueEnd = 0xFFFF, kQueueUsed = 0x8000, kFixedGfx = 0x100;
constexpr uint32_t kFrameTables = 0xC5F3ED, kFrameBank = 0xC5;
constexpr uint32_t kBlockPtr = 0x6A, kScratchTile = 0x5E, kScratchWord = 0x50, kFramePtr = 0x6D, kFramePtrBank = 0x6F;
constexpr uint32_t kReplaceQueue = 0x7E3C48;
constexpr uint32_t kBlockEffectCall = 0xC12200, kCellRestore = 0xC0DDF7;
inline uint32_t block() { return wram::ptr24(kBlockPtr); }
inline uint16_t field16(uint16_t o) { return ReadLong16(block() + o); }
inline uint8_t field8(uint16_t o) { return ReadLong8(block() + o); }
inline void put16(uint16_t o, uint16_t v) { WriteLong16(block() + o, v); }
inline void put8(uint16_t o, uint8_t v) { WriteLong8(block() + o, v); }
inline void lda8(uint8_t v) { g_cpu->a = uint16_t((g_cpu->a & 0xFF00) | v); SetNZ8(v); }
}  // namespace

// C0:DE13  Battle: the next queued graphics word replaces the block's (and the cell becomes the
// item tile); carry is set when it did and the block is gone.
bool BlockDestroy::replace_from_queue() {
    lda(field16(kBlockGfx));
    tax();
    lda(wram::tile_gfx(g_cpu->x));
    lda(g_cpu->a & kFixedGfx);
    cmp(g_cpu->a, kFixedGfx);
    if (g_cpu->a == kFixedGfx) { SetFlag(FC, 0); return false; }
    ldx(0);
    for (;;) {
        lda(wram::u16(kReplaceQueue + g_cpu->x));
        cmp(g_cpu->a, kQueueEnd);
        if (g_cpu->a == kQueueEnd) { SetFlag(FC, 0); return false; }
        cmp(g_cpu->a, 0);
        if (g_cpu->a) break;
        ldx(uint16_t(g_cpu->x + 1));
        ldx(uint16_t(g_cpu->x + 1));
    }
    g_cpu->y = g_cpu->a;
    SetNZ16(g_cpu->y);
    lda(0);
    wram::u16(kReplaceQueue + g_cpu->x) = 0;
    lda(g_cpu->y);
    bit(g_cpu->a, kQueueUsed);
    if (g_cpu->a & kQueueUsed) { SetFlag(FC, 0); return false; }
    lda(field16(kBlockGfx));
    tax();
    lda(g_cpu->y);
    wram::tile_gfx(g_cpu->x) = g_cpu->a;
    ldy(kBlockCell);
    lda(field16(kBlockCell));
    tax();
    lda(kReplaced);
    wram::tile(g_cpu->x) = kReplaced;
    lda(0xFFFF);
    put16(kBlockGfx, 0xFFFF);
    SetFlag(FC, 1);
    return true;
}

// C0:DD76  The block is gone: its cell and graphics index are left in $42 / $44; in battle the
// queue may replace it, else the cell is restored and the record freed; elsewhere the stage's
// handler (C1:2200) takes over.
void BlockDestroy::gone() {
    ldy(kBlockCell);
    lda(field16(kBlockCell));
    wram::u16(0x42) = g_cpu->a;
    lda(field16(kBlockGfx));
    wram::u16(0x44) = g_cpu->a;
    lda(wram::u16(0xB9));
    if (!(g_cpu->a & 0x8000)) { CallLong(kBlockEffectCall); return; }
    if (replace_from_queue()) return;
    CallLong(kCellRestore);
    lda(0xFFFF);
    put16(kBlockGfx, 0xFFFF);
}

// C0:DCDA  One frame of a dissolving block: its cell shows the dissolving tile, the delay counts
// down, then the next graphics word of the type's frame table goes to the block's graphics cell;
// the end of the table (or a cell already solid) means it is gone.
void BlockDestroy::tick() {
    lda(kDissolving);
    wram::u16(kScratchTile) = kDissolving;
    lda(0);
    ldy(kBlockType);
    lda8(field8(kBlockType));
    cmp(g_cpu->a, kOpenedType);
    if (g_cpu->a == kOpenedType) {
        lda(kHeldOpen);
        wram::u16(kScratchTile) = kHeldOpen;
    }
    ldy(kBlockCell);
    lda(field16(kBlockCell));
    tax();
    lda(wram::u16(kScratchTile));
    wram::tile(g_cpu->x) = g_cpu->a;
    lda(wram::cell_item(g_cpu->x));
    cmp(g_cpu->a, kFinal);
    if (g_cpu->a == kFinal) { gone(); return; }
    lda(0);
    ldy(kBlockWait);
    lda8(field8(kBlockWait));
    if (g_cpu->a & 0xFF) {
        uint8_t left = uint8_t(g_cpu->a - 1);
        lda8(left);
        if (left) { put8(kBlockWait, left); return; }
    }
    ldy(kBlockDelay);
    lda8(field8(kBlockDelay));
    ldy(kBlockWait);
    put8(kBlockWait, uint8_t(g_cpu->a));
    lda8(uint8_t(kFrameBank));
    wram::u8(kFramePtrBank) = kFrameBank;
    ldy(kBlockType);
    lda8(field8(kBlockType));
    SetFlag(FC, (g_cpu->a >> 7) & 1);
    lda8(uint8_t(g_cpu->a << 1));
    lda(g_cpu->a & 0xFF);
    tax();
    lda(wram::rom16(kFrameTables + g_cpu->x));
    wram::u16(kFramePtr) = g_cpu->a;
    lda(0);
    ldy(kBlockFrame);
    lda8(field8(kBlockFrame));
    g_cpu->x = g_cpu->a;
    SetNZ16(g_cpu->x);
    lda8(uint8_t(g_cpu->a + 1));
    lda8(uint8_t(g_cpu->a + 1));
    put8(kBlockFrame, uint8_t(g_cpu->a));
    ldy(g_cpu->x);
    lda(wram::rom16((uint32_t(kFrameBank) << 16 | wram::u16(kFramePtr)) + g_cpu->y));
    cmp(g_cpu->a, kQueueEnd);
    if (g_cpu->a == kQueueEnd) { gone(); return; }
    wram::u16(kScratchWord) = g_cpu->a;
    ldy(kBlockPriority);
    lda(field16(kBlockPriority));
    uint16_t swapped = uint16_t(g_cpu->a << 8 | g_cpu->a >> 8);
    g_cpu->a = swapped;
    SetNZ8(uint8_t(swapped));
    lda(g_cpu->a | wram::u16(kScratchWord));
    wram::u16(kScratchWord) = g_cpu->a;
    lda(field16(kBlockGfx));
    tax();
    lda(wram::u16(kScratchWord));
    wram::tile_gfx(g_cpu->x) = g_cpu->a;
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

extern "C" void Stage_ArenaShrinkGate(void) { stage::ArenaShrink::gate(); Ret_RTL(); }
extern "C" void Stage_ArenaShrinkStep(void) { stage::ArenaShrink::step(); Ret_RTL(); }
extern "C" void Stage_RespawnAnimStep(void) { stage::BlockRespawn::animate(); Ret_RTL(); }
extern "C" void Stage_RespawnPick(void) { stage::BlockRespawn::pick(); Ret_RTL(); }
extern "C" void Stage_RespawnTick(void) { stage::BlockRespawn::tick(); Ret_RTL(); }
extern "C" void Stage_CellNearObject(void) { stage::BlockRespawn::near_object(); Ret_RTL(); }
extern "C" void Stage_BlockDestroyTick(void) { stage::BlockDestroy::tick(); Ret_RTL(); }
extern "C" void Stage_BlockGone(void) { stage::BlockDestroy::gone(); Ret_RTL(); }
extern "C" void Stage_BlockReplaceQueue(void) { stage::BlockDestroy::replace_from_queue(); Ret_RTL(); }
extern "C" void Stage_ClearCellList(void) { stage::BlockRespawn::clear_list(); Ret_RTL(); }
extern "C" void Stage_BuildRespawnList(void) { stage::BlockRespawn::build_list(); Ret_RTL(); }
