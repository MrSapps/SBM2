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

// A cell's centre on screen, with the carry and overflow the routine's last add leaves (C0:EE1C).
struct CellCentre { uint16_t x, y; bool carry, overflow; };
// The tile under a pixel position (C0:BFE2): the cell index, the cell (folded), the tile, and the carry the
// routine's last compare leaves (set when the position lies in the map's right half).
struct TileUnder { uint16_t index, cell, tile; bool right_half; };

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
    // C1:2558  Lists the panels (mode 0: tile $69, else $74) and builds GoldPanels from the list;
    // none: GoldPanels and the panel state are $FFFF.
    static void find_gold_panels();
    // C1:2335  Sets bit 15 of the panel state once every panel is done (mode 0: its cell shows tile
    // $70; mode 1: its entry has state bit 0). Returns what the routine leaves for its callers.
    struct Checked {
        uint16_t a = 0, x = 0, y = 0;
        bool sets_xy = false;          // mode 0 looked at a cell: X is its cell, Y is 2
        bool compared = false;         // the flags are those of comparing cmp_lhs with cmp_rhs
        uint16_t cmp_lhs = 0, cmp_rhs = 0;
        bool z_set = false;            // mode 1 left a panel not done: a "bit 0 clear" test sets Z
        bool finished = false;         // the panel state's bit 15 was just set: N and Z follow A
        bool advanced = false;         // an entry was passed (its address add left V clear)
    };
    static Checked check_gold_panels();
    // C1:2A9C  Finds the exit gate cell and its screen position.
    static void find_gate();
};

// Stage setup: the decoders that fill the cell maps from the stage data.
// What an expansion to the scratch map leaves behind.
struct Expanded { uint16_t offset, last, data_end; bool carry; };

class Setup {
public:
    // C0:F5AF  The cell codes of TileMap lose their upper byte; copied to the cell list
    // (TileItemList), and +1 to the scratch map.
    // Returns the last cell code (what the routine leaves in A).
    static uint16_t tile_layers_init();
    // C1:2139  Lists the TileMap cells holding tile $C2 into TileItemList (128 entries).
    // Returns the last cell listed (X is its list slot, Y the cell).
    struct Listed { uint16_t slot, cell; };
    static Listed list_c2_tiles();
    // C0:F6E5  TileMap and the graphics map from the cell list and the tileset at [$76].
    // Returns what the routine leaves in A (the last graphics word), X (its map offset) and Y.
    struct Built { uint16_t a, x, y; };
    static Built build_cell_maps();
    // C0:F2A0  Run-length data at the pointer in [$7F] + $4E, into the scratch map at BlastCellType.
    static Expanded decode_cell_runs();
    // C0:2024  The same from the pointer in [$7C], with a row-count header.
    static Expanded decode_runs_at_7c();
    // CC:7D95  Run-length data at [$6D] into $7F2000; [$6D] ends past the data.
    static uint16_t unpack_runs(bool* carry);   // the last word written
};

// The cell bit maps at $7F6000: per 8 x 8 pixel cell, which bits of the object pattern it already
// holds. C0:F085 / C0:F14E build 16 row pairs of masks from the pattern at $7F6100 / $7F6300 (each
// mask is merged into two cells by C0:F117, which only these two call).
class CellBitmaps {
public:
    enum class Set { A, B };   // A: pattern $7F6100, start cell $4C;  B: pattern $7F6300, start cell $4A
    // C0:F085 / C0:F14E  X and Y are those of the last merge; the carry and overflow those of the
    // last address add.
    struct Built { uint16_t a, x, y; bool carry, overflow; };
    static Built build(Set which, uint16_t x_in, uint16_t y_in);
};


