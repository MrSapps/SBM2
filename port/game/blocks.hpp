// The blocks of a stage that change while it is played (docs/restructure-plan.md): soft blocks that
// dissolve when a flame hits them and what they hid, cells with an animated floor, soft blocks that
// grow back, and the battle arena that fills up with solid blocks when the time runs out.
//
// Replaces C0:D52B-DE13 (without DDF7, stage::Map::restore), DE63, DEA5, E076, F415, F428, F4A1 and
// C1:03D2, 0761, 2200, 223D.
#pragma once
#include <cstdint>
#include <optional>

#include "wram.hpp"

namespace blocks {

// A soft block, a trap or an item that dissolves.
class DissolvingBlock {
public:
    // C0:DCB4  Every other frame, a step of each. Returns how many there were.
    static void update_all();
    // C0:AC6E  Whether the block on `cell` is dissolving.
    static bool on(uint16_t cell);
    // C0:958B  A pushed block that stopped in a flame dissolves. (`looked_at` is the pixel position looked
    // up last, which the original takes for the graphics index it compares with.)
    static void start_pushed(uint16_t cell, uint16_t gfx, uint16_t looked_at);
    // C0:468F  A trap opens under player `number` (from 0).
    static void start_trap(uint16_t cell, uint16_t gfx, uint16_t looked_at, int number);
    // C0:EF44  A flame burns what is on `cell`, a thing of that type.
    static void burn(uint16_t type, uint16_t cell, uint16_t gfx, uint16_t attributes);

private:
    explicit DissolvingBlock(DissolvingCell &record) : r_(record) {}

    void update() const;                   // C0:DCDA
    void gone() const;                     // C0:DD76
    bool show_battle_item() const;         // C0:DE13
    void show_hidden_item() const;         // C1:2200
    void let_hidden_object_out() const;    // C0:DD9B

    DissolvingCell &r_;
};

// A cell whose floor changes by itself. A new picture may bring another tile code with it, and what lies on the cell
// feels that.
class AnimatedCell {
public:
    // C0:DA42  Every other frame, a step of each. Returns how many there were.
    static void update_all();
    // The first record not in use.
    static std::optional<AnimatedCell> allocate();
    // C0:48F5  The one on `cell` starts over; false if there is none.
    static bool start_over(uint16_t cell);
    // Runs the pictures of `table` on `cell` once.
    void start(uint16_t cell, uint16_t gfx, uint32_t table) const;

private:
    struct Frame { uint16_t gfx, time, tile; };

    explicit AnimatedCell(AnimatedFloor &record) : r_(record) {}
    void free() const { r_.state = 0xFFFF; }

    void update() const;                    // C0:DA60
    std::optional<Frame> next_frame() const;
    void clear_the_cell() const;            // C0:DB1D

    AnimatedFloor &r_;
};

// On some stages the soft blocks grow back, one at a time.
namespace regrowth {
// C0:F428  Stage setup: notes where the soft blocks stand (on the other stages it does nothing).
void list_blocks();
// C0:D8E8  Each frame: the block that is growing, or the wait for the next one.
void update();
// C0:D7CC  The arena closes over `cell`: a block growing there stops.
void stop_on(uint16_t cell);
}  // namespace regrowth

// The end of a battle: from 0:33 on solid blocks fall into the arena, cell after cell.
namespace closing_arena {
// C0:F4A1  Battle setup: numbers the places of the arena, row by row.
void list_places();
// C0:D843  Each frame of a battle.
void update();
// C0:E076  Each frame of a battle: while no bomb lies about, takes one cell after another out of
// BlastMap (the closing arena marks whole sides, which nothing else would clear).
void sweep_blast_marks();
}  // namespace closing_arena

// Each frame: all records of a kind (the dissolving ones every other frame), and what the original leaves for
// the routines after it, the count and the bank.
void update_dissolving();
void update_animated_cells();

}  // namespace blocks
