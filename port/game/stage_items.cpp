#include "stage_items.hpp"

#include <cstdint>

#include "random.hpp"
#include "stage.hpp"
#include "tiles.hpp"
#include "wram.hpp"
#include "wram_names.hpp"
#include "shared_constants.hpp"
#include "data.hpp"

namespace rom {
namespace {
inline uint16_t blocks_to_remove(uint16_t arena) { return wram::rom16(data::at(data::Name::StageItemsBlocksToRemove) + 2u * arena); }
// Of an arena: how many of each kind of item its blocks hide, negative after the last kind.
inline uint32_t item_counts(uint16_t arena) { return wram::rom24(data::at(data::Name::StageItemCounts) + 4u * arena); }
inline uint16_t item_of_kind(uint16_t kind) { return wram::rom16(data::at(data::Name::ItemPictures) + 2u * kind); }
// Of a stage: the items its blocks hide, up to $FFFF.
inline uint32_t stage_items(uint16_t stage) { return wram::rom24(data::at(data::Name::StageItems) + 3u * stage); }
}  // namespace
}  // namespace rom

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
    void fill(uint32_t counts) {
        for (uint16_t kind = 0;; kind++)
            for (uint16_t placed = 0;; placed++) {
                const uint16_t at = random_free();    // (drawn even when nothing is left to place)
                const uint16_t wanted = wram::rom16(counts + 2u * kind);
                if (wanted & 0x8000) return;
                if (placed == wanted) break;
                place(at) = rom::item_of_kind(kind);
            }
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

// C1:210C  Teleporters come back in one of these.
void list_empty_cells() {
    int found = 0;
    for (uint16_t cell = 0; found < FieldState::kListed; cell = (cell + 2) % CellMaps::kBytes)
        if (!cells::tile(cell)) g_state->field.empty_cells[found++] = cell;
}

// C1:2166
void hide_stage_items() {
    constexpr uint16_t kLevel = 0x0F, kBossLevel = 7;
    const uint16_t stage = current_stage();
    if ((stage & kLevel) >= kBossLevel) return;
    Setup::list_soft_blocks();
    list_empty_cells();
    HiddenItems hidden;
    for (uint32_t at = rom::stage_items(stage); wram::rom16(at) != kListEnd; at += 2) {
        draw();
        hidden.add(wram::rom16(at));
    }
}

}  // namespace

void thin_out_blocks() {
    if (!in_battle()) return;
    Sweep sweep;
    uint16_t left = rom::blocks_to_remove(current_stage());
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
    if (in_battle()) BattlePool().fill(rom::item_counts(current_stage()));
    else hide_stage_items();
}

}  // namespace stage