// The battle arena shrinking: from 0:3x on the timer the cells of the border script turn into
// solid blocks one after another, one cell every third frame.
class ArenaShrink {
public:
    // C0:D843  Starts the shrink when the timer reads 0:3x with the stage not yet over; once it is
    // running steps it, until the script has run out. (The carry it leaves is that of the last
    // compare, or the step's own.)
    static void gate();
    // C0:D5BB  One step: every third call takes the next cell of the script C5:E1C9 (the entry
    // names the lists $7F0B10 / $7F0D10 hold the cell and graphics index of) and turns the next cell
    // of the list C5:E25A into a solid block ($C1) with a sound. The end of that list ends the entry;
    // $FF (or $FE with no players) ends the script.
    static void step();

private:
    static void script_done();
};

// Block respawn: on some stages the destroyed blocks grow back, one at a time, from a list of
// cells ($7F0300) built when the stage starts (BuildRespawnList).
class BlockRespawn {
public:
    // C0:D8E8  Every frame: runs the animation of the block being respawned, or counts down to the
    // next one (stages 2x pick at once).
    static void tick();
    // C0:D88F  One frame of the animation of the block coming back.
    static void animate();
    // C0:D98D  Picks the first listed cell that is empty and has no object on or beside it.
    static void pick();
    // C0:D9F0  Whether the cell in $52 is the cell of an object of the list $7E2620 or beside it
    // (one cell left, right, up or down); $54 is the last object's cell looked at.
    static bool near_object();
    // C0:F415  Empties the table of cells that may respawn.
    static void clear_list();
    // C0:F428  Fills it (and the graphics indices) from the empty-ground cells of the map; stages
    // without a respawn table leave it alone.
    static void build_list();
};

// A soft block that was hit dissolving (the object [$6A] of the list $7E2860).
class BlockDestroy {
public:
    // C0:DCDA  One frame of the dissolve.
    static void tick();
    // C0:DD76  The block is gone: battle may replace it from the queue, else it is freed.
    static void gone();
    // C0:DE13  Battle: the next queued graphics word replaces the block; returns whether it did.
    static bool replace_from_queue();
};

}  // namespace stage

// Hook-table adapters (game.c); these routines have many asm callers, so the registers are the
// original's.
extern "C" void Stage_ArenaShrinkGate(void);
extern "C" void Stage_ArenaShrinkStep(void);
extern "C" void Stage_RespawnAnimStep(void);
extern "C" void Stage_RespawnPick(void);
extern "C" void Stage_RespawnTick(void);
extern "C" void Stage_CellNearObject(void);
extern "C" void Stage_BlockDestroyTick(void);
extern "C" void Stage_BlockGone(void);
extern "C" void Stage_BlockReplaceQueue(void);
extern "C" void Stage_ClearCellList(void);
extern "C" void Stage_BuildRespawnList(void);
extern "C" void Stage_TileAt(void);
extern "C" void Stage_GfxIndexAt(void);
extern "C" void Stage_CellCentre(void);
extern "C" void Stage_FindTile(void);
extern "C" void Stage_FindItem(void);
extern "C" void Stage_FindGoldPanels(void);
extern "C" void Stage_CheckGoldPanels(void);
extern "C" void Stage_FindExitGate(void);
extern "C" void Stage_TileLayersInit(void);
extern "C" void Stage_ListC2Tiles(void);
extern "C" void Stage_BuildCellMaps(void);
extern "C" void Stage_DecodeCellRuns(void);
extern "C" void Stage_DecodeRunsAt7C(void);
extern "C" void Stage_UnpackRuns(void);
extern "C" void Stage_CellBitmapsA(void);
extern "C" void Stage_CellBitmapsB(void);
// The register contracts without the return, for the routines of game.c that still do the same
// work inline: CellCentre with the cell in A, find with the code in $94 and the list at [$97].

// For the C callers (enemy routines, scans) that need the values, not the scratch words the asm
// leaves: the same lookups, returned.
extern "C" {
struct StageTile { uint16_t tile, cell; int carry; };
StageTile Stage_TileUnder(uint16_t x, uint16_t y);
}
extern "C" void Stage_FindCore(int floor_layer);
