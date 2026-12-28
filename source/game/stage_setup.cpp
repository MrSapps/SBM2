#include "stage_setup.hpp"

#include <algorithm>
#include <iterator>
#include <vector>

#include <cstdint>

#include "blocks.hpp"
#include "tile_memory.hpp"
#include "stage_items.hpp"
#include "stage_start.hpp"
#include "tile_runs.hpp"
#include "tiles.hpp"
#include "cells.hpp"
#include "data.hpp"
#include "stage_tables.hpp"

using core::TileMemory;

namespace stage {
namespace {

constexpr data::Ref kIntroTiles = data::Name::StageSetupIntroTiles, kCommonTiles = data::Name::CommonTiles;
constexpr int kTileWords = GraphicsState::kTileWords;

bool in_battle() { return g_state->mode.flags & game_mode::Battle; }
uint16_t current_stage() { return g_state->stage.number; }
const stage_tables::Scenery &scenery() { return in_battle() ? stage_tables::arena(current_stage()).scenery : stage_tables::stage(current_stage()).scenery; }

void copy_words(uint16_t *to, uint32_t from, int words) {
    for (int n = 0; n < words; n++) to[n] = data::words(from)[n];
}
uint16_t *work_tile(int n) { return g_state->graphics.tiles + n * kTileWords; }

// ---- the tiles of what moves about ----

// (The first two copies should be 64 words long, but the count is taken from the game
// mode's flags: 1 in a stage.)
void take_stage_tiles() {
    constexpr int kFourTiles = 0x80, kOneRow = 0x20;
    const stage_tables::World &world = stage_tables::world_of(current_stage());
    uint16_t count = g_state->mode.flags;
    if (count) {
        copy_words(work_tile(42), kCommonTiles, count);
        copy_words(work_tile(58), kCommonTiles + 0x80, count);
    }
    copy_words(work_tile(136), world.upper_tiles, kFourTiles);
    copy_words(work_tile(152), world.lower_tiles, kFourTiles);
    copy_words(work_tile(96), kCommonTiles + 0x100, kOneRow);
    copy_words(work_tile(112), kCommonTiles + 0x140, kOneRow);
}

// ---- the tiles of the field ----

constexpr int kTilesInRow = 16;

// Where a row of tiles is transparent the floor's shows, two tiles that take turns.
void lay_on_floor(uint16_t *row, const uint16_t *floor) {
    constexpr int kLines = 8, kUpperPlanes = 8;
    for (int tile = 0; tile < kTilesInRow; tile++)
        for (int line = 0; line < kLines; line++) {
            uint16_t *const at = row + tile * kTileWords + line;
            const uint16_t *const under = floor + tile % 2 * kTileWords + line;
            uint16_t &low = at[0], &high = at[kUpperPlanes];                    // two of the four bit planes each
            const uint16_t planes = low | high, shown = (planes | planes >> 8) & 0xFF;
            const uint16_t transparent = uint16_t(~(shown | shown << 8));
            low |= under[0] & transparent;
            high |= under[kUpperPlanes] & transparent;
        }
}

// The tiles 256 to 511, blocks and items, get the floor cell's four tiles beneath.
void lay_tiles_on_floor() {
    constexpr int kFirst = 256, kLast = 512, kFloorUpper = 8, kFloorLower = 24;
    for (int row = kFirst; row < kLast; row += 2 * kTilesInRow) {
        lay_on_floor(work_tile(row), work_tile(kFloorUpper));
        lay_on_floor(work_tile(row + kTilesInRow), work_tile(kFloorLower));
    }
}

// The tile animations take their pictures from here.
void keep_animated_tiles() {
    constexpr int kFirst = 896;
    auto &kept = g_state->graphics.animated_pictures;
    std::copy_n(work_tile(kFirst), std::size(kept), kept);
}

// ---- the maps ----

constexpr uint16_t kPiece = 0x03FF;

// A map of 64 x 64 cells in the data: runs of pieces, and what each piece looks like and is.
class MapRecord {
public:
    explicit MapRecord(uint32_t at) : at_(at) {}
    void build() const {
        std::vector<uint16_t> pieces(2 * CellMaps::kCells);
        expand(pieces);
        fill_cell_maps(pieces);
    }

private:
    uint32_t part(int n) const { return data::beside(at_, data::words(at_)[n]); }
    // The number of cells as a product of two bytes, then words: a length and a piece.
    void expand(std::vector<uint16_t> &pieces) const {
        constexpr int kLengthShift = 10;
        data::Reader runs(part(0));
        const uint16_t size = runs.word();
        const int cells = (size & 0xFF) * (size >> 8);
        for (int cell = 0; cell < cells;) {
            const uint16_t word = runs.word();
            for (int left = (word >> kLengthShift) + 1; left && cell < cells; left--, cell++)
                pieces[size_t(cell)] = word & kPiece;
        }
    }
    // The graphics map is made of four screens of 32 x 32, as tile memory has them.
    void fill_cell_maps(const std::vector<uint16_t> &pieces) const {
        constexpr int kSide = 64, kScreen = kSide / 2;
        const uint32_t graphics = part(1), types = part(2);
        for (int y = 0; y < kSide; y++)
            for (int x = 0; x < kSide; x++) {
                const int cell = y * kSide + x;
                const int screen = y / kScreen * 2 + x / kScreen;
                const int place = screen * kScreen * kScreen + y % kScreen * kScreen + x % kScreen;
                const uint16_t piece = pieces[size_t(cell)];
                cells::maps().tiles[cell] = data::byte(types + piece);
                cells::maps().pictures[place] = data::words(graphics)[piece];
            }
    }

