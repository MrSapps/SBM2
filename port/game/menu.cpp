// The widgets of the menu and scene screens: see menu.hpp.
#include "menu.hpp"

#include "tile_memory.hpp"
#include "rom.hpp"
#include "wram.hpp"
#include "data.hpp"

// The tables in the ROM that only this file reads.
namespace rom {
// The menus and scenes (bank CC unless noted): the tile words their pictures are made of, by tile number
// (CC:9575 for the menus, C7:C89A for the continue screen and the others).
inline uint16_t menu_tile(uint8_t index) { return wram::rom16(data::at(data::Name::MenuTiles) + 2u * index); }
inline uint16_t scene_tile(uint8_t index) { return wram::rom16(data::at(data::Name::SceneTiles) + 2u * index); }
// The four pointers of a menu or a list: the VRAM word of each row's cell (CC:6B96, CC:6CBA), and the two tile
// numbers of the pointer's picture (CC:6B9E: pictures 0-3 animate, 4 is the pointer at rest).
inline uint8_t pointer_tile(uint8_t picture, unsigned half) { return wram::rom8(data::at(data::Name::MenuPointerTile) + 2u * picture + half); }
// The count screen: the count's tile by its value (CC:6D6B), the cells of its two arrows (CC:6D5F) and the
// tile of each arrow by the picture it is in (CC:6D63).
inline uint8_t count_tile(uint8_t count) { return wram::rom8(data::at(data::Name::MenuCountTile) + count); }
inline uint16_t count_arrow_cell(unsigned arrow) { return wram::rom16(data::at(data::Name::MenuCountArrowCell) + 2u * arrow); }
inline uint8_t count_arrow_tile(uint16_t index) { return wram::rom8(data::at(data::Name::MenuCountArrowTile) + index); }
// The option rows: the VRAM word of each row's cell on the first and second screen (CC:6816, CC:6A82).
inline uint16_t option_cell(unsigned row) { return wram::rom16(data::at(data::Name::MenuOptionCell) + 2u * row); }
inline uint16_t option_cell_shifted(unsigned row) { return wram::rom16(data::at(data::Name::MenuOptionCellShifted) + 2u * row); }
// The continue screen: the VRAM word of each choice (CC:4564), its tile by row and picture (CC:4568, 8 to a
// row), and the countdown's tiles by the pair the seconds pick (CC:4455).
inline uint16_t choice_cell(unsigned row) { return wram::rom16(data::at(data::Name::MenuChoiceCell) + 2u * row); }
inline uint8_t choice_tile(unsigned row, uint8_t picture) { return wram::rom8(data::at(data::Name::MenuChoiceTile) + 8u * row + picture); }
inline uint8_t countdown_tile(uint16_t index) { return wram::rom8(data::at(data::Name::MenuCountdownTile) + index); }
}  // namespace rom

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

constexpr uint16_t kCountVram = 0x408B;        // the count's own picture ...
constexpr uint8_t kCountMask = 0x0F;           // ... of the count's low four bits
constexpr unsigned kCountArrows = 2;
constexpr unsigned kArrowPeriod = 2;           // the arrows change every 4 frames, through 4 pairs
constexpr uint16_t kArrowPairMask = 6;
constexpr uint16_t kArrowTileMask = 0x0F;

// ---- the rows of options ----

constexpr unsigned kRowTiles = 3;

// ---- the continue screen ----

constexpr uint16_t kCountdownVram = 0x40C7;
constexpr unsigned kCountdownTiles = 2;
constexpr uint16_t kCountdownMask = 0x0FC0;    // of the frames left: the seconds ...
constexpr unsigned kCountdownShift = 5;        // ... as the table's pair of tiles

// ---- the option screens' set-ups (CC:79CB, 79FE, 7A31, 7982) ----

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

// A word of the menus' tile table (CC:9575): the tile and its attributes.
uint16_t tile_word(uint8_t index) { return rom::menu_tile(index); }

// A table of a picture: a tile number picks a word.
uint16_t table_word(uint32_t table, uint8_t tile) { return peek16(table + 2u * tile); }

// Bytes read one after the other from a 24-bit address that wraps inside its bank, as the original's
// 16-bit pointer does.
class Stream {
public:
    explicit Stream(uint32_t at) : bank_(uint8_t(at >> 16)), offset_(uint16_t(at)) {}
    uint8_t u8() { return peek8(address(offset_++)); }
    uint32_t u24() {
        const uint32_t low = u8(), mid = u8();
        return low | mid << 8 | uint32_t(u8()) << 16;
    }
    uint16_t u16() {
        const uint16_t low = u8();
        return uint16_t(low | u8() << 8);
    }
    void skip(uint16_t bytes) { offset_ = uint16_t(offset_ + bytes); }

private:
    uint32_t address(uint16_t offset) const { return uint32_t(bank_) << 16 | offset; }
    uint8_t bank_;
    uint16_t offset_;
};

// A block of tiles written to the map: `rows` rows of `columns` tiles. `take` makes a tile's word.
template <class Take>
void draw_rows(Stream &source, unsigned rows, unsigned columns, uint16_t at, Take take) {
    for (unsigned row = 0; row < rows; row++) {
        TileMemory::seek(at);
        for (unsigned column = 0; column < columns; column++) {
            const uint16_t word = take(source.u8());
            TileMemory::put(uint8_t(word), uint8_t(word >> 8));
        }
        at = uint16_t(at + kMapWidth);
    }
}

}  // namespace

// ---- the pointers ----

