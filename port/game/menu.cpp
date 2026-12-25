// The widgets of the menu and scene screens: see menu.hpp.
#include "menu.hpp"

#include "core.hpp"
#include "dead_scratch.h"
#include "rom.hpp"
#include "wram.hpp"

// The tables in the ROM that only this file reads.
namespace rom {
// The menus and scenes (bank CC unless noted): the tile words their pictures are made of, by tile number
// (CC:9575 for the menus, C7:C89A for the continue screen and the others).
inline uint16_t menu_tile(uint8_t index) { return wram::rom16(0xCC9575u + 2u * index); }
inline uint16_t scene_tile(uint8_t index) { return wram::rom16(0xC7C89Au + 2u * index); }
// The four pointers of a menu or a list: the VRAM word of each row's cell (CC:6B96, CC:6CBA), and the two tile
// numbers of the pointer's picture (CC:6B9E: pictures 0-3 animate, 4 is the pointer at rest).
inline uint8_t pointer_tile(uint8_t picture, unsigned half) { return wram::rom8(0xCC6B9Eu + 2u * picture + half); }
// The count screen: the count's tile by its value (CC:6D6B), the cells of its two arrows (CC:6D5F) and the
// tile of each arrow by the picture it is in (CC:6D63).
inline uint8_t count_tile(uint8_t count) { return wram::rom8(0xCC6D6Bu + count); }
inline uint16_t count_arrow_cell(unsigned arrow) { return wram::rom16(0xCC6D5Fu + 2u * arrow); }
inline uint8_t count_arrow_tile(uint16_t index) { return wram::rom8(0xCC6D63u + index); }
// The option rows: the VRAM word of each row's cell on the first and second screen (CC:6816, CC:6A82).
inline uint16_t option_cell(unsigned row) { return wram::rom16(0xCC6816u + 2u * row); }
inline uint16_t option_cell_shifted(unsigned row) { return wram::rom16(0xCC6A82u + 2u * row); }
// The continue screen: the VRAM word of each choice (CC:4564), its tile by row and picture (CC:4568, 8 to a
// row), and the countdown's tiles by the pair the seconds pick (CC:4455).
inline uint16_t choice_cell(unsigned row) { return wram::rom16(0xCC4564u + 2u * row); }
inline uint8_t choice_tile(unsigned row, uint8_t picture) { return wram::rom8(0xCC4568u + 8u * row + picture); }
inline uint8_t countdown_tile(uint16_t index) { return wram::rom8(0xCC4455u + index); }
// The address of the buttons newly pressed on the pad of player n (CC:7725, 3 bytes each).
inline uint32_t pad_pressed_address(unsigned player) { return wram::rom24(0xCC7725u + 3u * player); }
}  // namespace rom