    uint32_t at_;
};

void build_maps() {
    constexpr uint16_t kLayer3Map = 0x5800, kLayer3Words = 0x400;
    MapRecord(scenery().third_layer_map).build();
    TileMemory::copy_blanked(kLayer3Map, cells::maps().pictures, kLayer3Words);
    MapRecord(scenery().field_map).build();
    TileMemory::load_stage_map();
}

void place_on_screen() {
    constexpr uint16_t kBattleX = 8, kBattleY = 0x17, kLayer3Top = 0x3FE;
    g_state->scroll.layer3_y = kLayer3Top;
    g_state->scroll.layer3_x = 0;
    if (!in_battle()) return load_window();
    g_state->scroll.stage_y = kBattleY;
    g_state->scroll.layer1_y = kBattleY;
    g_state->scroll.stage_x = kBattleX;
    g_state->scroll.layer1_x = kBattleX;
}

// The cells as they are now, for what looks them up later.
void note_cells() {
    const uint16_t *tiles = cells::maps().tiles;
    std::copy(tiles, tiles + CellMaps::kCells, g_state->field.first_tiles);
}

}  // namespace

void load_object_tiles() {
    uint16_t end = 0;
    for (const uint32_t tiles : scenery().object_tiles) {
        end += tile_runs::expand_objects(tiles, end);
        g_state->stage.tiles_end = end;
    }
    if (!in_battle()) take_stage_tiles();
    TileMemory::load_object_tiles();
}

void load_intro_tiles() {
    tile_runs::expand_objects(kIntroTiles, 0);
    TileMemory::load_object_tiles();
}

void load_background() {
    uint16_t to = 0;
    for (const uint32_t tiles : scenery().background_tiles) {
        tile_runs::expand_background(tiles, to);
        to += tile_runs::kBackgroundBlock;
    }
    lay_tiles_on_floor();
    keep_animated_tiles();
    TileMemory::load_stage_tiles();
    TileMemory::load_layer3_tiles();
}

void build_field() {
    TileMemory::load_status_bar();
    build_maps();
    place_on_screen();
    note_cells();
    thin_out_blocks();
    note_cells();
    hide_items();
    blocks::regrowth::list_blocks();
    blocks::closing_arena::list_places();
}

}  // namespace stage
