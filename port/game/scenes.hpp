// The scenes (title, menus, password, battle setup; the CC bank) as classes over their WRAM state
// (docs/restructure-plan.md). First slice: the menu cursor and the battle character picker.
#pragma once
#include <cstdint>

namespace scenes {

// The pad words ($7F402E: buttons newly pressed this frame, $7F4034: held), high byte of the
// SNES joypad register: B Y Select Start Up Down Left Right.
enum class Pad : uint16_t {
    B = 0x8000,
    Start = 0x1000,
    A = 0x0080,
    Right = 0x0100,
    Left = 0x0200,
    Down = 0x0400,
    Up = 0x0800,
};
constexpr uint16_t operator|(Pad a, Pad b) { return uint16_t(a) | uint16_t(b); }

// The auto-repeat of the menus (the head the CC bank's cursor routines share): a new press acts at
// once and sets the timer to `first`; a held button acts again when the timer has run out and sets
// it to `next`.
class RepeatingPad {
public:
    struct Timing {
        uint32_t timer;     // WRAM word counting the frames down
        uint16_t first;
        uint16_t next;
    };
    enum class Poll {
        Waiting,    // nothing new pressed, the timer is still running (value = frames left)
        Idle,       // nothing new pressed and nothing held on this axis (value = the held buttons)
        Lower,      // act towards lower values
        Higher,     // act towards higher values
    };
    struct Result {
        Poll poll;
        uint16_t value;
    };
    explicit RepeatingPad(Timing t) : timing_(t) {}

    // `both`: the two direction buttons of the axis, `lower`: the one that means lower values.
    Result poll(uint16_t both, uint16_t lower) const;

private:
    Timing timing_;
};

// A one-dimensional menu cursor (CC:15F5 vertical, CC:1B5A password digits). The cursor value
// lives in WRAM at an address the scene hands over; the limits and the auto-repeat timer are the
// scenes' shared words. Moving the cursor is separate from redrawing it and playing the sound.
class MenuCursor {
public:
    enum class Axis { Vertical, Horizontal };

    // What a step did.
    struct Step {
        enum class Kind {
            Repeating,    // nothing new pressed; the repeat delay is still running
            Idle,         // nothing new pressed, nothing held on this axis
            AtLimit,      // pressed, but the cursor already stands on the end
            Moved,        // the cursor moved one item
        } kind;
        uint16_t value;   // Repeating: the delay left; Idle: the held buttons; AtLimit/Moved: the cursor
    };

    // `cursor` = 24-bit address of the cursor word.
    explicit MenuCursor(uint32_t cursor) : cursor_(cursor) {}

    // One frame of input on `axis`: a new press moves at once and starts the long repeat delay, a
    // held button repeats after it with the short one. Up and Left move to lower values.
    Step step(Axis axis) const;

private:
    uint32_t cursor_;
};

// The option menus (CC:6563, CC:66E0, CC:689B): left/right steps the value of the row the cursor
// ([$70]) stands on. Per row the scene lists the address of its highest value (table in [$6D]) and
// of the value itself (table in [$73]), 3-byte pointers each. A value counts up to its highest and
// wraps; some rows (Rule::FloorFromFlag) wrap to 1 instead of 0, unless the row's flag (table
// CC:680A, bits 0-4 equal to 1) says 0 is a valid choice.
class OptionRows {
public:
    enum class Rule { Wrap, FloorFromFlag };
    struct Outcome {
        RepeatingPad::Result input;
        bool changed;            // a value changed (the scene redraws and plays the move sound)
    };
    OptionRows(uint32_t cursor, uint32_t highest_table, uint32_t value_table, Rule rule)
        : cursor_(cursor), highest_(highest_table), values_(value_table), rule_(rule) {}
    Outcome step() const;

private:
    uint32_t cursor_, highest_, values_;
    Rule rule_;
};

// CC:223A  The battle setup's character picker: the four players' choices ($1CB7, 2 bytes each,
// values 0-14). Steps the choice at `choice` to the next value no other player holds (itself
// counts once), wrapping 14 -> 0. Returns how many of the four equal the new value.
unsigned step_choice_to_unused(uint32_t choice);

// The password screen (CC:1926 and CC:1BD7): four digits are entered, the game looks them up in its
// eleven stored codes (4 bytes each at CC:0000).
class PasswordScreen {
public:
    static constexpr unsigned kDigits = 4;
    static constexpr unsigned kStoredCodes = 11;

    // CC:1926's search. `entry` is the code that matched (kStoredCodes: none) and `last_byte` the
    // offset into the code table of the last byte compared.
    struct Lookup {
        bool found;
        unsigned entry;
        unsigned last_byte;
    };
    static Lookup look_up();
    static void clear_entry();                       // the digits and the copy kept for coming back

    // CC:1ABA: draws the four digits of a row; `vram` and `tiles` are the row's VRAM word table and
    // its digit-to-tile table (CC:1B2A/1B3A, CC:1B32/1B4A). Returns the last digit drawn.
    static unsigned draw_row(uint32_t vram, uint32_t tiles);
    static unsigned draw_digits();                   // CC:1AA0: the entry row
    // The digit one step up (9 wraps to 0) or down (0 wraps to 9).
    static uint16_t digit_up(uint16_t digit) { return digit >= 9 ? 0 : uint16_t(digit + 1); }
    static uint16_t digit_down(uint16_t digit) { return digit == 0 ? 9 : uint16_t(digit - 1); }
    // CC:1BD7: the four cursor tiles, `selected` animated. Returns the tile word written last.
    static uint16_t draw_cursor(unsigned selected);
};

}  // namespace scenes

// Hook adapters.
extern "C" {
void Scenes_MenuCursorStep(void);       // CC:15F5, cursor pointer in [$70]
void Scenes_PasswordCursorStep(void);   // CC:1B5A
void Scenes_CursorStepUnique(void);     // CC:223A, choice pointer in [$6D]
void Scenes_PasswordDigitStep(void);    // CC:19E0, up/down on the digit under the cursor
void Scenes_PasswordRedrawMove(void);   // CC:1A9C, the move sound and the digits again
void Scenes_DrawPasswordDigits(void);   // CC:1AA0, the entry row
void Scenes_DrawDigitRow(void);         // CC:1ABA, a row through the tables in [$76] and [$7C]
void Scenes_ListCursorStepHorizontal(void);  // CC:4471
void Scenes_ListCursorStepVertical(void);    // CC:6BAE
void Scenes_OptionRowStep(void);             // CC:6563
void Scenes_OptionRowStepFloor(void);        // CC:66E0
void Scenes_OptionRowStepFloorB(void);       // CC:689B
void Scenes_RecordCountStep(void);           // CC:61AA
void Scenes_PointerCursorStep(void);         // CC:6A8A
void Scenes_OptionsTask(void);               // CC:1F52
void Scenes_CheckPassword(void);
void Scenes_StageSelectOpen(void), Scenes_StageSelectChoose(void), Scenes_StageSelectConfirm(void);
void Scenes_StageSelectFlash(void), Scenes_StageSelectLeave(void), Scenes_StageSelectArrowsAppear(void);
void Scenes_StageSelectArrows(void), Scenes_DrawAnimFrame(void), Scenes_Return(void);
void Scenes_ArrowAStart(void), Scenes_ArrowAShown(void), Scenes_ArrowBStart(void), Scenes_ArrowBShown(void);        // CC:1926, the result goes to $7F0030 + X
void Scenes_DrawPasswordCursor(void);   // CC:1BD7, selected digit in the word [$70] points at
}