void PointerColumn::draw(Where where, uint16_t offset, uint16_t selected) {
    for (unsigned row = 0; row < kRows; row++) {
        const uint16_t cell = where == Where::Menu ? rom::menu_pointer_cell(row) : rom::list_pointer_cell(row);
        TileMemory::seek(uint16_t(cell + offset));
        const uint8_t picture = pointer_picture(row == selected);
        TileMemory::put(tile_word(rom::pointer_tile(picture, 0)));
        TileMemory::put(tile_word(rom::pointer_tile(picture, 1)));
    }
}

void CountColumn::draw(uint16_t offset, uint16_t count) {
    TileMemory::seek(uint16_t(kCountVram + offset));
    TileMemory::put(tile_word(rom::count_tile(uint8_t(count & kCountMask))));
    const uint16_t pair = (g_state->scene.frame >> kArrowPeriod) & kArrowPairMask;
    for (unsigned arrow = 0; arrow < kCountArrows; arrow++) {
        TileMemory::seek(uint16_t(rom::count_arrow_cell(arrow) + offset));
        TileMemory::put(tile_word(rom::count_arrow_tile((pair + arrow) & kArrowTileMask)));
    }
}

void ChoiceColumn::draw(uint16_t selected) {
    for (unsigned row = 0; row < kRows; row++) {
        TileMemory::seek(rom::choice_cell(row));
        const uint8_t picture = pointer_picture(row == selected);
        TileMemory::put(rom::scene_tile(rom::choice_tile(row, picture)));
    }
}

void draw_countdown(uint16_t frames_left) {
    TileMemory::seek(kCountdownVram);
    const uint16_t pair = uint16_t((frames_left & kCountdownMask) >> kCountdownShift);
    for (unsigned digit = 0; digit < kCountdownTiles; digit++)
        TileMemory::put(rom::scene_tile(rom::countdown_tile(uint16_t(pair + digit))));
}

// ---- the option rows ----

void OptionPictures::draw(Where where, const Rows &rows, uint16_t offset) {
    for (unsigned row = 0; row < kRows; row++) {
        const uint16_t cell = where == Where::Plain ? rom::option_cell(row) : rom::option_cell_shifted(row);
        TileMemory::seek(uint16_t(cell + offset));
        // The row's table: its highest value (a byte), then the tiles of every value.
        const uint32_t picture = rows.pictures[row] + 1 + uint32_t(kRowTiles) * rows.value(row);
        for (unsigned tile = 0; tile < kRowTiles; tile++)
            TileMemory::put(tile_word(peek8(picture + tile)));
    }
}

uint8_t OptionPictures::Rows::highest(unsigned row) const { return peek8(pictures[row]); }

OptionPictures::Rows OptionPictures::players() {
    auto &who = g_state->menu.options.played_by;
    return {{data::at(data::Name::MenuPlayerChoices), data::at(data::Name::MenuPlayerChoices), data::at(data::Name::MenuPlayerChoices), data::at(data::Name::MenuPlayerChoices)}, {&who[0], &who[1], &who[2], &who[3]}};
}

OptionPictures::Rows OptionPictures::rules() {
    BattleOptions &o = g_state->menu.options;
    return {{data::at(data::Name::MenuComputerLevels), data::at(data::Name::MenuBattlesToWin), data::at(data::Name::MenuTimeLimits), data::at(data::Name::MenuGoldenBomber)}, {&o.level_of_computers, &o.battles_to_win, &o.time_limit, &o.golden_bomber}};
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
    Stream tiles(b.tiles);
    draw_rows(tiles, kBlockSide, kBlockSide, b.at, [&](uint8_t tile) { return table_word(b.table, tile); });
}

void TileBlocks::draw_coloured(const Block &b) {
    const uint8_t colour = uint8_t((g_state->battle.winner & (kWinnerColours - 1)) + 1);
    Stream tiles(b.tiles);
    draw_rows(tiles, kBlockSide, kBlockSide, b.at, [&](uint8_t tile) {
        uint16_t word = table_word(b.table, tile);
        uint8_t attributes = uint8_t(word >> 8);
        if ((attributes & kPaletteBits) == kSecondPalette)
            attributes = uint8_t((attributes & ~kPaletteBits) | colour << kPaletteShift);
        return uint16_t(uint8_t(word) | attributes << 8);
    });
}

void TileBlocks::draw_small(const Block &b) {
    Stream tiles(b.tiles);
    uint16_t at = b.at;
    for (unsigned row = 0; row < kSmallBlockSide; row++) {
        draw_rows(tiles, 1, kSmallBlockSide, at, [&](uint8_t tile) { return uint16_t(table_word(b.table, tile) & ~kPriorityBit); });
        tiles.skip(kSmallBlockSide);   // the source has 16 tiles to a row
        at = uint16_t(at + kMapWidth);
    }
}

void TileBlocks::draw_list_plain(uint32_t list) {
    Stream s(list);
    const uint32_t table = s.u24();
    while (const uint32_t tiles = s.u24()) draw_plain({tiles, table, s.u16()});
}

void TileBlocks::draw_list_coloured(uint32_t list) {
    Stream s(list);
    const uint32_t table = s.u24();
    while (const uint32_t tiles = s.u24()) draw_coloured({tiles, table, s.u16()});
}

void TileBlocks::draw_list_small(uint32_t list) {
    Stream s(list);
    while (const uint32_t table = s.u24()) {
        const uint32_t tiles = s.u24();
        draw_small({tiles, table, s.u16()});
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