namespace menu {
namespace {

using core::Vram;

// The screens' own state (WRAM, bank $7F).
constexpr uint32_t kFrameCounter = 0x7F4006;   // counts the frames of a screen: the pictures animate by it
constexpr uint32_t kWinner = 0x7E5C3E;         // the player that won the last battle: the results show its colour
constexpr uint32_t kAnyPressed = 0x7F402E;     // the buttons newly pressed on any pad this frame
constexpr uint32_t kWinnersPressed = 0x7F402C; // ... and on the winner's pad
constexpr uint32_t kPadStates = 0x7F4030;      // a pad's three words, 6 bytes a pad
constexpr uint32_t kPadStateSize = 6;
constexpr uint32_t kPadPrevious = 0, kPadPressed = 2, kPadCurrent = 4;

// The pad words the game reads every frame (core::Pads): the buttons and what is plugged in.
constexpr uint32_t kButtons = 0xC3, kPlugged = 0xCD;
constexpr uint8_t kPluggedMask = 0x1F, kStandardPad = 0x01;

// Direct page words the unconverted screens hand their arguments in.
constexpr uint32_t kHighestPointers = 0x6D, kValuePointers = 0x73, kDrawOffset = 0x46;
constexpr uint32_t kListPointer = 0x70;

// ---- the pointer ----

constexpr unsigned kFramesPerAnimation = 3;    // the pointer's picture changes every 8 frames
constexpr uint8_t kRestingPicture = 4;
constexpr uint8_t kPictureMask = 3;

uint8_t pointer_picture(bool selected) {
    return selected ? uint8_t((wram::u16(kFrameCounter) >> kFramesPerAnimation) & kPictureMask) : kRestingPicture;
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
constexpr uint8_t kCellBank = 0xCC;

// ---- the continue screen ----

constexpr uint16_t kCountdownVram = 0x40C7;
constexpr unsigned kCountdownTiles = 2;
constexpr uint16_t kCountdownMask = 0x0FC0;    // of the frames left: the seconds ...
constexpr unsigned kCountdownShift = 5;        // ... as the table's pair of tiles

// ---- the option screens' set-ups (CC:79CB, 79FE, 7A31, 7982) ----

struct Setup {
    OptionPictures::Where where;
    OptionPictures::Rows rows;
    uint16_t offset;
};
constexpr uint32_t kFirstHighest = 0xCC682A, kFirstValues = 0xCC681E;
constexpr uint32_t kThirdHighest = 0xCC684C, kThirdValues = 0xCC6840;
constexpr Setup kFirst = {OptionPictures::Where::Plain, {kFirstHighest, kFirstValues}, 0x0010};
constexpr Setup kSecond = {OptionPictures::Where::Shifted, {kFirstHighest, kFirstValues}, 0x0600};
constexpr Setup kThird = {OptionPictures::Where::Plain, {kThirdHighest, kThirdValues}, 0x0400};
// The cursors of the three lists: the words they are kept in, and how far each column is moved.
constexpr unsigned kLists = 3;
constexpr uint32_t kListCursors[kLists] = {0x1CC7, 0x1CC9, 0x1CCB};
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
uint16_t table_word(uint32_t table, uint8_t tile) { return PeekLong16(table + 2u * tile); }

// Bytes read one after the other from a 24-bit address that wraps inside its bank, as the original's
// 16-bit pointer does.
class Stream {
public:
    explicit Stream(uint32_t at) : bank_(uint8_t(at >> 16)), offset_(uint16_t(at)) {}
    uint8_t u8() { return PeekLong8(address(offset_++)); }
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
        Vram::seek(at);
        for (unsigned column = 0; column < columns; column++) {
            const uint16_t word = take(source.u8());
            Vram::write_word(uint8_t(word), uint8_t(word >> 8));
        }
        at = uint16_t(at + kMapWidth);
    }
}

}  // namespace

// ---- the pointers ----

void PointerColumn::draw(Where where, uint16_t offset, uint16_t selected) {
    Vram::set_word_increment();
    for (unsigned row = 0; row < kRows; row++) {
        const uint16_t cell = where == Where::Menu ? rom::menu_pointer_cell(row) : rom::list_pointer_cell(row);
        Vram::seek(uint16_t(cell + offset));
        const uint8_t picture = pointer_picture(row == selected);
        Vram::write_word(tile_word(rom::pointer_tile(picture, 0)));
        Vram::write_word(tile_word(rom::pointer_tile(picture, 1)));
    }
}

void CountColumn::draw(uint16_t offset, uint16_t count) {
    Vram::seek(uint16_t(kCountVram + offset));
    Vram::set_word_increment();
    Vram::write_word(tile_word(rom::count_tile(uint8_t(count & kCountMask))));
    const uint16_t pair = (wram::u16(kFrameCounter) >> kArrowPeriod) & kArrowPairMask;
    for (unsigned arrow = 0; arrow < kCountArrows; arrow++) {
        Vram::seek(uint16_t(rom::count_arrow_cell(arrow) + offset));
        Vram::write_word(tile_word(rom::count_arrow_tile((pair + arrow) & kArrowTileMask)));
    }
}

void ChoiceColumn::draw(uint16_t selected) {
    Vram::set_word_increment();
    for (unsigned row = 0; row < kRows; row++) {
        Vram::seek(rom::choice_cell(row));
        const uint8_t picture = pointer_picture(row == selected);
        Vram::write_word(rom::scene_tile(rom::choice_tile(row, picture)));
    }
}

uint16_t draw_countdown(uint16_t frames_left) {
    Vram::set_word_increment();
    Vram::seek(kCountdownVram);
    const uint16_t pair = uint16_t((frames_left & kCountdownMask) >> kCountdownShift);
    uint16_t tile = 0;
    for (unsigned digit = 0; digit < kCountdownTiles; digit++) {
        tile = rom::scene_tile(rom::countdown_tile(uint16_t(pair + digit)));
        Vram::write_word(tile);
    }
    return tile;
}

// ---- the option rows ----

void OptionPictures::draw(Where where, const Rows &rows, uint16_t offset) {
    Vram::set_word_increment();
    for (unsigned row = 0; row < kRows; row++) {
        const uint16_t cell = where == Where::Plain ? rom::option_cell(row) : rom::option_cell_shifted(row);
        Vram::seek(uint16_t(cell + offset));
        const uint32_t value_at = PeekLong24(rows.value_pointers + 3 * row);
        const uint16_t value = PeekLong16(value_at);
        // The row's table: its highest value (a byte), then the tiles of every value.
        const uint32_t picture = PeekLong24(rows.highest_pointers + 3 * row) + 1 + uint32_t(kRowTiles) * value;
        for (unsigned tile = 0; tile < kRowTiles; tile++)
            Vram::write_word(tile_word(PeekLong8(picture + tile)));
    }
}

namespace {
void draw_setup(const Setup &s) { OptionPictures::draw(s.where, s.rows, s.offset); }
}  // namespace

void OptionPictures::draw_first() { draw_setup(kFirst); }
void OptionPictures::draw_second() { draw_setup(kSecond); }
void OptionPictures::draw_third() { draw_setup(kThird); }

void OptionPictures::draw_pointers() {
    for (unsigned list = 0; list < kLists; list++)
        PointerColumn::draw(PointerColumn::Where::Menu, kListOffsets[list], PeekLong16(kListCursors[list]));
}

// ---- the tile blocks ----

void TileBlocks::draw_plain(const Block &b) {
    Stream tiles(b.tiles);
    draw_rows(tiles, kBlockSide, kBlockSide, b.at, [&](uint8_t tile) { return table_word(b.table, tile); });
}

void TileBlocks::draw_coloured(const Block &b) {
    const uint8_t colour = uint8_t((wram::u8(kWinner) & (kWinnerColours - 1)) + 1);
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

bool TileBlocks::draw_list_plain(uint32_t list) {
    Vram::set_word_increment();
    Stream s(list);
    bool drawn = false;
    const uint32_t table = s.u24();
    for (;;) {
        const uint32_t tiles = s.u24();
        if (!tiles) return drawn;
        draw_plain({tiles, table, s.u16()});
        drawn = true;
    }
}

bool TileBlocks::draw_list_coloured(uint32_t list) {
    Vram::set_word_increment();
    Stream s(list);
    bool drawn = false;
    const uint32_t table = s.u24();
    for (;;) {
        const uint32_t tiles = s.u24();
        if (!tiles) return drawn;
        draw_coloured({tiles, table, s.u16()});
        drawn = true;
    }
}

bool TileBlocks::draw_list_small(uint32_t list) {
    Vram::set_word_increment();
    Stream s(list);
    bool drawn = false;
    for (;;) {
        const uint32_t table = s.u24();
        if (!table) return drawn;
        const uint32_t tiles = s.u24();
        draw_small({tiles, table, s.u16()});
        drawn = true;
    }
}

// ---- the tasks' positions ----

namespace {
constexpr uint32_t kTasks = 0x7F0000;
constexpr uint32_t kXFixed = 0x10, kYFixed = 0x13;    // 3 bytes: the fraction, then the whole pixels
constexpr uint32_t kTaskMirror = 0x1F;
constexpr uint32_t kScratchWord = 0x40;                   // the routines leave their word here; later tasks read it
constexpr uint8_t kMirrored = 0x80;

// A fixed-point number of 3 bytes plus a signed 16-bit speed (as fixed point of 2 bytes): the sum of the
// low two bytes carries into (or borrows from) the top byte.
TaskPosition::Moved add_fixed(uint32_t at, uint16_t speed) {
    const uint16_t low = wram::u16(at);
    const uint32_t sum = uint32_t(low) + speed;
    const uint16_t result = uint16_t(sum);
    const bool carry = sum > 0xFFFF;
    const bool negative = speed & 0x8000;
    wram::u16(at) = result;
    TaskPosition::Moved moved{result, carry, (~(low ^ speed) & (low ^ result) & 0x8000) != 0, carry != negative, 0};
    if (moved.carried) {
        moved.top = uint8_t(wram::u8(at + 2) + (negative ? -1 : 1));
        wram::u8(at + 2) = moved.top;
    }
    return moved;
}
}  // namespace

TaskPosition::Moved TaskPosition::move_x(uint16_t speed) const { wram::u16(kScratchWord) = speed; return add_fixed(kTasks + task_ + kXFixed, speed); }
TaskPosition::Moved TaskPosition::move_y(uint16_t speed) const { wram::u16(kScratchWord) = speed; return add_fixed(kTasks + task_ + kYFixed, speed); }
bool TaskPosition::mirrored() const { return wram::u8(kTasks + task_ + kTaskMirror) & kMirrored; }
TaskPosition::Moved TaskPosition::move_x_mirrored(uint16_t speed) const { return move_x(mirrored() ? uint16_t(-speed) : speed); }

// ---- the pads ----

void Pads::update() {
    uint16_t any_pressed = 0;
    for (unsigned pad = 0; pad < kPads; pad++) {
        const uint32_t state = kPadStates + kPadStateSize * pad;
        const bool standard = (wram::u8(kPlugged + pad) & kPluggedMask) == kStandardPad;
        const uint16_t current = standard ? uint16_t(wram::u16(kButtons + 2 * pad)) : uint16_t(0);
        const uint16_t pressed = uint16_t((current ^ wram::u16(state + kPadPrevious)) & current);
        wram::u16(state + kPadCurrent) = current;
        wram::u16(state + kPadPressed) = pressed;
        wram::u16(state + kPadPrevious) = current;
        any_pressed |= pressed;
    }
    wram::u16(kAnyPressed) = any_pressed;
    const uint16_t winner = wram::u16(kWinner) & (kWinnerColours - 1);
    wram::u16(kScratchWord) = winner;   // (left behind in $40: the title menu's cursor row adds it, CC:15EA)
    wram::u16(kWinnersPressed) = PeekLong16(rom::pad_pressed_address(winner));
}

void leave_moved(const TaskPosition::Moved &moved) {
    SetM8(false);   // (rep #$20 at the end)
    SetFlag(FV, moved.overflow);
    SetFlag(FC, moved.carry);
    if (moved.carried) {
        g_cpu->a = uint16_t(moved.sum & 0xFF00) | moved.top;   // (the top byte, loaded as a byte, then stepped)
        SetNZ8(moved.top);
    } else {
        g_cpu->a = moved.sum;
        SetNZ16(moved.sum);
    }
}

void leave_blocks_drawn() {
    SetFlag(FC, 1);   // (the last block's compare)
    SetFlag(FV, 0);   // (and the address sum before it)
}

void leave_rows_drawn(uint16_t rows, bool pictures, bool overflow) {
    g_cpu->a = rows;
    SetNZ16(g_cpu->x);   // (the plx)
    SetFlag(FC, 1);      // (cmp #rows, equal)
    SetFlag(FV, overflow);
    if (pictures) g_cpu->y = uint16_t(3 * (rows - 1) + 1);
}

}  // namespace menu

// ---- hook adapters: the code generated from the ROM calls these and loads its own registers next ----
//
// The routines leave the data bank and X as they find them, and the registers they compute (A, Y and the
// flags) exactly as the original does: the generated tasks that end on one of these calls return them.

namespace {

using menu::OptionPictures;
using menu::TileBlocks;

void finish(bool bytes, DeadOwner scratch) {
    dead_scratch_poison(scratch);
    SetM8(bytes);
    Ret_RTL();
}

// The set-ups leave in the direct page the words they handed the draw, for the screen's next steps.
void leave_setup(uint32_t highest, uint32_t values, uint32_t cursor, uint16_t offset) {
    wram::u16(menu::kHighestPointers) = uint16_t(highest);
    wram::u8(menu::kHighestPointers + 2) = uint8_t(highest >> 16);
    wram::u16(menu::kListPointer) = uint16_t(cursor);
    wram::u8(menu::kListPointer + 2) = 0;
    wram::u16(menu::kValuePointers) = uint16_t(values);
    wram::u8(menu::kValuePointers + 2) = uint8_t(values >> 16);
    wram::u16(menu::kDrawOffset) = offset;
}

}  // namespace

extern "C" void Menu_OptionFirst(void) {                                                    // CC:79CB
    leave_setup(menu::kFirstHighest, menu::kFirstValues, menu::kListCursors[1], menu::kFirst.offset);
    OptionPictures::draw_first();
    menu::leave_rows_drawn(menu::OptionPictures::kRows, true);
    finish(false, DEAD_MENU_DRAW);
}
extern "C" void Menu_OptionSecond(void) {                                                   // CC:79FE
    leave_setup(menu::kFirstHighest, menu::kFirstValues, menu::kListCursors[1], menu::kSecond.offset);
    OptionPictures::draw_second();
    menu::leave_rows_drawn(menu::OptionPictures::kRows, true);
    finish(false, DEAD_MENU_DRAW);
}
extern "C" void Menu_OptionThird(void) {                                                    // CC:7A31
    leave_setup(menu::kThirdHighest, menu::kThirdValues, menu::kListCursors[2], menu::kThird.offset);
    OptionPictures::draw_third();
    menu::leave_rows_drawn(menu::OptionPictures::kRows, true);
    finish(false, DEAD_MENU_DRAW);
}
extern "C" void Menu_OptionPointers(void) {                                                 // CC:7982
    OptionPictures::draw_pointers();
    menu::leave_rows_drawn(menu::PointerColumn::kRows);
    // (the last list's cursor and offset stay in the direct page)
    wram::u16(menu::kListPointer) = uint16_t(menu::kListCursors[menu::kLists - 1]);
    wram::u8(menu::kListPointer + 2) = 0;
    wram::u16(menu::kDrawOffset) = menu::kListOffsets[menu::kLists - 1];
    finish(false, DEAD_MENU_DRAW);
}
extern "C" void Menu_Pads(void) {                                                           // CC:75EB
    menu::Pads::update();
    // (the registers the winner's pad lookup leaves: its pointer table index, the pad word, the sum's flags)
    const uint16_t winner = wram::u16(menu::kWinner) & (menu::kWinnerColours - 1);
    g_cpu->y = uint16_t(3 * winner + 1);
    g_cpu->a = wram::u16(menu::kWinnersPressed);
    SetNZ16(g_cpu->a);
    SetFlag(FC, 0);
    SetFlag(FV, 0);
    // ($40 keeps the winner's colour: the title menu's cursor row reads it later, CC:15EA)
    dead_scratch_poison(DEAD_MENU_PADS);
    SetM8(false);
    Ret_RTL();
}
extern "C" void Menu_ListPlain(void) {                                                      // CC:7A64
    if (TileBlocks::draw_list_plain(wram::ptr24(menu::kListPointer))) menu::leave_blocks_drawn();
    dead_scratch_poison(DEAD_MENU_LISTS);
    finish(false, DEAD_MENU_DRAW);
}
extern "C" void Menu_ListSmall(void) {                                                      // CC:7B8B
    if (TileBlocks::draw_list_small(wram::ptr24(menu::kListPointer))) menu::leave_blocks_drawn();
    dead_scratch_poison(DEAD_MENU_LISTS);
    finish(false, DEAD_MENU_DRAW);
}

// The speed of the tasks' movement comes in $40 (the scene sets it before every step).
namespace {
void finish_movement() {
    SetM8(false);
    Ret_RTL();
}
}  // namespace
extern "C" void Menu_MoveX(void) { menu::leave_moved(menu::TaskPosition(g_cpu->x).move_x(wram::u16(menu::kScratchWord))); finish_movement(); }   // CC:7E88
extern "C" void Menu_MoveY(void) { menu::leave_moved(menu::TaskPosition(g_cpu->x).move_y(wram::u16(menu::kScratchWord))); finish_movement(); }   // CC:7ED3
extern "C" void Menu_MoveXMirrored(void) {                                                                              // CC:7E75
    const menu::TaskPosition task(g_cpu->x);
    const uint16_t speed = wram::u16(menu::kScratchWord);
    menu::leave_moved(task.move_x_mirrored(speed));
    finish_movement();
}
