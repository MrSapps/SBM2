// The widgets the menu and scene screens share (docs/restructure-plan.md): the pointers and
// counts they draw beside their rows, the blocks of tiles that make up a picture, and the pads they read.
//
// Everything here draws straight into tile memory (core::Vram), the way the
// screens do while they are being built or between frames. The screens (*_screen.cpp) call the classes;
// the adapters at the bottom are for the table of the screens' routines.
#pragma once
#include <cstdint>

namespace menu {

// The four pointers a menu draws beside its rows (a row's cell is two tiles side by side). The row
// the cursor stands on shows the pointer animated, one picture in four every 8 frames; the others
// show it at rest.
class PointerColumn {
public:
    static constexpr unsigned kRows = 4;
    // Where the rows are: the menu (the option screens) or the list (the screens
    // that scroll a list).
    enum class Where { Menu, List };

    // `offset` moves the whole column (the screen keeps it in 0x46), `selected` is
    // the row the cursor is on.
    static void draw(Where where, uint16_t offset, uint16_t selected);
};

// The count screen's column: the count as one picture, and two arrows beside it that
// animate. `offset` as above, `count` is the number shown (its low four bits pick the picture).
class CountColumn {
public:
    static constexpr unsigned kArrows = 2;
    static void draw(uint16_t offset, uint16_t count);
};

// The option screens' four rows: each shows its value as a picture of three tiles. A
// row has a table that starts with its highest value, then the three tiles of every value from 0 up.
class OptionPictures {
public:
    static constexpr unsigned kRows = 4;
    // Which of the two screens' cell tables.
    enum class Where { Plain, Shifted };
    struct Rows {
        uint32_t pictures[kRows];    // a row's table
        uint16_t *values[kRows];     // ... and where its value is

        uint16_t &value(unsigned row) const { return *values[row]; }
        uint8_t highest(unsigned row) const;
    };
    // Who plays, and what is played for.
    static Rows players(), rules();

    static void draw(Where where, const Rows &rows, uint16_t offset);
    // The pictures of the first screen's two lists (the second one's shifted
    // down) and of the third's.
    static void draw_first(), draw_second(), draw_third();
    // The pointer columns of the three lists, each beside its pictures.
    static void draw_pointers();
};

// The continue screen's two choices (continue / end): the one the cursor is on has its pointer
// animated.
class ChoiceColumn {
public:
    static constexpr unsigned kRows = 2;
    static void draw(uint16_t selected);
};

// The continue screen's countdown: two digit tiles, picked by the count of frames left.
void draw_countdown(uint16_t frames_left);

// The blocks of tiles a picture is built from. A block's tile numbers are bytes, each picking a word of a
// table the picture comes with; the rows of a block are written to the map at the tile memory word `at`, 32 words
// apart.
class TileBlocks {
public:
    // A source: 24-bit address in the data (or the work area) of the tile bytes, and the table they pick from.
    struct Block {
        uint32_t tiles;         // 256 bytes (16 by 16) or 8 rows of 8 in rows of 16 bytes
        uint32_t table;         // words
        uint16_t at;
    };

    // 16 by 16 tiles as the table has them.
    static void draw_plain(const Block &b);
    // 16 by 16 tiles; those in the second palette take the winner's colour (palette 1 + winner).
    static void draw_coloured(const Block &b);
    // 8 by 8 tiles (the source has 16 to a row), the priority bit cleared.
    static void draw_small(const Block &b);

    // The lists: (a table, then {source, tile memory word} until a zero source: drawn plain /
    // coloured), ({table, source, tile memory word} until a zero table: small blocks). `list` is the
    // 24-bit address of the list; the first routine's block table is the list's first three bytes.
    static void draw_list_plain(uint32_t list);
    static void draw_list_coloured(uint32_t list);
    static void draw_list_small(uint32_t list);
};

// The pads of the menus (five, as the game reads them in core::Pads): a pad that is plugged in
// as a standard one has its buttons as the current word, else 0; a button newly pressed is one that is
// down and was not on the last frame.
class Pads {
public:
    static constexpr unsigned kPads = 5;
    static void update();
};

}  // namespace menu
