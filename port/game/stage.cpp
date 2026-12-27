// The stage's map: see stage.hpp.
#include "stage.hpp"

#include "moved_data.hpp"
#include "shared_constants.hpp"
#include "wram.hpp"

#include <initializer_list>

namespace stage {
namespace {

constexpr uint16_t kRowMask = 0x3F0;            // pixel rows / columns of the 64 x 64 cell space
constexpr uint16_t kColumnsPerHalf = 0x40;      // byte offsets of columns 32-63 (right half)
constexpr uint16_t kFoldMask = 0xFFBF;
constexpr uint16_t kCellMask = 0x0FFF;
constexpr uint16_t kGfxRowMask = 0x1F0, kGfxMask = 0x7FF;
constexpr uint16_t kCellColumns = 0x7F, kCellRows = 0x0F80;
constexpr uint16_t kScreenMask = 0x1FF;
constexpr uint16_t kCentreX = 8, kCentreY = 7;  // from a cell's top left corner to its centre
constexpr uint16_t kMapPixels = 0x200, kPixelStep = 0x10;

// The cell index before the right half is folded onto the left.
uint16_t cell_index(uint16_t x, uint16_t y) {
    uint16_t row = uint16_t((y + g_state->scroll.stage_y) & kRowMask) << 3;
    uint16_t col = uint16_t((x + g_state->scroll.stage_x) & kRowMask) >> 3;
    return uint16_t(col + row);
}

}  // namespace

uint16_t Map::cell_at(uint16_t x, uint16_t y) {
    uint16_t index = cell_index(x, y);
    if ((index & kCellColumns) >= kColumnsPerHalf) index &= kFoldMask;
    return index & kCellMask;
}

uint16_t Map::gfx_index_at(uint16_t x, uint16_t y) {
    uint16_t py = uint16_t(g_state->scroll.stage_y + y) & kRowMask;
    uint16_t px = uint16_t(g_state->scroll.stage_x + x) & kRowMask;
    return uint16_t(((px & kGfxRowMask) >> 3) + ((py & kGfxRowMask) << 2)) & kGfxMask;
}

CellCentre Map::centre(uint16_t cell) {
    uint16_t x = uint16_t(((cell & kCellColumns) << 3) - g_state->scroll.stage_x + kCentreX) & kScreenMask;
    uint16_t y = uint16_t(((cell & kCellRows) >> 3) - g_state->scroll.stage_y + kCentreY) & kScreenMask;
    return {x, y};
}

TileUnder Map::tile_under(uint16_t x, uint16_t y) {
    uint16_t index = cell_index(x, y);
    uint16_t cell = cell_at(x, y);
    return {index, cell, cells::tile(cell)};
}

void Map::restore(uint16_t cell, uint16_t gfx_index) {
    cells::tile(cell) = cells::under(cell);
    cells::blast(cell) = 0;
    cells::picture(gfx_index) = cells::first_picture(gfx_index);
}

void Map::find(Layer layer, uint16_t code, CellPlaces &found) {
    CellPlace *next = found.list;
    for (uint16_t y = 0; y < kMapPixels; y += kPixelStep)
        for (uint16_t x = 0; x < kMapPixels; x += kPixelStep) {
            const uint16_t cell = cell_at(x, y);
            if ((layer == Layer::Tile ? cells::tile(cell) : cells::under(cell)) != code) continue;
            if (next < found.list + CellPlaces::kMost) *next++ = {cell, gfx_index_at(x, y)};
        }
    next->cell = kListEnd;
}

namespace {

constexpr uint16_t kPanelDoneTile = 0x70;
constexpr uint16_t kAllDone = 0x8000;

}  // namespace

void Exit::check_gold_panels() {
    if (g_state->field.gold_panels[0].state & kAllDone) return;
    const uint16_t state = g_state->exit.panels;
    if (state & kAllDone) return;
    const bool second_mode = state & 1;
    for (const SpecialCell *p = g_state->field.gold_panels; !p->is_end(); p++) {
        const bool done = second_mode ? p->state & 1 : cells::tile(p->cell) == kPanelDoneTile;
        if (!done) return;
    }
    g_state->exit.panels = state | kAllDone;
}

namespace {

constexpr uint16_t kRows = 0x100, kRowWords = 0x10;
constexpr uint16_t kTileC2 = 0xC2;

// A run-length coded block: after the marker word, rows of 16 words, each either "marker, value"
// (the value 16 times) or 16 words as they are.
class Runs {
public:
    explicit Runs(uint32_t at) : at_(at) {}
    uint32_t at() const { return at_; }
    uint16_t last_head() const { return head_; }     // the first word of the row read last
    uint16_t word() { uint16_t w = peek16(at_); at_ += 2; return w; }
    // The next row to `put`.
    template <class Put> void row(uint16_t marker, Put put) {
        uint16_t w = peek16(at_);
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

void Setup::list_soft_blocks() {
    int found = 0;
    for (uint16_t cell = 0;; cell = (cell + 2) % CellMaps::kBytes) {
        if (cells::tile(cell) != kTileC2) continue;
        g_state->field.soft_blocks[found++] = cell;
        if (found == FieldState::kListed) return;
    }
}

void Setup::unpack_runs(uint32_t source) {
    Runs r(moved_data::where(source));
    const uint16_t marker = r.word();
    uint16_t *out = g_state->graphics.scene_tiles;
    for (uint16_t i = 0; i < kRows; i++)
        r.row(marker, [&](uint16_t v) { *out++ = v; });
}

}  // namespace stage
