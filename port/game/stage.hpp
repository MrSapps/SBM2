// The stage's map (docs/restructure-plan.md, module "stage"): which cell a pixel position lies
// in, the graphics cell that goes with it, a cell's screen centre, putting a cell back to what
// lies under it, and listing the cells that hold a code.
//
// The map is 32 x 32 cells of 2 bytes, rows 0x80 apart; a cell is its byte offset. The game
// scrolls the stage through StageOriginX / StageOriginY: pixel positions are screen positions.
#pragma once
#include <cstdint>
#include "state.hpp"


namespace stage {

// A cell's centre on screen.
struct CellCentre { uint16_t x, y; };
// The tile under a pixel position: the cell index, the cell (folded) and the tile.
struct TileUnder { uint16_t index, cell, tile; };

// The two cell maps a search can look at.
enum class Layer { Tile, Floor };       // TileMap (what is on the cell now) / CellItems (what is under it)

class Map {
public:
    // The TileMap cell a pixel position lies in (stage origin applied; the map's right
    // half folds onto its left).
    static uint16_t cell_at(uint16_t x, uint16_t y);
    // The graphics cell (index into TileGfxMap) of the pixel position.
    static uint16_t gfx_index_at(uint16_t x, uint16_t y);
    // Screen position of a cell's centre.
    static CellCentre centre(uint16_t cell);
    // What lies under the pixel position.
    static TileUnder tile_under(uint16_t x, uint16_t y);
    // Put a cell back to what lies under it: TileMap from CellItems, the blast mark cleared, the
    // graphics from the saved ones (CellRestore).
    static void restore(uint16_t cell, uint16_t gfx_index);
    // Every cell of the map whose code on `layer` is `code`, as {cell, graphics
    // index} word pairs from `list` (a 24-bit address), then 0xFFFF. Returns the list's size in bytes.
    static void find(Layer layer, uint16_t code, CellPlaces &found);
};

// The exit: gold panels (tile 0x69, or 0x74 in the second mode) that have to be cleared and the exit
// gate cell (the CellItems 0xC9 cell).
class Exit {
public:
    // Sets bit 15 of the panel state once every panel is done (mode 0: its cell shows tile
    // 0x70; mode 1: its entry has state bit 0).
    static void check_gold_panels();
};

// Stage setup (the rest of it is in stage_setup.hpp).
class Setup {
public:
    // Lists the soft blocks of the stage, again and again until there are enough.
    static void list_soft_blocks();
    // Run-length data at `source` unpacked into the work area; the pointer ends past the data.
    static void unpack_runs(uint32_t source);
};

}  // namespace stage
