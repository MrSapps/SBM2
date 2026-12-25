// How the menus of the scenes are worked: held buttons that repeat, the row the cursor is on, the values of the
// rows, the players' characters.
//
// Replaces CC:15F5, 1B5A, 6A8A, 6BAE, 4471 (the cursors), CC:6563, 66E0, 689B (the rows' values), CC:223A.
#pragma once
#include <cstdint>

#include "menu.hpp"

namespace scenes {

// Buttons, as the pads' words have them.
enum class Pad : uint16_t {
    B = 0x8000,
    Select = 0x2000,
    Start = 0x1000,
    A = 0x0080,
    Right = 0x0100,
    Left = 0x0200,
    Down = 0x0400,
    Up = 0x0800,
};
constexpr uint16_t operator|(Pad a, Pad b) { return uint16_t(a) | uint16_t(b); }

// Any pad has just pressed it.
bool pressed(Pad button);

// A press acts at once; a button that is held acts again after `first` frames and then every `next`.
class RepeatingPad {
public:
    struct Timing {
        uint32_t timer;     // the word that counts the frames
        uint16_t first;
        uint16_t next;
    };
    enum class Poll { Waiting, Idle, Lower, Higher };
    struct Result {
        Poll poll;
        uint16_t value;     // Waiting: the frames left; else the buttons
    };
    explicit RepeatingPad(Timing t) : timing_(t) {}

    // `both` are the two buttons of an axis, `lower` the one towards lower values.
    Result poll(uint16_t both, uint16_t lower) const;
    // Of the menus: with the timer they share.
    static RepeatingPad of_menus();

private:
    Timing timing_;
};

// A row or column the cursor moves along, between two ends that do not wrap.
class MenuCursor {
public:
    enum class Axis { Vertical, Horizontal };
    struct Step {
        enum class Kind { Repeating, Idle, AtLimit, Moved } kind;
        uint16_t value;     // Repeating: the frames left; Idle: the buttons; else the cursor
    };
    explicit MenuCursor(uint32_t cursor) : cursor_(cursor) {}

    // The first and the last place of the screen that opens.
    static void set_limits(uint16_t first, uint16_t last);
    Step step(Axis axis) const;
    // The same with the sound of a move, and `redraw` when it moved and every 8th frame (the pointer is animated).
    void run(Axis axis, void (*redraw)(uint16_t at)) const;
    // Up and down along the rows of a menu, with its column of pointers, `offset` words from its usual place.
    void run_rows(menu::PointerColumn::Where where, uint16_t offset) const;

private:
    uint32_t cursor_;
};

// The values of a menu's rows: left and right change the one of the row the cursor is on. Lists in the ROM have,
// 3 bytes a row, where the highest value and the value itself are.
class OptionRows {
public:
    enum class Rule {
        Wrap,
        PersonNeedsPad,     // 0 is a person: a row whose pad is not plugged in starts at 1
    };
    struct Lists { uint32_t highest, values; };
    OptionRows(uint32_t cursor, Lists lists, Rule rule) : cursor_(cursor), lists_(lists), rule_(rule) {}

    // True when a value changed.
    bool step() const;
    // The same with the sound and the rows drawn again.
    void run(menu::OptionPictures::Where where, uint16_t offset) const;

private:
    uint32_t cursor_;
    Lists lists_;
    Rule rule_;
};

// CC:223A  The next character for the player whose pick is at `pick`: the next one nobody else has.
void pick_next_character(uint32_t pick);

}  // namespace scenes
