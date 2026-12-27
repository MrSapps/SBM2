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
#include "wram_names.hpp"
#include "data.hpp"

using core::TileMemory;

namespace tables {
namespace {
constexpr data::Ref kIntroTiles = data::Name::StageSetupIntroTiles;
// Lists of blocks (24-bit pointers).
inline uint32_t object_tiles(bool battle, uint16_t stage) { return data::place((battle ? data::at(data::Name::BattleObjectTiles) : data::at(data::Name::StageObjectTiles)) + 3u * stage); }
inline uint32_t background_tiles(bool battle, uint16_t stage) { return data::place((battle ? data::at(data::Name::BattleBackgroundTiles) : data::at(data::Name::StageBackgroundTiles)) + 3u * stage); }
// Tiles of the world in the place of some of the common ones.
inline uint32_t world_tiles_upper(uint16_t world) { return data::place(data::Name::StageSetupWorldTilesUpper, 4u * world); }
inline uint32_t world_tiles_lower(uint16_t world) { return data::place(data::Name::StageSetupWorldTilesLower, 4u * world); }
constexpr data::Ref kCommonTiles = data::Name::CommonTiles;
// The field's map, the third layer's, and one nobody reads.
inline uint32_t stage_header(bool battle, uint16_t stage) { return data::place((battle ? data::at(data::Name::BattleStageHeaders) : data::at(data::Name::StageHeaders)) + 3u * stage); }
}  // namespace
}  // namespace tables

namespace stage {
namespace {

constexpr int kTileWords = GraphicsState::kTileWords;

bool in_battle() { return g_state->mode.flags & game_mode::Battle; }
uint16_t current_stage() { return g_state->stage.number; }
uint16_t world() { return (current_stage() & 0xF0) >> 4; }

void copy_words(uint16_t *to, uint32_t from, int words) {
    for (int n = 0; n < words; n++) to[n] = data::word(from + 2 * n);
}
uint16_t *work_tile(int n) { return g_state->graphics.tiles + n * kTileWords; }

// ---- the tiles of what moves about ----

// (The first two copies should be 64 words long, but the count is taken from the game
// mode's flags: 1 in a stage.)
void take_stage_tiles() {
    constexpr int kFourTiles = 0x80, kOneRow = 0x20;
    uint16_t count = g_state->mode.flags;
    if (count) {
        copy_words(work_tile(42), tables::kCommonTiles, count);
        copy_words(work_tile(58), tables::kCommonTiles + 0x80, count);
    }
    copy_words(work_tile(136), tables::world_tiles_upper(world()), kFourTiles);
    copy_words(work_tile(152), tables::world_tiles_lower(world()), kFourTiles);
    copy_words(work_tile(96), tables::kCommonTiles + 0x100, kOneRow);
    copy_words(work_tile(112), tables::kCommonTiles + 0x140, kOneRow);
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
    uint32_t part(int n) const { return (at_ & 0xFF0000) | data::word(at_ + 2 * n); }
    // The number of cells as a product of two bytes, then words: a length and a piece.
    void expand(std::vector<uint16_t> &pieces) const {
        constexpr int kLengthShift = 10;
        uint32_t run = part(0);
        const uint16_t size = data::word(run);
        const int cells = (size & 0xFF) * (size >> 8);
        for (int cell = 0; cell < cells;) {
            run += 2;
            const uint16_t word = data::word(run);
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
                cells::maps().pictures[place] = data::word(graphics + 2 * piece);
            }
    }

    uint32_t at_;
};

void build_maps() {
    constexpr uint16_t kLayer3Map = 0x5800, kLayer3Words = 0x400;
    const uint32_t header = tables::stage_header(in_battle(), current_stage());
    MapRecord(data::place(header + 3)).build();
    TileMemory::copy_blanked(kLayer3Map, cells::maps().pictures, kLayer3Words);
    MapRecord(data::place(header)).build();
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
    constexpr uint8_t kLastBlock = 0xFF;              // as a pointer's high byte
    uint16_t end = 0;
    for (uint32_t list = tables::object_tiles(in_battle(), current_stage()); data::byte(list + 2) != kLastBlock; list += 3) {
        end += tile_runs::expand_objects(data::place(list), end);
        g_state->stage.tiles_end = end;
    }
    if (!in_battle()) take_stage_tiles();
    TileMemory::load_object_tiles();
}

void load_intro_tiles() {
    tile_runs::expand_objects(tables::kIntroTiles, 0);
    TileMemory::load_object_tiles();
}

void load_background() {
    constexpr int kBlocks = 5;
    const uint32_t blocks = tables::background_tiles(in_battle(), current_stage());
    for (int n = 0; n < kBlocks; n++)
        tile_runs::expand_background(data::place(blocks + 3 * n), uint16_t(n * tile_runs::kBackgroundBlock));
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
