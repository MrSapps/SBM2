#include "stage_items.hpp"

#include <cstdint>
#include <vector>

#include "random.hpp"
#include "stage.hpp"
#include "tiles.hpp"
#include "cells.hpp"
#include "shared_constants.hpp"
#include "stage_tables.hpp"

namespace stage {
namespace {

uint16_t current_stage() { return g_state->stage.number; }
bool in_battle() { return g_state->mode.flags & game_mode::Battle; }
uint16_t draw() {
    core::Random::next_frame();
    return g_state->random.numbers[0];
}

// ---- soft blocks taken away ----

constexpr uint16_t kTileType = 0x3F, kSoftBlock = 2;
constexpr uint16_t kGoesFrom = 0x80;                  // a block goes on a number from here on
constexpr uint16_t kCellPixels = 0x10, kLastCell = 0xF0;

// Goes over the screen's cells, row by row, again and again.
class Sweep {
public:
    TileUnder under() const {
        const TileUnder found = Map::tile_under(x_, y_);
        g_state->enemies.last_heading = found.cell;
        return found;
    }
    uint16_t gfx_index() const { return Map::gfx_index_at(x_, y_); }
    void advance() {
        x_ = (x_ + kCellPixels) & kLastCell;
        if (!x_) y_ = (y_ + kCellPixels) & kLastCell;
    }

private:
    uint16_t x_ = 0, y_ = 0;
};

// ---- what the blocks hide ----

// A battle: 64 places, each the picture of an item or nothing; an opened block takes the next one.
class BattlePool {
public:
    BattlePool() {
        for (uint16_t n = 0; n < kPlaces; n++) place(n) = kNothing;
        place(kPlaces) = kListEnd;
    }
    // (After each kind, and at the end, a number is drawn for nothing.)
    void fill(const std::vector<uint16_t> &counts) {
        for (size_t item = 0; item < counts.size(); item++) {
            for (uint16_t left = counts[item]; left; left--) place(random_free()) = stage_tables::all().item_pictures[item];
            random_free();
        }
        random_free();
    }

private:
    static constexpr uint16_t kPlaces = 64, kNothing = 0x8000;
    static uint16_t &place(uint16_t n) { return g_state->field.hidden[n]; }
    static uint16_t random_free() {
        for (;;) {
            const uint16_t n = draw() % kPlaces;
            if (place(n) & kNothing) return n;
        }
    }
};

// A stage: {cell, item} pairs.
class HiddenItems {
public:
    HiddenItems() { word(0) = kListEnd; }
    void add(uint16_t item) {
        const uint16_t cell = random_block();
        uint16_t end = 0;
        while (!(word(end) & 0x8000)) end++;
        word(end) = cell;
        word(end + 1) = item;
        word(end + 2) = kListEnd;
    }

private:
    static constexpr uint16_t kBlockTile = 0xC2;
    static uint16_t &word(uint16_t n) { return g_state->field.hidden[n]; }
    // (The items' words are looked through as well.)
    static bool lists(uint16_t cell) {
        for (uint16_t n = 0; !(word(n) & 0x8000); n++)
            if (word(n) == cell) return true;
        return false;
    }
    static uint16_t random_block() {
        for (;;) {
            const uint16_t cell = g_state->field.soft_blocks[draw() / 2 % FieldState::kListed];
            if (cells::tile(cell) == kBlockTile && !lists(cell)) return cell;
        }
    }
};

// Teleporters come back in one of these.
void list_empty_cells() {
    int found = 0;
    for (uint16_t cell = 0; found < FieldState::kListed; cell = (cell + 2) % CellMaps::kBytes)
        if (!cells::tile(cell)) g_state->field.empty_cells[found++] = cell;
}

void hide_stage_items() {
    constexpr uint16_t kLevel = 0x0F, kBossLevel = 7;
    const uint16_t stage = current_stage();
    if ((stage & kLevel) >= kBossLevel) return;
    Setup::list_soft_blocks();
    list_empty_cells();
    HiddenItems hidden;
    for (const uint16_t item : stage_tables::stage(stage).items) {
        draw();
        hidden.add(item);
    }
}

}  // namespace

void thin_out_blocks() {
    if (!in_battle()) return;
    Sweep sweep;
    uint16_t left = stage_tables::arena(current_stage()).blocks_to_remove;
    while (left) {
        const TileUnder block = sweep.under();
        if ((block.tile & kTileType) == kSoftBlock) {
            const uint16_t gfx = sweep.gfx_index();
            if (draw() >= kGoesFrom) {
                Map::restore(block.cell, gfx);
                left--;
                continue;
            }
        }
        sweep.advance();
    }
}

void hide_items() {
    if (in_battle()) BattlePool().fill(stage_tables::arena(current_stage()).item_counts);
    else hide_stage_items();
}

}  // namespace stage
