#include "stage_setup.hpp"

#include <cstdint>

#include "blocks.hpp"
#include "core.hpp"
#include "dead_scratch.h"
#include "stage_items.hpp"
#include "stage_start.hpp"
#include "tile_runs.hpp"
#include "tiles.hpp"
#include "wram.hpp"
#include "wram_names.hpp"

namespace addr = wram::addr;
using core::Vram;

namespace rom {
namespace {
constexpr uint32_t kIntroTiles = 0xC5A002;
// Lists of blocks (24-bit pointers).
inline uint32_t object_tiles(bool battle, uint16_t stage) { return wram::rom24((battle ? 0xC5F643u : 0xC5F66Du) + 3u * stage); }
inline uint32_t background_tiles(bool battle, uint16_t stage) { return wram::rom24((battle ? 0xC5F793u : 0xC5F86Bu) + 3u * stage); }
// Tiles of the world in the place of some of the common ones.
inline uint32_t world_tiles_upper(uint16_t world) { return wram::rom24(0xC5D9A2u + 4u * world); }
inline uint32_t world_tiles_lower(uint16_t world) { return wram::rom24(0xC5D9B9u + 4u * world); }
constexpr uint32_t kCommonTiles = 0xC70000;
// The field's map, the third layer's, and one nobody reads.
inline uint32_t stage_header(bool battle, uint16_t stage) { return wram::rom24((battle ? 0xC5F9E5u : 0xC5DF41u) + 3u * stage); }
}  // namespace
}  // namespace rom

namespace stage {
namespace {

using tile_runs::kWorkArea;
constexpr uint16_t kTileBytes = 0x20;
// Where the last tiles went. (The players' walls and the magnets read this word, whoever wrote it last.)
constexpr uint32_t kWorkOffset = 0x7E5BEE;

bool in_battle() { return wram::u16(addr::GameModeFlags) & game_mode::Battle; }
uint16_t current_stage() { return wram::u16(addr::CurrentStage); }
uint16_t world() { return (current_stage() & 0xF0) >> 4; }

void copy_words(uint32_t to, uint32_t from, int words) {
    for (int n = 0; n < words; n++) wram::u16(to + 2 * n) = wram::rom16(from + 2 * n);
}
constexpr uint32_t work_tile(int n) { return kWorkArea + n * kTileBytes; }

// ---- the tiles of what moves about ----

// C0:2007, 1FB5, 1F79  (The first two copies should be 64 words long, but the count is taken from the game
// mode's flags: 1 in a stage.)
void take_stage_tiles() {
    constexpr int kFourTiles = 0x80, kOneRow = 0x20;
    uint16_t count = wram::u16(addr::GameModeFlags);
    if (count) {
        copy_words(work_tile(42), rom::kCommonTiles, count);
        copy_words(work_tile(58), rom::kCommonTiles + 0x80, count);
    }
    copy_words(work_tile(136), rom::world_tiles_upper(world()), kFourTiles);
    copy_words(work_tile(152), rom::world_tiles_lower(world()), kFourTiles);
    copy_words(work_tile(96), rom::kCommonTiles + 0x100, kOneRow);
    copy_words(work_tile(112), rom::kCommonTiles + 0x140, kOneRow);
}

// ---- the tiles of the field ----

constexpr int kTilesInRow = 16;

// C0:F085, F14E, F117  Where a row of tiles is transparent the floor's shows, two tiles that take turns.
void lay_on_floor(uint32_t row, uint32_t floor) {
    constexpr int kLines = 8, kUpperPlanes = 0x10;
    for (int tile = 0; tile < kTilesInRow; tile++)
        for (int line = 0; line < kLines; line++) {
            const uint32_t at = row + tile * kTileBytes + 2 * line;
            const uint32_t under = floor + tile % 2 * kTileBytes + 2 * line;
            auto low = wram::u16(at), high = wram::u16(at + kUpperPlanes);      // two of the four bit planes each
            const uint16_t planes = low | high, shown = (planes | planes >> 8) & 0xFF;
            const uint16_t transparent = uint16_t(~(shown | shown << 8));
            low = low | (wram::u16(under) & transparent);
            high = high | (wram::u16(under + kUpperPlanes) & transparent);
        }
}

// C0:F05B  The tiles 256 to 511, blocks and items, get the floor cell's four tiles beneath.
void lay_tiles_on_floor() {
    constexpr int kFirst = 256, kLast = 512, kFloorUpper = 8, kFloorLower = 24;
    for (int row = kFirst; row < kLast; row += 2 * kTilesInRow) {
        lay_on_floor(work_tile(row), work_tile(kFloorUpper));
        lay_on_floor(work_tile(row + kTilesInRow), work_tile(kFloorLower));
    }
}

// C0:F1F5  The tile animations take their pictures from here.
void keep_animated_tiles() {
    constexpr uint32_t kUpperTiles = 0x7FF000, kLowerTiles = 0x7FD000, kKeptLower = 0x7E4828;
    constexpr int kWords = 0x800;
    for (int n = 0; n < kWords; n++) {
        wram::u16(addr::TileGfxMap2 + 2 * n) = wram::u16(kUpperTiles + 2 * n);
        wram::u16(kKeptLower + 2 * n) = wram::u16(kLowerTiles + 2 * n);
    }
}

// ---- the maps ----

constexpr uint32_t kPieces = 0x7FE000;                // a map as pieces, before it becomes cells
constexpr uint16_t kPiece = 0x03FF;

// A map of 64 x 64 cells in the ROM: runs of pieces, and what each piece looks like and is.
class MapRecord {
public:
    explicit MapRecord(uint32_t at) : at_(at) {}
    // C0:F672 with F6E5, C0:F840 with F708
    void build() const {
        expand();
        fill_cell_maps();
    }

private:
    uint32_t part(int n) const { return (at_ & 0xFF0000) | wram::rom16(at_ + 2 * n); }
    // The number of cells as a product of two bytes, then words: a length and a piece.
    void expand() const {
        constexpr int kLengthShift = 10;
        uint32_t run = part(0);
        const uint16_t size = wram::rom16(run);
        const int cells = (size & 0xFF) * (size >> 8);
        for (int cell = 0; cell < cells;) {
            run += 2;
            const uint16_t word = wram::rom16(run);
            for (int left = (word >> kLengthShift) + 1; left && cell < cells; left--, cell++)
                wram::u16(kPieces + 2 * cell) = word & kPiece;
        }
    }
    // The graphics map is made of four screens of 32 x 32, as the video memory has them.
    void fill_cell_maps() const {
        constexpr int kSide = 64, kScreen = kSide / 2;
        const uint32_t graphics = part(1), types = part(2);
        for (int y = 0; y < kSide; y++)
            for (int x = 0; x < kSide; x++) {
                const uint32_t cell = 2 * (y * kSide + x);
                const int screen = y / kScreen * 2 + x / kScreen;
                const int place = screen * kScreen * kScreen + y % kScreen * kScreen + x % kScreen;
                const uint16_t piece = wram::u16(kPieces + cell) & kPiece;
                wram::u8(addr::TileMap + cell) = wram::rom8(types + piece);
                wram::u16(addr::TileGfxMap + 2 * place) = wram::rom16(graphics + 2 * piece);
            }
    }

