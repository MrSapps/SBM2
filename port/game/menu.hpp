// The widgets the menu and scene screens of the CC bank share (docs/restructure-plan.md): the pointers and
// counts they draw beside their rows, the blocks of tiles that make up a picture, and the pads they read.
//
// Everything here draws straight into video memory through the VRAM port (core::Vram), the way the
// screens do while they are being built or between frames. The screens (scenes.cpp) call the classes;
// the adapters at the bottom are for the screens that are not converted yet.
//
// Replaces CC:6B07 and 6C2B (the pointers), 6CC2 (the count's arrows), 661F and 69C1 (the option
// rows) with 79CB, 79FE, 7A31 and 7982 (their set-ups), CC:44EE (the continue screen's choice), 43E2
// (its countdown), CC:75EB (the pads), CC:7A9E, 7B24 and 7BC3 (the tile blocks) with CC:7A64, 7AEA and
// 7B8B (their lists), and CC:7E75, 7E88, 7ED3 (a task's movement).
#pragma once
#include <cstdint>

namespace menu {

// The four pointers a menu draws beside its rows (a row's cell is two tiles side by side). The row
// the cursor stands on shows the pointer animated, one picture in four every 8 frames; the others
// show it at rest.
class PointerColumn {
public:
    static constexpr unsigned kRows = 4;
    // Where the rows are: the menu of CC:6B07 (the option screens) or the list of CC:6C2B (the screens
    // that scroll a list).
    enum class Where { Menu, List };

    // CC:6B07 / CC:6C2B  `offset` moves the whole column (the screen keeps it in $46), `selected` is
    // the row the cursor is on.
    static void draw(Where where, uint16_t offset, uint16_t selected);
};

// CC:6CC2  The count screen's column: the count as one picture, and two arrows beside it that
// animate. `offset` as above, `count` is the number shown (its low four bits pick the picture).
class CountColumn {
public:
    static constexpr unsigned kArrows = 2;
    static void draw(uint16_t offset, uint16_t count);
};

// CC:661F / CC:69C1  The option screens' four rows: each shows its value as a picture of three tiles. A
// row has a table that starts with its highest value, then the three tiles of every value from 0 up.
class OptionPictures {
public:
    static constexpr unsigned kRows = 4;
    // Which of the two screens' cell tables.
    enum class Where { Plain, Shifted };
    struct Rows {
        uint32_t highest_pointers;   // 3 bytes a row: the pointer to the row's table
        uint32_t value_pointers;     // 3 bytes a row: the pointer to the word holding its value
    };

    static void draw(Where where, const Rows &rows, uint16_t offset);
    // CC:79CB / 79FE / 7A31  The pictures of the first screen's two lists (the second one's shifted
    // down) and of the third's.
    static void draw_first(), draw_second(), draw_third();
    // CC:7982  The pointer columns of the three lists, each beside its pictures.
    static void draw_pointers();
};

// CC:44EE  The continue screen's two choices (continue / end): the one the cursor is on has its pointer
// animated.
class ChoiceColumn {
public:
    static constexpr unsigned kRows = 2;
    static void draw(uint16_t selected);
};

// CC:43E2  The continue screen's countdown: two digit tiles, picked by the count of frames left.
// Returns the last tile drawn.
uint16_t draw_countdown(uint16_t frames_left);

// The blocks of tiles a picture is built from. A block's tile numbers are bytes, each picking a word of a
// table the picture comes with; the rows of a block are written to the map at the VRAM word `at`, 32 words
// apart.
class TileBlocks {
public:
    // A source: 24-bit address in the ROM (or WRAM) of the tile bytes, and the table they pick from.
    struct Block {
        uint32_t tiles;         // 256 bytes (16 by 16) or 8 rows of 8 in rows of 16 bytes
        uint32_t table;         // words
        uint16_t at;
    };

    // CC:7A9E  16 by 16 tiles as the table has them.
    static void draw_plain(const Block &b);
    // CC:7B24  16 by 16 tiles; those in the second palette take the winner's colour (palette 1 + winner).
    static void draw_coloured(const Block &b);
    // CC:7BC3  8 by 8 tiles (the source has 16 to a row), the priority bit cleared.
    static void draw_small(const Block &b);

    // The lists: CC:7A64 / 7AEA (a table, then {source, VRAM word} until a zero source: drawn plain /
    // coloured), CC:7B8B ({table, source, VRAM word} until a zero table: small blocks). `list` is the
    // 24-bit address of the list; the first routine's block table is the list's first three bytes.
    static bool draw_list_plain(uint32_t list);
    static bool draw_list_coloured(uint32_t list);
    static bool draw_list_small(uint32_t list);
};

// CC:75EB  The pads of the menus (five, as the game reads them in core::Pads): a pad that is plugged in
// as a standard one has its buttons as the current word, else 0; a button newly pressed is one that is
// down and was not on the last frame.
class Pads {
public:
    static constexpr unsigned kPads = 5;
    static void update();
};

// Where a scene task is on the screen: its x and y are fixed-point numbers (a fraction byte, then the whole
// pixels as a word) in the task's record at $7F0000 + the task. The tasks move by a speed with the same
// fixed point (a signed word: fraction byte, whole pixel byte).
class TaskPosition {
public:
    // What a move came to: the sum of the two low bytes (the fraction and the low whole byte) with its carry
    // and overflow, and the whole pixels' top byte when the move carried into it.
    struct Moved {
        uint16_t sum;
        bool carry, overflow;
        bool carried;
        uint8_t top;
    };
    explicit TaskPosition(uint16_t task) : task_(task) {}
    Moved move_x(uint16_t speed) const;               // CC:7E88
    Moved move_y(uint16_t speed) const;               // CC:7ED3
    // CC:7E75  A task that is mirrored (bit 7 of its +$1F) moves the other way along x.
    Moved move_x_mirrored(uint16_t speed) const;
    bool mirrored() const;

private:
    uint16_t task_;
};

// The registers a move leaves for the code that called it (the sum, its flags, the carried byte).
void leave_moved(const TaskPosition::Moved &moved);

// What a draw of rows leaves in the registers (the calling code may still read them): the row count in A,
// the carry set by its last compare, the flags of the X it pulled back, and V from its last address sum.
// The option pictures also leave Y at the last row's third pointer byte.
void leave_rows_drawn(uint16_t rows, bool pictures = false, bool overflow = false);
// The same after the lists of blocks (when at least one was drawn).
void leave_blocks_drawn();

}  // namespace menu

// Hook adapters for the screens that are not converted yet (the code generated from the ROM calls them).
extern "C" {
void Menu_OptionFirst(void);          // CC:79CB  (the draws' tables and offset are set as the original sets them)
void Menu_OptionSecond(void);         // CC:79FE
void Menu_OptionThird(void);          // CC:7A31
void Menu_OptionPointers(void);       // CC:7982
void Menu_Pads(void);                 // CC:75EB
void Menu_ListPlain(void);            // CC:7A64  (list in [$70])
void Menu_ListSmall(void);            // CC:7B8B
void Menu_MoveX(void);                // CC:7E88  (the task in X, the speed in $40)
void Menu_MoveY(void);                // CC:7ED3
void Menu_MoveXMirrored(void);        // CC:7E75
}
