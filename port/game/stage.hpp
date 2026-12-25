// The stage's map (docs/restructure-plan.md, module "stage"): which cell a pixel position lies
// in, the graphics cell that goes with it, a cell's screen centre, putting a cell back to what
// lies under it, and listing the cells that hold a code.
//
// The map is 32 x 32 cells of 2 bytes, rows $80 apart; a cell is its byte offset. The game
// scrolls the stage through StageOriginX / StageOriginY: pixel positions are screen positions.
//
// Replaces C0:BFE2 (MapTileAtXY), C0:A515 (TileGfxIndexAtXY), C0:EE1C (CellCentreXY),
// C0:37E2 / C0:3778 (FindTileInMap / FindItemInMap).
#pragma once
#include <cstdint>

#include "wram.hpp"

namespace stage {

// A cell's centre on screen (C0:EE1C).
struct CellCentre { uint16_t x, y; };
// The tile under a pixel position (C0:BFE2): the cell index, the cell (folded) and the tile.
struct TileUnder { uint16_t index, cell, tile; };

// The two cell maps a search can look at.
enum class Layer { Tile, Floor };       // TileMap (what is on the cell now) / CellItems (what is under it)

class Map {
public:
    // C0:BFE2  The TileMap cell a pixel position lies in (stage origin applied; the map's right
    // half folds onto its left).
    static uint16_t cell_at(uint16_t x, uint16_t y);
    // C0:A515  The graphics cell (index into TileGfxMap) of the pixel position.
    static uint16_t gfx_index_at(uint16_t x, uint16_t y);
    // C0:EE1C  Screen position of a cell's centre.
    static CellCentre centre(uint16_t cell);
    // C0:BFE2  What lies under the pixel position.
    static TileUnder tile_under(uint16_t x, uint16_t y);
    // Put a cell back to what lies under it: TileMap from CellItems, the blast mark cleared, the
    // graphics from the saved ones (CellRestore, C0:E5xx / C0:4F9x).
    static void restore(uint16_t cell, uint16_t gfx_index);
    // C0:37E2 / C0:3778  Every cell of the map whose code on `layer` is `code`, as {cell, graphics
    // index} word pairs from `list` (a 24-bit address), then $FFFF. Returns the list's size in bytes.
    static uint16_t find(Layer layer, uint16_t code, uint32_t list);
};

// The exit: gold panels (tile $69, or $74 in the second mode) that have to be cleared and the exit
// gate cell (the CellItems $C9 cell).
class Exit {
public:
    // C1:2335  Sets bit 15 of the panel state once every panel is done (mode 0: its cell shows tile
    // $70; mode 1: its entry has state bit 0).
    static void check_gold_panels();
};

// Stage setup (the rest of it is in stage_setup.hpp).
class Setup {
public:
    // C1:2139  Lists the TileMap cells holding tile $C2 into TileItemList (128 entries).
    static void list_c2_tiles();
    // CC:7D95  Run-length data at [$6D] into $7F2000; [$6D] ends past the data.
    static uint16_t unpack_runs(bool* carry);   // the last word written
};

}  // namespace stage