    uint32_t at_;
};

void build_maps() {
    constexpr uint16_t kLayer3Map = 0x5800, kLayer3Bytes = 0x800;
    const uint32_t header = rom::stage_header(in_battle(), current_stage());
    MapRecord(wram::rom24(header + 3)).build();
    Vram::copy_blanked({kLayer3Map, addr::TileGfxMap, kLayer3Bytes});
    MapRecord(wram::rom24(header)).build();
    Vram::upload_stage_map();
}

// C0:F5D3
void place_on_screen() {
    constexpr uint32_t kLayer1X = 0x7E5EFF, kLayer1Y = 0x7E5EF9, kLayer3X = 0x7E5F03, kLayer3Y = 0x7E5EFD;
    constexpr uint16_t kBattleX = 8, kBattleY = 0x17, kLayer3Top = 0x3FE;
    wram::u16(kLayer3Y) = kLayer3Top;
    wram::u16(kLayer3X) = 0;
    if (!in_battle()) return load_window();
    wram::u16(addr::StageOriginY) = kBattleY;
    wram::u16(kLayer1Y) = kBattleY;
    wram::u16(addr::StageOriginX) = kBattleX;
    wram::u16(kLayer1X) = kBattleX;
}

// C0:F5AF  The cells as they are now, copied for the searches that follow.
void note_cells() {
    constexpr int kCells = 64 * 64;
    for (uint32_t cell = 0; cell < 2 * kCells; cell += 2) {
        const uint16_t code = wram::u16(addr::TileMap + cell) & 0xFF;
        wram::u16(addr::TileMap + cell) = code;
        wram::u16(kPieces + cell) = code;
        wram::u16(kWorkArea + cell) = code + 1;
    }
}

}  // namespace

void load_object_tiles() {
    constexpr uint32_t kTilesEnd = 0x7E5D64;
    constexpr uint8_t kLastBlock = 0xFF;              // as a pointer's bank
    uint16_t end = 0;
    for (uint32_t list = rom::object_tiles(in_battle(), current_stage()); wram::rom8(list + 2) != kLastBlock; list += 3) {
        end += tile_runs::expand_objects(wram::rom24(list), end);
        wram::u16(kTilesEnd) = end;
    }
    wram::u16(kWorkOffset) = end;
    if (!in_battle()) take_stage_tiles();
    Vram::upload_object_tiles();
}

void load_intro_tiles() {
    wram::u16(kWorkOffset) = 0;
    tile_runs::expand_objects(rom::kIntroTiles, 0);
    Vram::upload_object_tiles();
}

void load_background() {
    constexpr int kBlocks = 5;
    const uint32_t blocks = rom::background_tiles(in_battle(), current_stage());
    for (int n = 0; n < kBlocks; n++)
        tile_runs::expand_background(wram::rom24(blocks + 3 * n), uint16_t(n * tile_runs::kBackgroundBlock));
    wram::u16(kWorkOffset) = kBlocks * tile_runs::kBackgroundBlock;
    lay_tiles_on_floor();
    keep_animated_tiles();
    Vram::upload_stage_tiles();
    Vram::upload_layer3_tiles();
}

void build_field() {
    Vram::upload_status_bar();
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

static void setup_done() { dead_scratch_poison(DEAD_STAGE_SETUP); dead_scratch_poison(DEAD_STAGE_START); SetM8(0); Ret_RTL(); }
extern "C" void Stage_LoadObjectTiles(void) { stage::load_object_tiles(); setup_done(); }     // C0:1EE8
extern "C" void Stage_LoadIntroTiles(void) { stage::load_intro_tiles(); setup_done(); }       // C1:0EEE
extern "C" void Stage_LoadBackground(void) { stage::load_background(); setup_done(); }        // C0:F1E0
extern "C" void Stage_BuildField(void) { stage::build_field(); setup_done(); }                // C0:F3E4
