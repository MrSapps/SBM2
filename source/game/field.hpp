// The cells of the play field, and what a stage remembers of them.
//
// A cell's number is its place in a map: row << 7 | column << 1, on a field of 32 rows.
#pragma once
#include <cstdint>

struct CellMaps {
    static constexpr int kCells = 32 * 64;
    static constexpr uint16_t kBytes = 2 * kCells;     // the first number that is no cell's

    // Two fields each, one after the other: what is on the cells now, and what lies under it.
    uint16_t tiles[2 * kCells] = {};
    // The picture is made of pieces of 8 x 8 pixels with a number of their own (stage::Map::gfx_index_at); the second
    // half has the ones that come back when what is on a cell goes.
    uint16_t pictures[2 * kCells] = {};
    uint16_t blasts[kCells] = {};                      // 0xFFFF: a blast reaches the cell

    // A flame can point below the field: nothing is there, and nothing stays there.
    uint16_t &at(uint16_t *map, uint16_t cell) { return cell < kBytes ? map[cell / 2] : (nowhere = 0); }

private:
    uint16_t nowhere = 0;
};

// A cell, and the number of its picture.
struct CellPlace {
    uint16_t cell = 0, picture = 0;
};

// Cells of one kind, up to the one with bit 15.
struct CellPlaces {
    static constexpr int kMost = 64;
    CellPlace list[kMost + 1] = {};

    const CellPlace *begin() const { return list; }
    const CellPlace *end() const {
        const CellPlace *p = list;
        while (!(p->cell & 0x8000)) p++;
        return p;
    }
    void clear() { list[0].cell = 0xFFFF; }
};

// A cell that does something: a switch, a panel, a trap. The state says how far it is; 0xFFFF ends a list.
struct SpecialCell {
    static constexpr uint16_t kEnd = 0xFFFF;
    uint16_t state = 0, cell = 0, picture = 0;
    uint16_t drawn = 0;                                // the picture the light switch was last given

    bool is_end() const { return state == kEnd; }
    bool is_none() const { return state & 0x8000; }    // a list's end, or done with
};

// A soft block or an item that burns away.
struct DissolvingCell {
    uint16_t picture = 0xFFFF;                         // bit 15: free
    uint16_t cell = 0xFFFF;
    uint8_t type = 0xFF, frame = 0xFF;                 // what burns, and the place in its pictures
    uint8_t delay = 0xFF, wait = 0xFF;                 // steps a picture stays; steps left of this one
    uint16_t attributes = 0xFFFF;                      // of its pictures

    bool live() const { return !(picture & 0x8000); }
};

// A cell whose floor changes by itself.
struct AnimatedFloor {
    uint16_t state = 0xFFFF;                           // bit 15: free; bit 14: it loops
    uint16_t picture = 0xFFFF, cell = 0xFFFF, wait = 0xFFFF, frame = 0xFFFF;
    uint32_t frames = 0;                               // the table of its pictures

    bool live() const { return !(state & 0x8000); }
};

// A magnet: bit 15 of its state says there is none, bit 0 that it holds a bomb.
struct MagnetRecord {
    uint16_t state = 0, cell = 0, picture = 0, tile = 0;
    uint16_t facing = 0;                               // 0, 2, 4, 6: clockwise quarter turns

    bool is_none() const { return state & 0x8000; }
};

struct FieldState {
    CellMaps maps;
    // The cells as the stage began, for enemies that come back somewhere else; its soft blocks and its empty cells, 128
    // of each, again and again if there are fewer.
    uint16_t first_tiles[CellMaps::kCells] = {};
    static constexpr int kListed = 128;
    uint16_t soft_blocks[kListed] = {}, empty_cells[kListed] = {};

    CellPlaces special;                                // power spots, or the furnace
    CellPlaces fuses;                                  // ... of the second world; the gates of others
    static constexpr int kMostPanels = 16;
    SpecialCell light_switch[2], button[2], button_block[2], shuttle_switch[2];
    SpecialCell switch_panels[17], gold_panels[kMostPanels + 1];
    SpecialCell traps[17], crumbling[33];
    MagnetRecord magnets[4];

    // What the blocks hide. A stage has {cell, item} pairs, a battle just the pictures of the items to come.
    static constexpr int kMostHidden = 160;
    uint16_t hidden[kMostHidden] = {};
    uint16_t returning[128] = {};                      // what lost items are still to turn up, by number
    uint16_t free_cells[kListed] = {};                 // ... and where

    DissolvingCell dissolving[32];
    AnimatedFloor animated[16];

    // Where the soft blocks grow back, up to cell 0; and the one that grows.
    CellPlace grow_places[CellMaps::kCells / 2 + 16];
    struct {
        uint16_t picture = 0, cell = 0;                // picture 0: none
        uint16_t frame = 0;                            // which of its pictures is next
        uint8_t delay = 0, wait = 0;
    } growing;
    CellPlace arena_places[11 * 13];                   // of a battle, row by row
};
