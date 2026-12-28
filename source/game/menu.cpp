// The widgets of the menu and scene screens: see menu.hpp.
#include "menu.hpp"

#include "tile_memory.hpp"
#include "menu_tables.hpp"
#include "state.hpp"
#include "data.hpp"

namespace menu {
namespace {

using core::TileMemory;

// ---- the pointer ----

constexpr unsigned kFramesPerAnimation = 3;    // the pointer's picture changes every 8 frames
constexpr uint8_t kRestingPicture = 4;
constexpr uint8_t kPictureMask = 3;

uint8_t pointer_picture(bool selected) {
    return selected ? uint8_t((g_state->scene.frame >> kFramesPerAnimation) & kPictureMask) : kRestingPicture;
}

// ---- the count ----

constexpr uint16_t kCountPlace = 0x408B;        // the count's own picture ...
constexpr uint8_t kCountMask = 0x0F;           // ... of the count's low four bits
constexpr unsigned kFramesPerArrows = 8, kArrowPictures = 4;

// ---- the continue screen ----

constexpr uint16_t kCountdownPlace = 0x40C7;
constexpr unsigned kFramesPerSecond = 64;

// ---- the option screens' set-ups ----

// How far the column of each of the three lists is moved.
constexpr unsigned kLists = 3;
constexpr uint16_t kListOffsets[kLists] = {0x0000, 0x0010, 0x0400};

// ---- the tile blocks ----

constexpr unsigned kBlockSide = 16, kSmallBlockSide = 8;
constexpr unsigned kMapWidth = 0x20;           // words in a row of the map
constexpr uint16_t kPriorityBit = 0x2000;      // a tile word's: in front of the sprites
constexpr uint8_t kPaletteBits = 0x1C;         // of a tile word's high byte
constexpr uint8_t kSecondPalette = 0x04;       // the one the winner's colour replaces
constexpr unsigned kPaletteShift = 2;
constexpr unsigned kWinnerColours = 4;

// A table of a picture: a tile number picks a word.
uint16_t table_word(uint32_t table, uint8_t tile) { return data::words(table)[tile]; }

// A block of tiles written to the map: `rows` rows of `columns` tiles. `take` makes a tile's word.
template <class Take>
void draw_rows(data::Reader &source, unsigned rows, unsigned columns, uint16_t at, Take take) {
    for (unsigned row = 0; row < rows; row++) {
        TileMemory::seek(at);
        for (unsigned column = 0; column < columns; column++) {
            const uint16_t word = take(source.byte());
            TileMemory::put(uint8_t(word), uint8_t(word >> 8));
        }
        at = uint16_t(at + kMapWidth);
    }
}

}  // namespace

// ---- the pointers ----

void PointerColumn::draw(Where where, uint16_t offset, uint16_t selected) {
    const menu_tables::Tables &t = menu_tables::all();
    const auto &places = where == Where::Menu ? t.menu_pointer_places : t.list_pointer_places;
    for (unsigned row = 0; row < kRows; row++) {
        TileMemory::seek(uint16_t(places[row] + offset));
        for (const uint16_t tile : t.pointer[pointer_picture(row == selected)]) TileMemory::put(tile);
    }
}

void CountColumn::draw(uint16_t offset, uint16_t count) {
    const menu_tables::Tables &t = menu_tables::all();
    TileMemory::seek(uint16_t(kCountPlace + offset));
    TileMemory::put(t.count[count & kCountMask]);
    const auto &arrows = t.count_arrows[g_state->scene.frame / kFramesPerArrows % kArrowPictures];
    for (unsigned arrow = 0; arrow < kArrows; arrow++) {
        TileMemory::seek(uint16_t(t.count_arrow_places[arrow] + offset));
        TileMemory::put(arrows[arrow]);
    }
}

void ChoiceColumn::draw(uint16_t selected) {
    const menu_tables::Tables &t = menu_tables::all();
    for (unsigned row = 0; row < kRows; row++) {
        TileMemory::seek(t.choice_places[row]);
        TileMemory::put(t.choices[row][pointer_picture(row == selected)]);
    }
}

void draw_countdown(uint16_t frames_left) {
    TileMemory::seek(kCountdownPlace);
    for (const uint16_t tile : menu_tables::all().countdown.at(frames_left / kFramesPerSecond)) TileMemory::put(tile);
}

// ---- the option rows ----

void OptionPictures::draw(Where where, const Rows &rows, uint16_t offset) {
    const menu_tables::Tables &t = menu_tables::all();
    const auto &places = where == Where::Plain ? t.option_places : t.second_option_places;
    for (unsigned row = 0; row < kRows; row++) {
        TileMemory::seek(uint16_t(places[row] + offset));
        for (const uint16_t tile : rows.options[row]->values.at(rows.value(row))) TileMemory::put(tile);
    }
}

uint16_t OptionPictures::Rows::highest(unsigned row) const { return uint16_t(options[row]->values.size() - 1); }

OptionPictures::Rows OptionPictures::players() {
    const menu_tables::Option *const people = &menu_tables::all().played_by;
    auto &who = g_state->menu.options.played_by;
    return {{people, people, people, people}, {&who[0], &who[1], &who[2], &who[3]}};
}

OptionPictures::Rows OptionPictures::rules() {
    const menu_tables::Tables &t = menu_tables::all();
    BattleOptions &o = g_state->menu.options;
    return {{&t.computer_level, &t.battles_to_win, &t.time_limit, &t.golden_bomber}, {&o.level_of_computers, &o.battles_to_win, &o.time_limit, &o.golden_bomber}};
}

void OptionPictures::draw_first() { draw(Where::Plain, players(), 0x0010); }
void OptionPictures::draw_second() { draw(Where::Shifted, players(), 0x0600); }
void OptionPictures::draw_third() { draw(Where::Plain, rules(), 0x0400); }

void OptionPictures::draw_pointers() {
    const uint16_t selected[kLists] = {g_state->menu.match, g_state->menu.player_row, g_state->menu.rule_row};
    for (unsigned list = 0; list < kLists; list++) PointerColumn::draw(PointerColumn::Where::Menu, kListOffsets[list], selected[list]);
}

// ---- the tile blocks ----

void TileBlocks::draw_plain(const Block &b) {
    data::Reader tiles(b.tiles);
    draw_rows(tiles, kBlockSide, kBlockSide, b.at, [&](uint8_t tile) { return table_word(b.table, tile); });
}

void TileBlocks::draw_coloured(const Block &b) {
    const uint8_t colour = uint8_t((g_state->battle.winner & (kWinnerColours - 1)) + 1);
    data::Reader tiles(b.tiles);
    draw_rows(tiles, kBlockSide, kBlockSide, b.at, [&](uint8_t tile) {
        uint16_t word = table_word(b.table, tile);
        uint8_t attributes = uint8_t(word >> 8);
        if ((attributes & kPaletteBits) == kSecondPalette)
            attributes = uint8_t((attributes & ~kPaletteBits) | colour << kPaletteShift);
        return uint16_t(uint8_t(word) | attributes << 8);
    });
}

void TileBlocks::draw_small(const Block &b) {
    data::Reader tiles(b.tiles);
    uint16_t at = b.at;
    for (unsigned row = 0; row < kSmallBlockSide; row++) {
        draw_rows(tiles, 1, kSmallBlockSide, at, [&](uint8_t tile) { return uint16_t(table_word(b.table, tile) & ~kPriorityBit); });
        tiles.skip(kSmallBlockSide);   // the source has 16 tiles to a row
        at = uint16_t(at + kMapWidth);
    }
}

void TileBlocks::draw_list_plain(uint32_t list) {
    data::Reader s(list);
    const uint32_t table = s.place();
    while (const uint32_t tiles = s.place()) draw_plain({tiles, table, s.word()});
}

void TileBlocks::draw_list_coloured(uint32_t list) {
    data::Reader s(list);
    const uint32_t table = s.place();
    while (const uint32_t tiles = s.place()) draw_coloured({tiles, table, s.word()});
}

void TileBlocks::draw_list_small(uint32_t list) {
    data::Reader s(list);
    while (const uint32_t table = s.place()) {
        const uint32_t tiles = s.place();
        draw_small({tiles, table, s.word()});
    }
}

// ---- the pads ----

void Pads::update() {
    uint16_t any_pressed = 0;
    for (unsigned n = 0; n < kPads; n++) {
        PadButtons &pad = g_state->scene.pads[n];
        const uint16_t held = g_state->pads.plugged[n] ? g_state->pads.buttons[n] : uint16_t(0);
        pad.pressed = uint16_t((held ^ pad.before) & held);
        pad.held = pad.before = held;
        any_pressed |= pad.pressed;
    }
    g_state->scene.pressed = any_pressed;
    const uint16_t winner = g_state->battle.winner & (kWinnerColours - 1);
    g_state->scene.pressed_on_any_pad = g_state->scene.pads[winner].pressed;
}

}  // namespace menu
