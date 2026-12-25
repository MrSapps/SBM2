#include "scenes.hpp"

#include "dead_scratch.h"
#include <initializer_list>

#include "menu.hpp"
#include "rom.hpp"
#include "scene_graphics.hpp"
#include "scene_tasks.hpp"
#include "sound.hpp"
#include "wram.hpp"

extern "C" {
#include "hook.h"
}

// Names of the password-screen routines (bank CC), from the asm:
//   CC:1926 CheckPassword        look up the entered digits, result to $7F0030 + X   (native here)
//   CC:19E0 PasswordDigitStep    up/down changes the digit under the cursor          (native here)
//   CC:1A9C PasswordRedrawMove   move sound, then the redraw below                   (native here)
//   CC:1AA0 DrawPasswordDigits   draws the entry row                                 (native here)
//   CC:1ABA DrawDigitRow         draws a row through the tables in [$76] and [$7C]   (native here)
//   CC:1A90 PasswordDigitCells   table: the digit words at $7F0028..$7F002E
//   CC:1B2A/1B32 digit VRAM words (entry row / saved row), CC:1B3A/1B4A their tile tables
//   CC:1B5A PasswordCursorStep   left/right between digits                           (native, slice 1)
//   CC:1BD7 DrawPasswordCursor   the four cursor tiles, one animated                 (native here)

namespace scenes {
namespace {

// Shared scene state (WRAM; the names are the scene code's own).
constexpr uint32_t kPadNew = 0x7F402E;         // buttons newly pressed this frame
constexpr uint32_t kPadHeld = 0x7F4034;
constexpr uint32_t kRepeatDelay = 0x7F404E;    // frames until a held direction repeats
constexpr uint32_t kCursorFirst = 0x7F4020;    // the lowest value the cursor may take
constexpr uint32_t kCursorLast = 0x7F401E;     // the highest
constexpr uint32_t kFrame = 0x7F4006;          // frame counter (the password cursor animates every 8th)
constexpr uint16_t kFirstRepeat = 0x24;        // frames before the first repeat after a press
constexpr uint16_t kNextRepeat = 0x20;         // and between repeats
constexpr uint16_t kAnimationPeriodMask = 7;

constexpr uint32_t kCharacterChoices = 0x1CB7; // the four players' picks in the battle setup
constexpr unsigned kPlayers = 4;
constexpr uint16_t kCharacters = 15;

// The password screen.
constexpr uint32_t kDigitRepeatTimer = 0x7F0024;    // the digit spinner's own repeat timer
constexpr uint16_t kDigitRepeatNext = 8;
constexpr uint32_t kEntryRowVram = 0xCC1B2A, kEntryRowTiles = 0xCC1B3A;
constexpr unsigned kDigitBase = 10;                 // digits 0-9
constexpr uint32_t kRowFlagTable = 0xCC680A;        // per row (4): pointer to its flag word
constexpr uint16_t kRowFlagMask = 0x1F;
constexpr uint32_t kPasswordCodes = 0xCC0000;       // 11 stored codes, 4 bytes each
constexpr uint32_t kDigitWords = 0x7F0028;          // the entered digits, one per word
constexpr uint32_t kSavedDigits = 0x001C60;         // the same digits as the scene saves them (4 words)
constexpr uint32_t kPasswordMatch = 0x001C6A;       // which stored code matched
constexpr uint32_t kCursorSlotVram = 0xCC1C43;      // VRAM word address of each of the four cursor tiles
constexpr uint32_t kCursorFrameTile = 0xCC1C4B;     // the tile-table index of each cursor frame
constexpr uint32_t kTileWords = 0xC7C89A;           // tile words by index
constexpr uint16_t kCursorFrames = 4;               // animation frames; frame 4 is the unselected look
constexpr uint16_t kCursorFrameShift = 3;           // one frame per 8 game frames
constexpr uint32_t kVramIncrementReg = 0x2115, kVramAddressReg = 0x2116, kVramDataReg = 0x2118;
constexpr uint8_t kVramIncrementOnHighByte = 0x80;

// The scene keeps the address of the word it edits in a 24-bit direct page pointer.
constexpr uint32_t kCursorPointer = 0x70;
constexpr uint32_t kDrawOffset = 0x46;                 // added to the VRAM addresses of a column the screen draws
constexpr uint32_t kChoicePointer = 0x6D;
constexpr uint32_t kValuePointer = 0x73;
constexpr uint32_t kCountWord = 0x1CCD;               // the count CC:61AA steps
constexpr uint16_t kCountDrawOffset = 0x0410;         // where its column is drawn (menu::CountColumn)
constexpr uint16_t kRecordCodeAfterCount = 0x6295;    // where the task record continues (bank CC)
constexpr uint8_t kRecordCodeBank = 0xCC;

}  // namespace

RepeatingPad::Result RepeatingPad::poll(uint16_t both, uint16_t lower) const {
    const uint16_t pressed = wram::u16(kPadNew);
    if (!(pressed & both)) {
        const uint16_t delay = wram::u16(timing_.timer);
        if (delay) {
            wram::u16(timing_.timer) = uint16_t(delay - 1);
            return {Poll::Waiting, uint16_t(delay - 1)};
        }
        const uint16_t held = wram::u16(kPadHeld);
        if (!(held & both)) return {Poll::Idle, held};
        wram::u16(timing_.timer) = timing_.next;
        return {held & lower ? Poll::Lower : Poll::Higher, held};
    }
    wram::u16(timing_.timer) = timing_.first;
    return {pressed & lower ? Poll::Lower : Poll::Higher, pressed};
}

MenuCursor::Step MenuCursor::step(Axis axis) const {
    using Poll = RepeatingPad::Poll;
    const uint16_t lower = uint16_t(axis == Axis::Vertical ? Pad::Up : Pad::Left);
    const uint16_t both = axis == Axis::Vertical ? (Pad::Up | Pad::Down) : (Pad::Left | Pad::Right);
    const RepeatingPad::Result input = RepeatingPad({kRepeatDelay, kFirstRepeat, kNextRepeat}).poll(both, lower);
    if (input.poll == Poll::Waiting) return {Step::Kind::Repeating, input.value};
    if (input.poll == Poll::Idle) return {Step::Kind::Idle, input.value};
    const bool towards_lower = input.poll == Poll::Lower;
    const uint16_t at = PeekLong16(cursor_);
    const uint16_t end = wram::u16(towards_lower ? kCursorFirst : kCursorLast);
    if (at == end) return {Step::Kind::AtLimit, at};
    const uint16_t to = uint16_t(towards_lower ? at - 1 : at + 1);
    WriteLong16(cursor_, to);
    return {Step::Kind::Moved, to};
}

OptionRows::Outcome OptionRows::step() const {
    using Poll = RepeatingPad::Poll;
    const RepeatingPad::Result input =
        RepeatingPad({kRepeatDelay, kFirstRepeat, kNextRepeat}).poll(Pad::Left | Pad::Right, uint16_t(Pad::Left));
    if (input.poll == Poll::Waiting || input.poll == Poll::Idle) return {input, false};

    const uint16_t row = PeekLong16(wram::ptr24(cursor_));
    const uint16_t entry = uint16_t(row * 3);
    const uint16_t highest = PeekLong8(PeekLong24(wram::ptr24(highest_) + entry));
    const uint32_t value_at = PeekLong24(wram::ptr24(values_) + entry);
    const uint16_t value = PeekLong16(value_at);
    // Whether the row may take 0 (read through the flag table, only for rows that have a floor).
    auto zero_allowed = [&]() {
        const uint32_t flag_at = PeekLong24(kRowFlagTable + 3u * (row & 3));
        return (PeekLong16(flag_at) & kRowFlagMask) == 1;
    };
    uint16_t to;
    if (input.poll == Poll::Higher) {
        if (value != highest) to = uint16_t(value + 1);
        else to = rule_ == Rule::FloorFromFlag && !zero_allowed() ? 1 : 0;
    } else if (value == 0) {
        to = highest;
    } else if (rule_ == Rule::FloorFromFlag && value == 1) {
        to = zero_allowed() ? 0 : highest;
    } else {
        to = uint16_t(value - 1);
    }
    WriteLong16(value_at, to);
    return {input, true};
}

unsigned step_choice_to_unused(uint32_t choice) {
    auto next = [](uint16_t v) { return uint16_t(v + 1 >= kCharacters ? 0 : v + 1); };
    WriteLong16(choice, next(PeekLong16(choice)));
    for (;;) {
        // (counted on what the choice reads back as: a word the bus does not store stays as it is)
        const uint16_t value = PeekLong16(choice);
        unsigned holders = 0;
        for (unsigned player = 0; player < kPlayers; player++)
            if (PeekLong16(kCharacterChoices + 2 * player) == value) holders++;
        if (holders < 2) return holders;
        WriteLong16(choice, next(value));
    }
}

PasswordScreen::Lookup PasswordScreen::look_up() {
    Lookup r{false, kStoredCodes, 0};
    for (unsigned entry = 0; entry < kStoredCodes; entry++) {
        unsigned digit = 0;
        for (; digit < kDigits; digit++) {
            unsigned at = entry * kDigits + digit;
            r.last_byte = at;
            if (PeekLong8(kPasswordCodes + at) != wram::u8(kDigitWords + 2 * digit)) break;
        }
        if (digit == kDigits) {
            r.found = true;
            r.entry = entry;
            return r;
        }
    }
    return r;
}

void PasswordScreen::clear_entry() {
    for (unsigned digit = 0; digit < kDigits; digit++) {
        wram::u16(kDigitWords + 2 * digit) = 0;
        wram::u16(kSavedDigits + 2 * digit) = 0;
    }
}

uint16_t PasswordScreen::draw_cursor(unsigned selected) {
    const uint8_t db = g_cpu->db;
    auto reg = [db](uint32_t r, uint8_t v) { WriteLong8(uint32_t(db) << 16 | r, v); };
    reg(kVramIncrementReg, kVramIncrementOnHighByte);
    uint16_t tile = 0;
    for (unsigned slot = 0; slot < 4; slot++) {
        const uint16_t vram = PeekLong16(kCursorSlotVram + 2 * slot);
        reg(kVramAddressReg, uint8_t(vram));
        reg(kVramAddressReg + 1, uint8_t(vram >> 8));
        const unsigned frame = slot == selected ? (wram::u16(kFrame) >> kCursorFrameShift) % kCursorFrames : kCursorFrames;
        tile = PeekLong16(kTileWords + 2u * PeekLong8(kCursorFrameTile + frame));
        reg(kVramDataReg, uint8_t(tile));
        reg(kVramDataReg + 1, uint8_t(tile >> 8));
    }
    return tile;
}

unsigned PasswordScreen::draw_row(uint32_t vram, uint32_t tiles) {
    const uint8_t db = g_cpu->db;
    auto reg = [db](uint32_t r, uint8_t v) { WriteLong8(uint32_t(db) << 16 | r, v); };
    reg(kVramIncrementReg, kVramIncrementOnHighByte);
    unsigned digit = 0;
    for (unsigned slot = 0; slot < kDigits; slot++) {
        const uint16_t at = PeekLong16(vram + 2 * slot);
        reg(kVramAddressReg, uint8_t(at));
        reg(kVramAddressReg + 1, uint8_t(at >> 8));
        digit = wram::u16(kDigitWords + 2 * slot) & 0xF;
        const uint16_t tile = PeekLong16(kTileWords + 2u * PeekLong8(tiles + digit));
        reg(kVramDataReg, uint8_t(tile));
        reg(kVramDataReg + 1, uint8_t(tile >> 8));
    }
    return digit;
}

unsigned PasswordScreen::draw_digits() { return draw_row(kEntryRowVram, kEntryRowTiles); }

}  // namespace scenes

// --- hook adapters ---------------------------------------------------------------------------

namespace scenes {
namespace {

// CC:1BD7 as the routine leaves the registers: A = 4, X kept (N/Z from it), C set.
void draw_password_cursor() {
    Cpu *c = g_cpu;
    SetM8(0);
    const uint16_t last_tile = PasswordScreen::draw_cursor(PeekLong16(wram::ptr24(kCursorPointer)));
    // Left behind as the original does (the last tile word and the slot count): no replay reads them.
    wram::u16(0x40) = last_tile;
    wram::u16(0x42) = 4;
    c->a = 4;
    SetNZ16(c->x);
    SetFlag(FC, 1);
}

// A cursor step as the routines leave the registers: A and N/Z from what the step looked at.
using Redraw = void (*)();
void step_cursor(MenuCursor::Axis axis, Redraw redraw) {
    using Kind = MenuCursor::Step::Kind;
    Cpu *c = g_cpu;
    SetM8(0);
    MenuCursor cursor(wram::ptr24(kCursorPointer));
    const MenuCursor::Step s = cursor.step(axis);
    // A screen with a drawn cursor redraws it every 8th frame while nothing happens.
    auto idle = [&]() {
        uint16_t phase = wram::u16(kFrame) & kAnimationPeriodMask;
        c->a = phase;
        SetNZ16(phase);
        if (phase == 0) redraw();
    };
    c->a = s.value;
    switch (s.kind) {
    case Kind::Repeating:
        SetNZ16(s.value);
        if (redraw) idle();
        break;
    case Kind::Idle:
        SetNZ16(s.value);
        SetFlag(FZ, 1);
        if (redraw) idle();
        break;
    case Kind::AtLimit:
        SetNZ16(0);
        SetFlag(FC, 1);
        break;
    case Kind::Moved:
        if (redraw) redraw();
        sound::send_effect(sound::Effect::MenuMove);
        break;
    }
}
void cursor_step(MenuCursor::Axis axis, Redraw redraw) {
    step_cursor(axis, redraw);
    Ret_RTL();
}

// The row the cursor stands on, and the pointer columns of the screens that draw one (the offset the
// screen keeps in $46 moves the whole column).
uint16_t cursor_row() { return PeekLong16(wram::ptr24(kCursorPointer)); }
void redraw_choice() {                                                                                  // CC:44EE
    menu::ChoiceColumn::draw(cursor_row());
    menu::leave_rows_drawn(menu::ChoiceColumn::kRows);
}
// (V is that of the last row's cell + offset)
bool pointer_sum_overflows(uint16_t cell, uint16_t offset) {
    const uint32_t sum = uint32_t(cell) + offset;
    return (~(cell ^ offset) & (cell ^ sum) & 0x8000) != 0;
}
void redraw_list_pointer() {                                                                            // CC:6C2B
    const uint16_t offset = wram::u16(kDrawOffset);
    menu::PointerColumn::draw(menu::PointerColumn::Where::List, offset, cursor_row());
    menu::leave_rows_drawn(menu::PointerColumn::kRows, false,
                           pointer_sum_overflows(rom::list_pointer_cell(menu::PointerColumn::kRows - 1), offset));
}
void redraw_menu_pointer() {                                                                            // CC:6B07
    const uint16_t offset = wram::u16(kDrawOffset);
    menu::PointerColumn::draw(menu::PointerColumn::Where::Menu, offset, cursor_row());
    menu::leave_rows_drawn(menu::PointerColumn::kRows, false,
                           pointer_sum_overflows(rom::menu_pointer_cell(menu::PointerColumn::kRows - 1), offset));
}

}  // namespace
}  // namespace scenes

extern "C" void Scenes_MenuCursorStep(void) { scenes::cursor_step(scenes::MenuCursor::Axis::Vertical, nullptr); }
extern "C" void Scenes_PointerCursorStep(void) { scenes::cursor_step(scenes::MenuCursor::Axis::Vertical, scenes::redraw_menu_pointer); }   // CC:6A8A
extern "C" void Scenes_PasswordCursorStep(void) { scenes::cursor_step(scenes::MenuCursor::Axis::Horizontal, scenes::draw_password_cursor); }

extern "C" void Scenes_CursorStepUnique(void) {
    Cpu *c = g_cpu;
    SetM8(0);
    unsigned holders = scenes::step_choice_to_unused(wram::ptr24(scenes::kChoicePointer));
    wram::u16(0x42) = uint16_t(holders);     // scratch the routine leaves for its callers
    c->a = uint16_t(holders);
    SetNZ16(uint16_t(holders - 2));
    SetFlag(FC, 0);
    Ret_RTL();
}

extern "C" void Scenes_DrawPasswordCursor(void) {
    scenes::draw_password_cursor();
    Ret_RTL();
}

namespace scenes {
namespace {

// What CC:1ABA leaves in the registers: A = 4, Y = the last digit, X kept (N/Z from it), C set, V clear.
void finish_digit_row(unsigned last_digit) {
    Cpu *c = g_cpu;
    SetM8(0);
    c->a = 4;
    c->y = uint16_t(last_digit);
    SetNZ16(c->x);
    SetFlag(FC, 1);
    SetFlag(FV, 0);    // (the cell address sum, CLC ADC, leaves overflow clear)
}

// The scratch the password routines used (cursor tables and temporaries): nobody reads it after.
void drop_scratch() { dead_scratch_poison(DEAD_SCENES); }

}  // namespace
}  // namespace scenes

// CC:1ABA  The tables come in [$76] (VRAM words) and [$7C] (tile indices).
extern "C" void Scenes_DrawDigitRow(void) {
    const unsigned last = scenes::PasswordScreen::draw_row(wram::ptr24(0x76), wram::ptr24(0x7C));
    scenes::finish_digit_row(last);
    scenes::drop_scratch();
    Ret_RTL();
}

extern "C" void Scenes_DrawPasswordDigits(void) {
    scenes::finish_digit_row(scenes::PasswordScreen::draw_digits());
    scenes::drop_scratch();
    Ret_RTL();
}

extern "C" void Scenes_PasswordRedrawMove(void) {
    sound::send_effect(sound::Effect::MenuMove);
    scenes::finish_digit_row(scenes::PasswordScreen::draw_digits());
    scenes::drop_scratch();
    Ret_RTL();
}

// CC:19E0  Up and down change the digit under the cursor ([$70] & 3): up counts 0-9 and wraps, down
// counts back; holding repeats after the short delay.
extern "C" void Scenes_PasswordDigitStep(void) {
    using scenes::PasswordScreen;
    using Poll = scenes::RepeatingPad::Poll;
    Cpu *c = g_cpu;
    SetM8(0);
    constexpr uint16_t both = scenes::Pad::Up | scenes::Pad::Down;
    const auto input = scenes::RepeatingPad({scenes::kDigitRepeatTimer, scenes::kFirstRepeat, scenes::kDigitRepeatNext})
                           .poll(both, uint16_t(scenes::Pad::Down));
    if (input.poll == Poll::Waiting || input.poll == Poll::Idle) {
        c->a = input.value;
        SetNZ16(input.value);
        if (input.poll == Poll::Idle) SetFlag(FZ, 1);
        Ret_RTL();
        return;
    }
    const uint32_t word = scenes::kDigitWords + 2 * (PeekLong16(wram::ptr24(scenes::kCursorPointer)) & 3);
    const uint16_t digit = wram::u16(word);
    uint16_t to;
    if (input.poll == Poll::Higher) {
        SetFlag(FC, digit >= 9);
        to = PasswordScreen::digit_up(digit);
    } else {
        to = PasswordScreen::digit_down(digit);
    }
    wram::u16(word) = to;
    sound::send_effect(sound::Effect::MenuMove);
    scenes::finish_digit_row(PasswordScreen::draw_digits());
    scenes::drop_scratch();
    Ret_RTL();
}

// CC:1926  The code the player entered is looked up; the result (1 = valid, 2 = invalid) goes to
// the record of the caller in X.
extern "C" void Scenes_CheckPassword(void) {
    using scenes::PasswordScreen;
    Cpu *c = g_cpu;
    SetM8(0);
    const PasswordScreen::Lookup found = PasswordScreen::look_up();
    wram::u16(0x46) = uint16_t(found.entry);        // (the search counter; the menu drawing adds $46 as an offset)
    if (found.found) {
        wram::u16(scenes::kPasswordMatch) = uint16_t(found.entry);
        wram::u16(wram::addr::PasswordResult + c->x) = 1;
        c->a = 1;
        c->y = uint16_t(found.last_byte);
        sound::send_effect(sound::Effect::MenuConfirm);
    } else {
        wram::u16(wram::addr::PasswordResult + c->x) = 2;
        c->a = 2;
        sound::send_effect(sound::Effect::PasswordRejected);
        PasswordScreen::clear_entry();
        scenes::finish_digit_row(PasswordScreen::draw_digits());
    }
    scenes::drop_scratch();
    Ret_RTL();
}

// CC:4471 / CC:6BAE  Two list screens' cursors (left/right, up/down) with the cursor column drawn by
// the screen's own routine.
extern "C" void Scenes_ListCursorStepHorizontal(void) {
    scenes::cursor_step(scenes::MenuCursor::Axis::Horizontal, scenes::redraw_choice);
}
extern "C" void Scenes_ListCursorStepVertical(void) {
    scenes::cursor_step(scenes::MenuCursor::Axis::Vertical, scenes::redraw_list_pointer);
}

namespace scenes {
namespace {

// A value-step adapter's tail: what the routine leaves when nothing changed (the repeat delay still
// running, or nothing held), the same as the cursor steps.
void leave_unchanged(const RepeatingPad::Result &input) {
    g_cpu->a = input.value;
    SetNZ16(input.value);
    if (input.poll == RepeatingPad::Poll::Idle) SetFlag(FZ, 1);
}

void option_row_step(OptionRows::Rule rule, menu::OptionPictures::Where pictures) {
    SetM8(0);
    const OptionRows::Outcome o = OptionRows(kCursorPointer, kChoicePointer, kValuePointer, rule).step();
    if (!o.changed) {
        leave_unchanged(o.input);
    } else {
        const menu::OptionPictures::Rows rows = {wram::ptr24(kChoicePointer), wram::ptr24(kValuePointer)};
        menu::OptionPictures::draw(pictures, rows, wram::u16(kDrawOffset));
        menu::leave_rows_drawn(menu::OptionPictures::kRows, true);
        sound::send_effect(sound::Effect::MenuMove);
    }
    dead_scratch_poison(DEAD_SCENES);
    Ret_RTL();
}

}  // namespace
}  // namespace scenes

extern "C" void Scenes_OptionRowStep(void) { scenes::option_row_step(scenes::OptionRows::Rule::Wrap, menu::OptionPictures::Where::Plain); }
extern "C" void Scenes_OptionRowStepFloor(void) { scenes::option_row_step(scenes::OptionRows::Rule::FloorFromFlag, menu::OptionPictures::Where::Plain); }
extern "C" void Scenes_OptionRowStepFloorB(void) { scenes::option_row_step(scenes::OptionRows::Rule::FloorFromFlag, menu::OptionPictures::Where::Shifted); }

// CC:61AA  A count held at $1CCD, 0 to the shared highest value ($7F401E), wrapping; it moves with
// left/right at once each frame (delay 1). The screen's task record then switches to CC:6295
// and keeps its old code pointer at +$38.
namespace scenes {
namespace {
void step_record_count() {
    using Poll = RepeatingPad::Poll;
    Cpu *c = g_cpu;
    SetM8(0);
    wram::u16(kCursorPointer) = kCountWord;
    wram::u8(kCursorPointer + 2) = 0;
    const auto input = RepeatingPad({kRepeatDelay, 1, 1})
                           .poll(Pad::Left | Pad::Right, uint16_t(Pad::Left));
    if (input.poll == Poll::Waiting || input.poll == Poll::Idle) {
        leave_unchanged(input);
        return;
    }
    const uint16_t highest = wram::u16(kCursorLast);
    const uint16_t value = PeekLong16(kCountWord);
    uint16_t to;
    if (input.poll == Poll::Higher) to = value == highest ? 0 : uint16_t(value + 1);
    else to = value == 0 ? highest : uint16_t(value - 1);
    WriteLong16(kCountWord, to);
    wram::u16(kCursorPointer) = kCountWord;
    wram::u8(kCursorPointer + 2) = 0;
    wram::u16(kDrawOffset) = kCountDrawOffset;
    menu::CountColumn::draw(kCountDrawOffset, to);
    menu::leave_rows_drawn(menu::CountColumn::kArrows);
    SetM8(0);
    const uint16_t record = c->x;
    wram::u16(0x7F0038 + record) = wram::u16(0x7F0000 + record);
    wram::u8(0x7F003A + record) = wram::u8(0x7F0002 + record);
    wram::u16(0x7F0000 + record) = kRecordCodeAfterCount;
    wram::u8(0x7F0002 + record) = kRecordCodeBank;
    c->a = 0x6200 | kRecordCodeBank;
    SetM8(1);
    SetNZ8(kRecordCodeBank);
}

}  // namespace
}  // namespace scenes

extern "C" void Scenes_RecordCountStep(void) {
    scenes::step_record_count();
    Ret_RTL();
}

// --- the stage select screen (CC:2399-26E8) ------------------------------------------------------
//
// Names of the routines (the generated gen_CC.... ones they replace), from the asm:
//   CC:2399 StageSelectOpen          screen off, the count's limits and the scroll targets, first draw
//   CC:242A StageSelectChoose        Start/A confirms, B goes back to the setup screen, else the count steps
//   CC:247D StageSelectConfirm       confirm sound, a 96-frame wait
//   CC:249C StageSelectFlash         when the wait ends: 64 more frames, the music volume
//   CC:24D8 StageSelectLeave         when the wait ends: hand over to the next screen (CC:02C4)
//   CC:24F8 StageSelectArrowsAppear  the arrow sprites' animation task (script C7:7CDF)
//   CC:2550 StageSelectArrows        per frame: draw, blink the arrows, switch the two records' scripts
//   CC:2616 / 26E3 / 26E4            draw the animation frame (261A / 26E8: the return after it)
//   CC:261B / 2659 / 267F / 26BD     start one arrow's script (C7:7C94 / 7CB5), then draw
//   (CC:26E9 / 26FC / 270F start the stage: StageStart / StageRestart / StageRestartSetup, below)
namespace scenes {
namespace {

constexpr uint32_t kTaskBase = 0x7F0000;
constexpr uint8_t kCodeBank = 0xCC;

// A task record of the scene scheduler ($7F0000 + X): the code that runs next frame, and the
// fields the scene keeps in it.
class Task {
public:
    explicit Task(uint16_t x) : x_(x) {}
    // Where this task continues next frame. Leaves the registers as the routine does: the address
    // written with M16, the bank with M8 (A = the address's high byte over the bank).
    void set_code(uint16_t address) const {
        SetM8(0);
        wram::u16(kTaskBase + x_) = address;
        SetM8(1);
        wram::u8(kTaskBase + x_ + 2) = kCodeBank;
        g_cpu->a = uint16_t(address & 0xFF00) | kCodeBank;
        SetNZ8(kCodeBank);
    }
    wram::Ref<uint8_t> sprite_flags() const { return wram::u8(kTaskBase + x_ + 0x0E); }
    wram::Ref<uint16_t> sprite_x() const { return wram::u16(kTaskBase + x_ + 0x11); }
    wram::Ref<uint16_t> sprite_y() const { return wram::u16(kTaskBase + x_ + 0x14); }
    wram::Ref<uint8_t> blink_phase() const { return wram::u8(kTaskBase + x_ + 0x1F); }
    wram::Ref<uint16_t> counter() const { return wram::u16(kTaskBase + x_ + 0x20); }   // frames to wait / sprite offset
    // Runs the code kept at +$38 again (the registers as `lda +$38; sta; sep; lda +$3A; sta` leave them).
    void resume_saved() const {
        SetM8(0);
        const uint16_t code = saved_code();
        wram::u16(kTaskBase + x_) = code;
        SetM8(1);
        const uint8_t bank = saved_code_bank();
        wram::u8(kTaskBase + x_ + 2) = bank;
        g_cpu->a = uint16_t(code & 0xFF00) | bank;
        SetNZ8(bank);
    }
    wram::Ref<uint16_t> blink_left() const { return wram::u16(kTaskBase + x_ + 0x22); }
    wram::Ref<uint16_t> blink_period() const { return wram::u16(kTaskBase + x_ + 0x24); }
    // A screen's own field of the record (offset into it).
    wram::Ref<uint16_t> field16(uint16_t offset) const { return wram::u16(kTaskBase + x_ + offset); }
    wram::Ref<uint8_t> field8(uint16_t offset) const { return wram::u8(kTaskBase + x_ + offset); }
    wram::Ref<uint16_t> saved_code() const { return wram::u16(kTaskBase + x_ + 0x38); }
    wram::Ref<uint8_t> saved_code_bank() const { return wram::u8(kTaskBase + x_ + 0x3A); }
    wram::Ref<uint16_t> next_code() const { return wram::u16(kTaskBase + x_ + 0x3C); }
    wram::Ref<uint8_t> next_code_bank() const { return wram::u8(kTaskBase + x_ + 0x3E); }

private:
    uint16_t x_;
};

constexpr uint32_t kScrollTargets = 0xCC6523;          // per count (4 bytes): the screen's scroll x, y
constexpr uint16_t kScrollBase = 0x03E0;
constexpr uint32_t kScrollX = 0x7F4026, kScrollY = 0x7F4028;
constexpr uint32_t kExtraStagesUnlocked = 0x001CB5;
constexpr uint16_t kHighestCount = 9, kHighestCountUnlocked = 11;
constexpr uint32_t kScreenTaskCode = 0x7F0000;         // the screen's own task is record 0
constexpr uint16_t kChoosing = 0x242A, kConfirmed = 0x247D, kFlashing = 0x249C, kLeaving = 0x24D8;
constexpr uint16_t kSetupScreen = 0x2286, kFadeIn = 0x6295, kArrowBlink = 0x2550, kArrowDraw = 0x2616;
constexpr uint16_t kHandOver = 0x02C4;
constexpr uint16_t kConfirmWait = 0x60, kFlashWait = 0x40;
constexpr uint32_t kScriptArrowsAppear = 0xC77CDF, kScriptArrowA = 0xC77C94, kScriptArrowB = 0xC77CB5;
constexpr uint32_t kScriptDefaultRecord = 0xCC7290;
// The two arrow records are found by the code they run (the draw routines below); blinking
// switches their scripts.
constexpr uint16_t kArrowACode = 0x26E4, kArrowBCode = 0x26E3;
constexpr uint16_t kArrowAShown = 0x2659, kArrowBShown = 0x26BD;   // run while the screen leaves: lit
constexpr uint16_t kArrowAStart = 0x261B, kArrowBStart = 0x267F;   // run when the blink restarts its script
constexpr uint8_t kBlinkFlag = 0x40, kBlinkPhaseFlag = 0x80;
constexpr uint8_t kArrowASprite = 0x31, kArrowBSprite = 0x73;
constexpr uint16_t kArrowAX = 0x3C, kArrowBX = 0xC4, kArrowY = 0xC4, kArrowsX = 0x40;
constexpr uint16_t kArrowsOffset = 0x0500, kBlinkFrames = 0x1A;

// The helper routines the screen calls are the existing native ones.
// (the animations and records are in scene_tasks.cpp)
constexpr uint32_t kScreenOff = 0xCC7235;
constexpr uint32_t kMusicVolume = 0xCC816F;

// The three-byte argument the helpers take at $6A (M8 afterwards, A = its high word's low byte).
void pass_pointer(uint32_t pointer, uint8_t dp = 0x6A) {
    SetM8(0);
    wram::u16(dp) = uint16_t(pointer);
    SetM8(1);
    wram::u8(dp + 2) = uint8_t(pointer >> 16);
    g_cpu->a = uint16_t(pointer & 0xFF00) | uint8_t(pointer >> 16);
    SetNZ8(uint8_t(pointer >> 16));
}

// The task records and animations (scene_tasks.cpp), with the registers the originals leave.
constexpr uint32_t kDpScript = 0x6A;   // (the script or the code to find, which the screens pass here)
void draw_frame() { scene_task::leave_frame(scene_task::Animation(g_cpu->x).draw_frame(), g_cpu->a); }
void anim_start() {
    const uint32_t script = wram::ptr24(kDpScript);
    scene_task::Animation(g_cpu->x).start(script);
    scene_task::leave_start(script, g_cpu->x);
}
void find_task() { scene_task::leave_found(scene_task::TaskList::find(wram::u16(kDpScript))); }
void insert_default_task() {
    wram::u8(0x40) = scene_task::TaskList::kDefaultPriority;   // (the priority comes in $40)
    scene_task::leave_inserted(scene_task::TaskList::insert(wram::ptr24(kDpScript), g_cpu->x));
}
// The graphics loaders (scene_graphics.cpp), with the registers the originals leave.
void load_banks() { scene_graphics::Loader::load_banks(); scene_graphics::leave_banks(); }
void load_palettes() { scene_graphics::leave_palettes(scene_graphics::Loader::load_palettes()); }
void clear_scroll() { scene_graphics::Loader::clear_scroll(); scene_graphics::leave_scroll(); }
void write_registers() { scene_graphics::leave_registers(scene_graphics::Loader::write_registers()); }
void unpack_nibbles() { scene_graphics::leave_nibbles(scene_graphics::Loader::unpack_nibbles(wram::ptr24(kDpScript))); }
void copy_rows() { scene_graphics::Loader::copy_rows(wram::ptr24(kDpScript)); scene_graphics::leave_rows(); }
void clear_tasks() {
    scene_task::TaskList::clear();
    scene_task::leave_cleared(g_cpu->x);
}

// The picture lists of a screen's graphics (CC:7A64, or CC:7AEA with the winner's colour). They leave the
// accumulator 16 bits wide.
void draw_block_list(uint32_t list, bool in_winners_colour = false) {
    const bool drawn = in_winners_colour ? menu::TileBlocks::draw_list_coloured(list)
                                         : menu::TileBlocks::draw_list_plain(list);
    if (drawn) menu::leave_blocks_drawn();
    SetM8(0);
}

// CC:6CC2 draws the count's column at the offset the screen keeps in $46.
void draw_count() {
    SetM8(0);
    wram::u16(kCursorPointer) = kCountWord;
    wram::u8(kCursorPointer + 2) = 0;
    wram::u16(kDrawOffset) = kCountDrawOffset;
    menu::CountColumn::draw(kCountDrawOffset, PeekLong16(kCountWord));
    menu::leave_rows_drawn(menu::CountColumn::kArrows);
}

void stage_select_open() {
    const Task t(g_cpu->x);
    CallLong(kScreenOff);
    SetM8(0);
    wram::u16(kCursorLast) = wram::u16(kExtraStagesUnlocked) ? kHighestCountUnlocked : kHighestCount;
    wram::u16(kCursorFirst) = 0;
    const uint32_t targets = kScrollTargets + 4u * wram::u16(kCountWord);
    wram::u16(kScrollX) = uint16_t(PeekLong16(targets) + kScrollBase);
    wram::u16(kScrollY) = uint16_t(PeekLong16(targets + 2) + kScrollBase);
    g_cpu->y = uint16_t(4 * wram::u16(kCountWord) + 2);   // (the scroll table index after its two reads)
    draw_count();
    t.saved_code() = kChoosing;
    t.saved_code_bank() = kCodeBank;
    t.set_code(kFadeIn);
}

void stage_select_choose() {
    const Task t(g_cpu->x);
    SetM8(0);
    const uint16_t pressed = wram::u16(kPadNew);
    if (pressed & (uint16_t(Pad::Start) | uint16_t(Pad::A))) return t.set_code(kConfirmed);
    if (pressed & uint16_t(Pad::B)) return t.set_code(kSetupScreen);
    draw_count();
    step_record_count();
}

void stage_select_confirm() {
    const Task t(g_cpu->x);
    sound::send_effect(sound::Effect::MenuConfirm);
    SetM8(0);
    t.counter() = kConfirmWait;
    g_cpu->a = kConfirmWait;
    SetNZ16(kConfirmWait);
    t.set_code(kFlashing);
}

// One frame of a wait kept in the task's counter: true once it has run out.
bool wait_ended(const Task &t) {
    SetM8(0);
    const uint16_t left = uint16_t(t.counter() - 1);
    t.counter() = left;
    g_cpu->a = left;
    SetNZ16(left);
    return left == 0;
}

void stage_select_flash() {
    const Task t(g_cpu->x);
    if (!wait_ended(t)) return;
    t.counter() = kFlashWait;
    g_cpu->a = kFlashWait;
    pass_pointer(kScriptDefaultRecord);
    insert_default_task();
    CallLong(kMusicVolume);
    t.set_code(kLeaving);
}

void stage_select_leave() {
    const Task t(g_cpu->x);
    if (!wait_ended(t)) return;
    t.next_code() = kHandOver;
    SetM8(1);
    t.next_code_bank() = kCodeBank;
    g_cpu->a = uint16_t(kHandOver & 0xFF00) | kCodeBank;
    SetNZ8(kCodeBank);
}

void stage_select_arrows_appear() {
    const Task t(g_cpu->x);
    pass_pointer(kScriptArrowsAppear);
    anim_start();
    SetM8(1);
    t.sprite_flags() = kArrowASprite;
    SetM8(0);
    t.sprite_x() = kArrowsX;
    t.sprite_y() = kArrowY;
    t.counter() = kArrowsOffset;
    t.blink_left() = kBlinkFrames;
    t.blink_period() = kBlinkFrames;
    SetM8(1);
    t.blink_phase() = 0;
    t.set_code(kArrowBlink);
}

// Finds the record running `code` and, if there is one, makes it run `new_code` (the pointer
// FindRecord leaves in [$70] is that record's code word). False when there was none.
bool retarget(uint16_t code, uint16_t new_code) {
    pass_pointer(0xCC0000u | code);
    find_task();
    if (GetFlag(FC)) return false;
    SetM8(0);
    WriteLong16(wram::ptr24(kCursorPointer), new_code);
    g_cpu->a = new_code;
    return true;
}

void stage_select_arrows() {
    const Task t(g_cpu->x);
    SetM8(0);
    const uint16_t screen = wram::u16(kScreenTaskCode);
    g_cpu->a = screen;
    SetNZ16(uint16_t(screen - kFlashing));   // (compared with the flashing state)
    SetFlag(FC, screen >= kFlashing);
    if (screen == kFlashing) {
        // the screen is leaving: both arrows stay lit
        retarget(kArrowACode, kArrowAShown);
        retarget(kArrowBCode, kArrowBShown);
        t.set_code(kArrowDraw);
    }
    draw_frame();
    SetM8(0);
    menu::leave_moved(menu::TaskPosition(g_cpu->x).move_x_mirrored(t.counter()));
    SetM8(0);
    const uint16_t left = uint16_t(t.blink_left() - 1);
    t.blink_left() = left;
    g_cpu->a = left;
    SetNZ16(left);
    if (left) return;
    t.blink_left() = t.blink_period();
    SetM8(1);
    t.sprite_flags() ^= kBlinkFlag;
    t.blink_phase() ^= kBlinkPhaseFlag;
    SetNZ8(t.blink_phase());
    if (t.blink_phase() & kBlinkPhaseFlag) retarget(kArrowBCode, kArrowBStart);
    else retarget(kArrowACode, kArrowAStart);
}

// The four arrow starts: the script, the sprite look (`sprite` 0: keep), the position, then the
// task runs `code` and draws.
void arrow_start(uint32_t script, uint8_t sprite, uint16_t x, uint16_t code) {
    const Task t(g_cpu->x);
    pass_pointer(script);
    anim_start();
    if (sprite) {
        SetM8(1);
        t.sprite_flags() = sprite;
        SetM8(0);
        t.sprite_x() = x;
        t.sprite_y() = kArrowY;
    }
    t.set_code(code);
    draw_frame();
}

}  // namespace
}  // namespace scenes

extern "C" void Scenes_StageSelectOpen(void) { scenes::stage_select_open(); Ret_RTL(); }
extern "C" void Scenes_StageSelectChoose(void) { scenes::stage_select_choose(); Ret_RTL(); }
extern "C" void Scenes_StageSelectConfirm(void) { scenes::stage_select_confirm(); Ret_RTL(); }
extern "C" void Scenes_StageSelectFlash(void) { scenes::stage_select_flash(); Ret_RTL(); }
extern "C" void Scenes_StageSelectLeave(void) { scenes::stage_select_leave(); Ret_RTL(); }
extern "C" void Scenes_StageSelectArrowsAppear(void) { scenes::stage_select_arrows_appear(); Ret_RTL(); }
extern "C" void Scenes_StageSelectArrows(void) { scenes::stage_select_arrows(); Ret_RTL(); }
extern "C" void Scenes_DrawAnimFrame(void) { scenes::draw_frame(); Ret_RTL(); }   // CC:2616, 26E3, 26E4
extern "C" void Scenes_Return(void) { Ret_RTL(); }                                // CC:261A, 26E8
extern "C" void Scenes_ArrowAStart(void) {
    scenes::arrow_start(scenes::kScriptArrowA, scenes::kArrowASprite, scenes::kArrowAX, scenes::kArrowACode);
    Ret_RTL();
}
extern "C" void Scenes_ArrowAShown(void) {
    scenes::arrow_start(scenes::kScriptArrowB, 0, 0, scenes::kArrowACode);
    Ret_RTL();
}
extern "C" void Scenes_ArrowBStart(void) {
    scenes::arrow_start(scenes::kScriptArrowA, scenes::kArrowBSprite, scenes::kArrowBX, scenes::kArrowBCode);
    Ret_RTL();
}
extern "C" void Scenes_ArrowBShown(void) {
    scenes::arrow_start(scenes::kScriptArrowB, 0, 0, scenes::kArrowBCode);
    Ret_RTL();
}

// --- the intro (CC:03F4-0C0B) -----------------------------------------------------------------------
//
// The scenes that play before the title: the first and second scene (backdrops with sprite tasks), then
// the banner (a mode 7 zoom). Each screen is a task of the scene scheduler: it waits for the fade, lets
// Start or A skip the rest, counts its timer down and hands over to the next code. Names, from the asm:
//   CC:03F4 IntroOpen          song pack, music 3, the first scene's graphics and its five sprite tasks
//   CC:04D0 IntroWait          hold; the timer runs out: a fade task (CC:7290)
//   CC:0529 IntroFade          fade; when it ends the records are cleared and the second scene opens
//   CC:0554 IntroSecondOpen    the second scene's graphics and sprite tasks
//   CC:0610 IntroSecondRun     every 128 frames a palette fade slot; then like IntroWait
//   CC:06A0 IntroSecondFade    like IntroFade; the banner opens next
//   CC:06C4 IntroBannerOpen    mode 7 on, the banner's graphics, zoom 5.75
//   CC:079E IntroBannerZoom    the zoom shrinks (4 per frame while large, then 2, then stops)
//   CC:0817 IntroBannerHold    the zoom keeps shrinking by 1 during the fade; then the title (CC:0D63)
//   CC:0852 IntroSkip          Start or A: music volume down, a fade task
//   CC:0889 IntroSkipHold      like IntroBannerHold; then the title screen's setup (CC:0C0C)
//   CC:08C4 0910 095C 0997 09D2  the first scene's sprite tasks (a bomber each; three with a shadow task)
//   CC:0A1E IntroSpriteDrift   the sprites fall with the first scene's speed ($7F0020) and draw
//   CC:0A2F 0A71 0AB3 0AF5 0B37  the second scene's sprite tasks (placed, with a start delay)
//   CC:0B79 IntroSpriteWait    until the second scene's timer has dropped below the sprite's delay
//   CC:0B9F IntroSpriteShow    draws every second frame while its 48 frames run out
//   CC:0BB7 IntroEmblemOpen    the banner's emblem task; CC:0BE1 / 0BF6 restart its two scripts and draw
//   CC:0A2E 0BB6 0C0B          nothing (tasks that only return)
namespace scenes {
namespace {

constexpr uint32_t kFadeBusy = 0x7F4004;              // non-zero while the screen fades
constexpr uint32_t kMode7A = 0x7F4012, kMode7B = 0x7F4014, kMode7C = 0x7F4016, kMode7D = 0x7F4018;
constexpr uint32_t kMode7CentreX = 0x7F400C, kMode7CentreY = 0x7F400E;
constexpr uint32_t kBackdropScrollY = 0x7F4024;
constexpr uint32_t kObjectSelectReg = 0x2101, kBgModeReg = 0x2105, kSubscreenReg = 0x2130,
                   kColourMathReg = 0x2131, kSubscreenDesignateReg = 0x212D;
constexpr uint16_t kSkipButtons = uint16_t(Pad::Start) | uint16_t(Pad::A);

constexpr uint32_t kSceneSpeed = 0x7F0020, kSceneTimer = 0x7F0022;   // the screen's own task (record 0)

constexpr uint16_t kIntroWait = 0x04D0, kIntroFade = 0x0529, kSecondOpen = 0x0554, kSecondRun = 0x0610,
                   kSecondFade = 0x06A0, kBannerOpen = 0x06C4, kBannerZoom = 0x079E, kBannerHold = 0x0817,
                   kSkipHold = 0x0889, kTitleSetup = 0x0C0C, kTitleAfterBanner = 0x0D63;
constexpr uint16_t kSpriteDrift = 0x0A1E, kSpriteWait = 0x0B79, kSpriteShow = 0x0B9F, kEmblemRun = 0x0BE1;

constexpr uint16_t kIntroFirstTimer = 0x0240, kFadeFrames = 0x20, kSceneFallSpeed = 0x80;
constexpr uint16_t kSecondSceneTimer = 0x01C0, kBannerTimer = 0x0140, kShowFrames = 0x30;
constexpr uint16_t kPaletteFadePeriodMask = 0x7F;
constexpr uint16_t kBannerZoomStart = 0x05C0, kBannerZoomSlow = 0x01E0, kBannerZoomStop = 0x0060;
constexpr uint16_t kBannerScrollY = 0x20, kBannerCentre = 0x80;
constexpr uint8_t kBannerBgMode = 7, kBannerObjects = 0x63;
constexpr uint8_t kIntroMusic = 3;

constexpr uint32_t kIntroSongPack = 0xC3A2A3;
constexpr uint32_t kFirstGraphics[3] = { 0xCC70FD, 0xCC7039, 0xCC710F };      // banks, palettes, blocks
constexpr uint32_t kSecondGraphics[3] = { 0xCC715F, 0xCC712F, 0xCC711F };
constexpr uint32_t kBannerBanks = 0xCC71D1, kBannerPalettes = 0xCC71A1;
constexpr uint32_t kBannerTiles = 0xC7D906, kBannerMap = 0xCD6E7E;
constexpr uint32_t kFadeScriptA = 0xC2F0AF, kFadeScriptB = 0xC2F14F;
constexpr uint32_t kEmblemScriptA = 0xC7788D, kEmblemScriptB = 0xC77897;
constexpr uint32_t kFadeTask = 0xCC724F;
constexpr uint8_t kFirstSceneLook = 0x20, kEmblemLook = 0x30;
constexpr uint16_t kEmblemX = 0x88, kEmblemY = 0x80;

// TODO(scenes): the helpers move into the graphics-loading, record and sound modules.
constexpr uint32_t kFadeSlotSetup = 0xCCE998,
                   kSongPackUpload = 0xC3A385, kSoundCmdRaw = 0xCC814E;

// A task and the fields the intro keeps in it.
class SceneTask {
public:
    explicit SceneTask(uint16_t x) : task_(x), x_(x) {}
    const Task &task() const { return task_; }
    wram::Ref<uint16_t> speed() const { return wram::u16(kTaskBase + x_ + 0x20); }
    wram::Ref<uint16_t> timer() const { return wram::u16(kTaskBase + x_ + 0x22); }
    wram::Ref<uint8_t> flips() const { return wram::u8(kTaskBase + x_ + 0x24); }
    wram::Ref<uint16_t> aux() const { return wram::u16(kTaskBase + x_ + 0x24); }   // a delay / a scroll value
    wram::Ref<uint16_t> zoom() const { return wram::u16(kTaskBase + x_ + 0x30); }
    void set_code(uint16_t address) const { task_.set_code(address); }

private:
    Task task_;
    uint16_t x_;
};

// A one-byte load into the low half of A.
uint8_t load_a8(uint32_t address) {
    SetM8(1);
    const uint8_t v = wram::u8(address);
    g_cpu->a = (g_cpu->a & 0xFF00) | v;
    SetNZ8(v);
    return v;
}

// `dec` on a word counter: true when it reached zero.
bool ticked_out(wram::Ref<uint16_t> counter) {
    SetM8(0);
    const uint16_t left = uint16_t(counter - 1);
    counter = left;
    g_cpu->a = left;
    SetNZ16(left);
    return left == 0;
}

// The screen is fading: its code does nothing this frame.
bool fading() { return load_a8(kFadeBusy) != 0; }

// Start or A pressed (Z is the result of the bit test).
bool skip_pressed() {
    SetM8(0);
    const uint16_t pressed = wram::u16(kPadNew);
    g_cpu->a = pressed;
    SetNZ16(pressed);
    SetFlag(FZ, !(pressed & kSkipButtons));
    return pressed & kSkipButtons;
}

void insert_task(uint32_t code) {
    pass_pointer(code);
    insert_default_task();
}

void insert_fade_task() { insert_task(kScriptDefaultRecord); }

void load_scene_graphics(const uint32_t (&g)[3]) {
    pass_pointer(g[0], 0x70);
    load_banks();
    pass_pointer(g[1], 0x70);
    load_palettes();
    draw_block_list(g[2]);
    clear_scroll();
}

void intro_open() {
    const SceneTask t(g_cpu->x);
    pass_pointer(kIntroSongPack, 0x70);
    CallLong(kSongPackUpload);
    SetM8(1);
    g_cpu->a = (g_cpu->a & 0xFF00) | kIntroMusic;
    CallLong(kSoundCmdRaw);
    CallLong(kScreenOff);
    load_scene_graphics(kFirstGraphics);
    for (const uint16_t code : { 0x08C4, 0x0910, 0x0997, 0x09D2, 0x095C }) insert_task(0xCC0000u | code);
    insert_task(kFadeTask);
    SetM8(0);
    t.timer() = kIntroFirstTimer;
    t.speed() = 0;
    g_cpu->a = 0;
    t.set_code(kIntroWait);
}

// Start or A skips the rest of the intro: the music fades and a fade task runs.
void intro_skip(const SceneTask &t) {
    SetM8(0);
    t.speed() = kSceneFallSpeed;
    t.timer() = kFadeFrames;
    g_cpu->a = kFadeFrames;
    insert_fade_task();
    CallLong(kMusicVolume);
    t.set_code(kSkipHold);
}

void intro_wait() {
    const SceneTask t(g_cpu->x);
    if (fading()) return;
    if (skip_pressed()) return intro_skip(t);
    SetM8(0);
    t.speed() = kSceneFallSpeed;
    g_cpu->a = kSceneFallSpeed;
    if (!ticked_out(t.timer())) return;
    t.timer() = kFadeFrames;
    insert_fade_task();
    t.set_code(kIntroFade);
}

void intro_fade() {
    const SceneTask t(g_cpu->x);
    SetM8(0);
    t.speed() = kSceneFallSpeed;
    g_cpu->a = kSceneFallSpeed;
    if (!ticked_out(t.timer())) return;
    clear_tasks();
    t.set_code(kSecondOpen);
}

void intro_second_open() {
    const SceneTask t(g_cpu->x);
    CallLong(kScreenOff);
    load_scene_graphics(kSecondGraphics);
    for (const uint16_t code : { 0x0A2F, 0x0A71, 0x0AB3, 0x0AF5, 0x0B37 }) insert_task(0xCC0000u | code);
    insert_task(kFadeTask);
    SetM8(0);
    t.timer() = kSecondSceneTimer;
    t.set_code(kSecondRun);
}

void intro_second_run() {
    const SceneTask t(g_cpu->x);
    SetM8(0);
    const uint16_t phase = wram::u16(kFrame) & kPaletteFadePeriodMask;
    g_cpu->a = phase;
    SetNZ16(phase);
    if (phase == 0) {
        // every 128 frames a palette fade slot starts, alternating between two scripts
        pass_pointer(kFadeScriptA);
        SetM8(1);
        const uint8_t n = uint8_t(t.flips() + 1);
        t.flips() = n;
        g_cpu->a = (g_cpu->a & 0xFF00) | (n & 1);
        SetNZ8(n & 1);
        if (n & 1) pass_pointer(kFadeScriptB);
        SetM8(0);
        g_cpu->a = 1;
        g_cpu->y = 5;
        SetNZ16(5);
        CallLong(kFadeSlotSetup);
    }
    if (fading()) return;
    if (skip_pressed()) return intro_skip(t);
    if (!ticked_out(t.timer())) return;
    t.timer() = kFadeFrames;
    insert_fade_task();
    t.set_code(kSecondFade);
}

void intro_second_fade() {
    const SceneTask t(g_cpu->x);
    if (!ticked_out(t.timer())) return;
    clear_tasks();
    t.set_code(kBannerOpen);
}

void intro_banner_open() {
    const SceneTask t(g_cpu->x);
    CallLong(kScreenOff);
    SetM8(1);
    WriteLong8(kObjectSelectReg, kBannerObjects);
    pass_pointer(kBannerBanks, 0x70);
    load_banks();
    pass_pointer(kBannerTiles);
    unpack_nibbles();
    pass_pointer(kBannerMap);
    copy_rows();
    insert_task(0xCC0BB7);
    pass_pointer(kBannerPalettes, 0x70);
    load_palettes();
    clear_scroll();
    SetM8(0);
    wram::u16(kBackdropScrollY) = kBannerScrollY;
    insert_task(kFadeTask);
    SetM8(1);
    WriteLong8(kBgModeReg, kBannerBgMode);
    WriteLong8(kColourMathReg, 0);
    WriteLong8(kSubscreenReg, 0);
    WriteLong8(kSubscreenDesignateReg, 0);
    SetM8(0);
    wram::u16(kMode7B) = 0;
    wram::u16(kMode7C) = 0;
    wram::u16(kMode7A) = kBannerZoomStart;
    wram::u16(kMode7D) = kBannerZoomStart;
    wram::u16(kMode7CentreX) = kBannerCentre;
    wram::u16(kMode7CentreY) = kBannerCentre;
    t.zoom() = kBannerZoomStart;
    t.timer() = kBannerTimer;
    t.set_code(kBannerZoom);
}

void banner_show_zoom(uint16_t zoom) {
    wram::u16(kMode7A) = zoom;
    wram::u16(kMode7D) = zoom;
}

void intro_banner_zoom() {
    const SceneTask t(g_cpu->x);
    SetM8(0);
    uint16_t zoom = t.zoom();
    banner_show_zoom(zoom);
    bool carry = zoom >= kBannerZoomStop;
    if (carry) {
        zoom -= 2;
        carry = zoom >= kBannerZoomSlow;
        if (carry) zoom -= 2;
    }
    SetFlag(FC, carry);
    t.zoom() = zoom;
    g_cpu->a = zoom;
    if (fading()) return;
    if (skip_pressed()) return intro_skip(t);
    if (!ticked_out(t.timer())) return;
    t.speed() = kSceneFallSpeed;
    t.timer() = kFadeFrames;
    insert_fade_task();
    t.set_code(kBannerHold);
}

// The banner and the skipped intro end alike: the zoom shrinks by 1 while the timer runs.
void banner_end(const SceneTask &t, uint16_t next) {
    SetM8(0);
    uint16_t zoom = t.zoom();
    banner_show_zoom(zoom);
    zoom = uint16_t(zoom - 1);
    t.zoom() = zoom;
    g_cpu->a = zoom;
    SetNZ16(zoom);
    if (!ticked_out(t.timer())) return;
    clear_tasks();
    write_registers();
    t.set_code(next);
}

void place(const SceneTask &t, uint16_t x, uint16_t y) {
    SetM8(0);
    t.task().sprite_x() = x;
    t.task().sprite_y() = y;
}

// A bomber of the first scene: (a shadow task), its place, its look and its script.
void first_scene_sprite(uint16_t shadow, uint16_t x, uint16_t y, uint32_t script) {
    const SceneTask t(g_cpu->x);
    if (shadow) insert_task(0xCC0000u | shadow);
    place(t, x, y);
    SetM8(1);
    t.task().sprite_flags() = kFirstSceneLook;
    pass_pointer(script);
    anim_start();
    t.set_code(kSpriteDrift);
}

void second_scene_sprite(uint16_t x, uint16_t y, uint16_t delay, uint8_t look, uint32_t script) {
    const SceneTask t(g_cpu->x);
    place(t, x, y);
    t.timer() = delay;
    SetM8(1);
    t.task().sprite_flags() = look;
    pass_pointer(script);
    anim_start();
    t.set_code(kSpriteWait);
}

void intro_sprite_drift() {
    SetM8(0);
    menu::leave_moved(menu::TaskPosition(g_cpu->x).move_y(wram::u16(kSceneSpeed)));
    draw_frame();
}

void intro_sprite_wait() {
    const SceneTask t(g_cpu->x);
    SetM8(0);
    const uint16_t scene = wram::u16(kSceneTimer), mine = t.timer();
    g_cpu->a = scene;
    SetNZ16(uint16_t(scene - mine));
    SetFlag(FC, scene >= mine);
    if (scene >= mine) return;
    t.timer() = kShowFrames;
    t.set_code(kSpriteShow);
}

void intro_sprite_show() {
    const SceneTask t(g_cpu->x);
    SetM8(0);
    uint16_t left = t.timer();
    g_cpu->a = left;
    SetNZ16(left);
    if (left) {
        left = uint16_t(left - 1);
        t.timer() = left;
        g_cpu->a = left;
        SetNZ16(left);
        SetFlag(FZ, !(left & 1));       // (bit #1: it draws on every second frame)
        if (!(left & 1)) return;
    }
    draw_frame();
}

void intro_emblem_open() {
    const SceneTask t(g_cpu->x);
    place(t, kEmblemX, kEmblemY);
    SetM8(1);
    t.task().sprite_flags() = kEmblemLook;
    t.set_code(kEmblemRun);
}

// One of the emblem's two layers: restart its script and draw.
void emblem_layer(uint32_t script) {
    pass_pointer(script);
    anim_start();
    draw_frame();
}

}  // namespace
}  // namespace scenes

extern "C" void Scenes_IntroOpen(void) { scenes::intro_open(); Ret_RTL(); }
extern "C" void Scenes_IntroWait(void) { scenes::intro_wait(); Ret_RTL(); }
extern "C" void Scenes_IntroFade(void) { scenes::intro_fade(); Ret_RTL(); }
extern "C" void Scenes_IntroSecondOpen(void) { scenes::intro_second_open(); Ret_RTL(); }
extern "C" void Scenes_IntroSecondRun(void) { scenes::intro_second_run(); Ret_RTL(); }
extern "C" void Scenes_IntroSecondFade(void) { scenes::intro_second_fade(); Ret_RTL(); }
extern "C" void Scenes_IntroBannerOpen(void) { scenes::intro_banner_open(); Ret_RTL(); }
extern "C" void Scenes_IntroBannerZoom(void) { scenes::intro_banner_zoom(); Ret_RTL(); }
extern "C" void Scenes_IntroBannerHold(void) { scenes::banner_end(scenes::SceneTask(g_cpu->x), scenes::kTitleAfterBanner); Ret_RTL(); }
extern "C" void Scenes_IntroSkip(void) { scenes::intro_skip(scenes::SceneTask(g_cpu->x)); Ret_RTL(); }
extern "C" void Scenes_IntroSkipHold(void) { scenes::banner_end(scenes::SceneTask(g_cpu->x), scenes::kTitleSetup); Ret_RTL(); }
extern "C" void Scenes_IntroSprite1(void) { scenes::first_scene_sprite(0x3473, 0x80, 0xFFE0, 0xC7FEEE); Ret_RTL(); }
extern "C" void Scenes_IntroSprite2(void) { scenes::first_scene_sprite(0x34DB, 0xB4, 0xFFB0, 0xC7FEF3); Ret_RTL(); }
extern "C" void Scenes_IntroSprite3(void) { scenes::first_scene_sprite(0, 0x80, 0xFF80, 0xC7FEF8); Ret_RTL(); }
extern "C" void Scenes_IntroSprite4(void) { scenes::first_scene_sprite(0, 0x50, 0xFFB0, 0xC7FF05); Ret_RTL(); }
extern "C" void Scenes_IntroSprite5(void) { scenes::first_scene_sprite(0x3515, 0x80, 0xFFB0, 0xC7FF12); Ret_RTL(); }
extern "C" void Scenes_IntroSpriteDrift(void) { scenes::intro_sprite_drift(); Ret_RTL(); }
extern "C" void Scenes_IntroSecondSprite1(void) { scenes::second_scene_sprite(0x40, 0x68, 0x160, 0x32, 0xC7FF28); Ret_RTL(); }
extern "C" void Scenes_IntroSecondSprite2(void) { scenes::second_scene_sprite(0xC0, 0x68, 0x130, 0x34, 0xC7FF31); Ret_RTL(); }
extern "C" void Scenes_IntroSecondSprite3(void) { scenes::second_scene_sprite(0x60, 0x88, 0x100, 0x36, 0xC7FF5A); Ret_RTL(); }
extern "C" void Scenes_IntroSecondSprite4(void) { scenes::second_scene_sprite(0xA0, 0x88, 0xD0, 0x30, 0xC7FF17); Ret_RTL(); }
extern "C" void Scenes_IntroSecondSprite5(void) { scenes::second_scene_sprite(0x80, 0xA8, 0xA0, 0x38, 0xC7FF5F); Ret_RTL(); }
extern "C" void Scenes_IntroSpriteWait(void) { scenes::intro_sprite_wait(); Ret_RTL(); }
extern "C" void Scenes_IntroSpriteShow(void) { scenes::intro_sprite_show(); Ret_RTL(); }
extern "C" void Scenes_IntroEmblemOpen(void) { scenes::intro_emblem_open(); Ret_RTL(); }
extern "C" void Scenes_IntroEmblemRun(void) {          // CC:0BE1: both layers
    scenes::emblem_layer(scenes::kEmblemScriptA);
    scenes::emblem_layer(scenes::kEmblemScriptB);
    Ret_RTL();
}
extern "C" void Scenes_IntroEmblemSecond(void) { scenes::emblem_layer(scenes::kEmblemScriptB); Ret_RTL(); }   // CC:0BF6

// --- the title screen (CC:0C0C-15F0) ---------------------------------------------------------------
//
// The title screen is the scene task (record 0) plus sprite tasks (the background pieces, the logo's
// pieces, the menu cursor). The scene task opens (graphics, music, the credits block), settles, then
// waits for a choice on the menu ($7F0030 = the selected row, stepped by MenuCursorStep) or, after 1280
// idle frames, hands over to the demo (CC:0204). Names, from the asm:
//   CC:0C0C TitleOpen            music pack 1, the graphics, the logo tasks; fade in
//   CC:0D3A TitleRestart         the same, after Start was pressed while the title settled
//   CC:0D63 TitleReopen          the graphics and tasks without the fade (the banner leads here)
//   CC:0E61 TitleSettle          the scroll settles; the music is restarted when its volume has fallen
//   CC:0EF9 TitleHold            64 frames, then the fade in and the credits block
//   CC:0F25 TitleReady           menu limits, the logo task's code, 4 lives: the menu runs from here
//   CC:12D5 TitleMenu            fade, the secret-code counter, the idle timer, the menu cursor
//   CC:131D TitleDemo            after the idle timeout: fade, then the demo (next code CC:0204)
//   CC:1409 TitleLeave           the choice's fade: battle game (CC:2D5F), normal game (CC:1D6E), password (CC:165C)
//   CC:14C0 TitleSecretCode      Up held 7-9 frames, 48 times in a row, unlocks the extra stages
//   CC:1005 1055 / 10A5          the two background sprites / their run
//   CC:1109 1152 119B 11E4 122D / 1276   the logo's five pieces / their run
//   CC:151F 154A / 1577 15CB     the menu cursor: placed on its row, then moving between rows with a palette flash
//   CC:151E 156A 135C            nothing (tasks that only return)
// The one-frame waits (CC:0D0C, 0F12) stay with the interpreter: the routines before them end by jumping
// into the wait loop, and the code after it is a routine of its own (TitleOpenWaited, TitleHoldWaited).
namespace scenes {
namespace {

constexpr uint32_t kTitleSongPack = 0xC3A25B;          // the pack the title plays
constexpr uint32_t kTitleGraphics[3] = { 0xCC6DAB, 0xCC6D7B, 0xCC6DBD };
constexpr uint8_t kTitleMusic = 1;
constexpr uint32_t kLoadedSongPack = 0x000001;         // the pack C3:A385 last uploaded
constexpr uint32_t kSceneScrollX = 0x7F4022;
constexpr uint32_t kSecretHeld = 0x7F4032;
constexpr uint16_t kSecretButton = 0x0040;
constexpr uint32_t kSecretCount = 0x001CCF, kSecretHits = 0x001CD1, kExtraStagesFlag = 0x001CB5;
constexpr uint16_t kSecretWindow = 0x20, kSecretLow = 7, kSecretHigh = 10, kSecretHitsNeeded = 0x30;
constexpr uint8_t kSecretSound = 0x0D;
constexpr uint32_t kMenuSelection = 0x7F0030;          // the scene task's selected row (+0x30)
constexpr uint32_t kMenuLast = 0x7F401E, kMenuFirst = 0x7F4020;
constexpr uint32_t kIdleCounter = 0x001FFE, kPadHeldNew = 0x7F404A, kPasswordFlag = 0x001C6E;
constexpr uint16_t kIdleCounterLimit = 0xE0;
constexpr uint32_t kSlotWords = 0x7E5C4C;              // four words
constexpr uint32_t kSavedMatch = 0x7E5C54, kSavedWorld = 0x7E5C58, kSavedStage = 0x7E5C5A, kSavedFlag = 0x7E5C5C;
constexpr uint32_t kSetupFlag = 0x001CC7, kSetupWords = 0x001CC9;   // 1CC7 = 1, then 1CC9 / 1CCB / 1CCD = 0
constexpr uint32_t kKeptPicks[4] = { 0x7E5C3C, 0x001CAF, 0x7E5C42, 0x001CB1 };   // cleared with FFFF

constexpr uint16_t kTitleSettleCode = 0x0E61, kTitleHoldCode = 0x0EF9, kTitleReadyCode = 0x0F25,
                   kTitleMenuCode = 0x12D5, kTitleDemoCode = 0x131D, kTitleIdleCode = 0x135C,
                   kTitleLeaveCode = 0x1409, kLogoRunCode = 0x1276, kBackRunCode = 0x10A5,
                   kCursorShownCode = 0x154A, kCursorMoveCode = 0x1577, kCursorMovingCode = 0x15CB,
                   kCursorOpenCode = 0x151F, kBattleMenuCode = 0x2D5F, kNormalGameCode = 0x1D6E,
                   kPasswordCode = 0x165C, kDemoCode = 0x0204;
constexpr uint16_t kTitleFirstTimer = 0x0148, kTitleIdleFrames = 0x0500, kTitleHoldFrames = 0x40,
                   kSettleScroll = 0x0100, kSettleStep = 0x10, kSettleSteps = 0x11, kVolumeAt = 0x60,
                   kMusicAt = 0x24, kTitleDemoFrames = 0x20, kLeaveFrames = 0x40, kTitleLives = 4;
constexpr uint16_t kDemoStage = 0x0001, kBattleStage = 0x0010, kLogoShowCode = 0x0F25;
constexpr uint32_t kCursorScripts = 0xCC156B;          // per row: a palette script pointer (3 bytes)
constexpr uint32_t kLogoLogicCode = 0xCC151E, kLogoTaskCode = 0xCC154A, kCursorShowScript = 0xC7769C, kCursorMoveScript = 0xC776D5;
constexpr uint16_t kCursorX = 0x3E, kCursorY0 = 0x98, kRowMask = 3;
constexpr uint16_t kLogoWaveScript = 0x76CC, kLogoWaveNext = 0x76D0;
constexpr uint8_t kBackLook = 0x20, kBackLook2 = 0x30, kCursorLook = 0x30, kLogoLook = 0x20;
constexpr uint32_t kDrawCredits = 0xCC0F9F, kSoundCmd = 0xCC815D, kMenuCursorStep = 0xCC15F5,
                   kSoundChosen = 0xCC8193, kAnimWrapped = 0xCC78B5,
                   kScreenApplyFade = 0xCC7241;
constexpr uint32_t kSecretCodeRoutine = 0xCC14C0;

void load_a16(uint16_t v) { SetM8(0); g_cpu->a = v; SetNZ16(v); }

void cmp16(uint16_t a, uint16_t b) {
    SetNZ16(uint16_t(a - b));
    SetFlag(FC, a >= b);
}

void push16(uint16_t v) { Push8(uint8_t(v >> 8)); Push8(uint8_t(v)); }
uint16_t pull16() { const uint8_t lo = Pull8(); return uint16_t(lo | Pull8() << 8); }

void rep30() { SetM8(0); SetX8(0); }

// `phx; pha; ldx #1; lda NmiCount`: then the interpreter runs the wait loop that follows (at `loop`).
void begin_frame_wait(uint32_t loop) {
    rep30();
    push16(g_cpu->x);
    push16(g_cpu->a);
    g_cpu->x = 1;
    SetNZ16(1);
    const uint16_t frames = wram::u16(wram::addr::NmiCount);
    g_cpu->a = frames;
    SetNZ16(frames);
    JumpLong(loop);
}

// After the wait: `pla; plx; rep #$30; jsl DrawCreditsBlock`.
void end_frame_wait() {
    g_cpu->a = pull16();
    SetNZ16(g_cpu->a);
    g_cpu->x = pull16();
    SetNZ16(g_cpu->x);
    rep30();
    CallLong(kDrawCredits);
}

void load_title_graphics() {
    pass_pointer(kTitleGraphics[0], 0x70);
    load_banks();
    pass_pointer(kTitleGraphics[1], 0x70);
    load_palettes();
    draw_block_list(kTitleGraphics[2]);
    SetM8(1);
    g_cpu->a &= 0xFF00;
    WriteLong8(kColourMathReg, 0);
    clear_scroll();
}

void insert_title_tasks() {
    for (const uint16_t code : { 0x151E, 0x1109, 0x1152, 0x11E4, 0x122D, 0x119B, 0x1005, 0x1055 })
        insert_task(0xCC0000u | code);
    insert_task(kFadeTask);
}

// The tail CC:0D01: fade, one frame's wait (the code after it is title_open_waited).
void title_fade_in() {
    CallLong(kScreenApplyFade);
    begin_frame_wait(0xCC0D0F);
}

void title_open() {
    CallLong(kScreenOff);
    pass_pointer(kTitleSongPack, 0x70);
    CallLong(kSongPackUpload);
    SetM8(1);
    g_cpu->a = (g_cpu->a & 0xFF00) | kTitleMusic;
    CallLong(kSoundCmdRaw);
    load_title_graphics();
    insert_title_tasks();
    title_fade_in();
}

void title_open_waited() {
    end_frame_wait();
    SetM8(0);
    wram::u16(kSceneScrollX) = kSettleScroll;
    SceneTask(g_cpu->x).set_code(kTitleReadyCode);
}

// The music is started again unless its pack is still the loaded one.
void title_restart() {
    CallLong(kScreenApplyFade);
    pass_pointer(kTitleSongPack, 0x70);
    SetM8(0);
    const uint16_t pack = wram::u16(0x70);
    g_cpu->a = pack;
    cmp16(pack, wram::u16(kLoadedSongPack));
    if (pack != wram::u16(kLoadedSongPack)) {
        CallLong(kSongPackUpload);
        SetM8(1);
        g_cpu->a = (g_cpu->a & 0xFF00) | kTitleMusic;
        CallLong(kSoundCmdRaw);
    }
    title_fade_in();
}

void title_reopen() {
    const SceneTask t(g_cpu->x);
    CallLong(kScreenOff);
    load_title_graphics();
    SetM8(0);
    t.timer() = kTitleFirstTimer;
    t.aux() = 0;
    insert_title_tasks();
    t.set_code(kTitleSettleCode);
}

// True when the routine ended with a jump (into the interpreter) instead of an rtl.
bool title_settle() {
    const SceneTask t(g_cpu->x);
    if (fading()) return false;
    if (skip_pressed()) { title_restart(); return true; }
    SetM8(0);
    uint16_t timer = t.timer();
    g_cpu->a = timer;
    cmp16(timer, kVolumeAt);
    if (timer == kVolumeAt) CallLong(kMusicVolume);
    SetM8(0);
    timer = t.timer();
    g_cpu->a = timer;
    cmp16(timer, kMusicAt);
    if (timer == kMusicAt) {
        CallLong(kScreenApplyFade);
        pass_pointer(kTitleSongPack, 0x70);
        CallLong(kSongPackUpload);
        SetM8(1);
        g_cpu->a = (g_cpu->a & 0xFF00) | kTitleMusic;
        CallLong(kSoundCmdRaw);
    }
    SetM8(0);
    timer = t.timer();
    g_cpu->a = timer;
    cmp16(timer, kSettleSteps);
    if (timer < kSettleSteps) {
        // the last frames scroll the backdrop in
        const uint16_t scroll = uint16_t(t.aux() + kSettleStep);
        t.aux() = scroll;
        wram::u16(kSceneScrollX) = scroll;
        g_cpu->a = scroll;
        SetNZ16(scroll);
        SetFlag(FC, 0);
        SetFlag(FV, 0);
    }
    if (!ticked_out(t.timer())) return false;
    wram::u16(kSceneScrollX) = kSettleScroll;
    t.timer() = kTitleHoldFrames;
    t.set_code(kTitleHoldCode);
    return false;
}

bool title_hold() {
    const SceneTask t(g_cpu->x);
    if (!ticked_out(t.timer())) return false;
    CallLong(kScreenApplyFade);
    begin_frame_wait(0xCC0F15);
    return true;
}

void title_ready() {
    const SceneTask t(g_cpu->x);
    SetM8(0);
    wram::u16(kMenuLast) = 2;
    wram::u16(kMenuFirst) = 0;
    wram::u16(kMenuSelection + g_cpu->x) = 0;
    t.timer() = kTitleIdleFrames;
    pass_pointer(kLogoLogicCode);
    find_task();
    SetM8(0);
    WriteLong16(wram::ptr24(0x70), kCursorOpenCode);
    SetM8(1);
    WriteLong8(wram::ptr24(0x70) + 2, kCodeBank);
    g_cpu->a = (g_cpu->a & 0xFF00) | kCodeBank;
    g_cpu->y = 2;
    SetM8(0);
    wram::u16(wram::addr::Lives) = kTitleLives;
    for (const uint32_t pick : kKeptPicks) wram::u16(pick) = 0xFFFF;
    wram::u16(kSecretCount) = 0;
    wram::u16(kSecretHits) = 0;
    g_cpu->a = 0;
    t.set_code(kTitleMenuCode);
}

void title_hold_waited() {
    end_frame_wait();
    title_ready();
}

// The secret code: a count of frames, and of presses that lasted 7-9 frames; enough of them unlock the
// extra stages (the counters restart when the code fails or has worked).
void title_secret_code() {
    SetM8(0);
    uint16_t count = uint16_t(wram::u16(kSecretCount) + 1);
    wram::u16(kSecretCount) = count;
    g_cpu->a = count;
    cmp16(count, kSecretWindow);
    bool reset = count >= kSecretWindow;
    if (!reset) {
        const uint16_t held = wram::u16(kSecretHeld);
        g_cpu->a = held;
        SetNZ16(held);
        SetFlag(FZ, !(held & kSecretButton));
        if (!(held & kSecretButton)) return;
        wram::u16(kSecretCount) = 0;
        g_cpu->a = count;
        cmp16(count, kSecretLow);
        reset = count < kSecretLow;
        if (!reset) {
            cmp16(count, kSecretHigh);
            reset = count >= kSecretHigh;
        }
        if (!reset) {
            const uint16_t hits = uint16_t(wram::u16(kSecretHits) + 1);
            wram::u16(kSecretHits) = hits;
            g_cpu->a = hits;
            cmp16(hits, kSecretHitsNeeded);
            if (hits < kSecretHitsNeeded) return;
            const uint16_t flag = 0xFFFF;
            g_cpu->a = flag;
            SetNZ16(flag);
            wram::u16(kExtraStagesFlag) = flag;
            load_a16(kSecretSound);
            CallLong(kSoundCmd);
            SetM8(0);
        }
    }
    wram::u16(kSecretCount) = 0;
    wram::u16(kSecretHits) = 0;
    load_a16(0);
}

void title_menu() {
    const SceneTask t(g_cpu->x);
    if (fading()) return;
    CallLong(kSecretCodeRoutine);
    if (ticked_out(t.timer())) {
        // idle too long: the demo
        t.timer() = kTitleDemoFrames;
        CallLong(kMusicVolume);
        insert_fade_task();
        t.set_code(kTitleDemoCode);
        return;
    }
    SetM8(1);
    wram::u8(0x72) = 0x7F;
    SetM8(0);
    wram::u16(0x70) = uint16_t(g_cpu->x + 0x30);
    wram::u16(0x46) = 0;
    g_cpu->a = 0;
    SetNZ16(0);
    SetFlag(FC, 0);
    SetFlag(FV, 0);
    CallLong(kMenuCursorStep);
    SetM8(0);
    uint16_t idle = wram::u16(kIdleCounter);
    g_cpu->a = idle;
    cmp16(idle, kIdleCounterLimit);
    if (idle < kIdleCounterLimit) {
        idle = uint16_t(idle + 1);
        wram::u16(kIdleCounter) = idle;
        g_cpu->a = idle;
        SetNZ16(idle);
        return;
    }
    uint16_t pressed = wram::u16(kPadNew);
    g_cpu->a = pressed;
    SetNZ16(pressed);
    if (!pressed) return;
    t.timer() = kTitleIdleFrames;
    pressed = wram::u16(kPadNew);
    g_cpu->a = pressed;
    SetNZ16(pressed);
    SetFlag(FZ, !(pressed & kSkipButtons));
    if (!(pressed & kSkipButtons)) return;
    const uint16_t fresh = wram::u16(kPadHeldNew);
    g_cpu->a = fresh;
    SetNZ16(fresh);
    SetFlag(FZ, !(fresh & kSkipButtons));
    if (fresh & kSkipButtons) {
        g_cpu->a = 0xFFFF;
        wram::u16(kPasswordFlag) = 0xFFFF;
    }
    SetM8(0);
    pass_pointer(kLogoTaskCode);
    find_task();
    SetM8(0);
    WriteLong16(wram::ptr24(0x70), kCursorMoveCode);
    SetM8(1);
    WriteLong8(wram::ptr24(0x70) + 2, kCodeBank);
    g_cpu->y = 2;
    SetM8(0);
    t.speed() = kLeaveFrames;
    CallLong(kSoundChosen);
    insert_fade_task();
    CallLong(kMusicVolume);
    t.set_code(kTitleLeaveCode);
}

void title_demo() {
    const SceneTask t(g_cpu->x);
    if (!ticked_out(t.timer())) return;
    write_registers();
    clear_tasks();
    load_a16(kDemoStage);
    wram::u16(wram::addr::CurrentStage) = kDemoStage;
    t.task().next_code() = kDemoCode;
    SetM8(1);
    t.task().next_code_bank() = kCodeBank;
    t.set_code(kTitleIdleCode);
}

// The title's choice, once its fade has run.
void title_leave() {
    const SceneTask t(g_cpu->x);
    SetM8(0);
    uint16_t left = uint16_t(t.speed() - 1);
    t.speed() = left;
    g_cpu->a = left;
    SetNZ16(left);
    if (left) return;
    const uint16_t row = wram::u16(kMenuSelection + g_cpu->x);
    g_cpu->a = row;
    SetNZ16(row);
    write_registers();
    clear_tasks();
    if (row == 0) {
        load_a16(kBattleStage);
        wram::u16(wram::addr::CurrentStage) = kBattleStage;
        t.set_code(kBattleMenuCode);
    } else if (row == 1) {
        load_a16(1);
        wram::u16(kSavedMatch) = 1;
        wram::u16(kSavedWorld) = 4;
        wram::u16(kSavedStage) = 3;
        wram::u16(kSavedFlag) = 1;
        for (unsigned k = 0; k < 4; k++) wram::u16(kSlotWords + 2 * k) = 0;
        wram::u16(kSetupFlag) = 1;
        for (unsigned k = 0; k < 3; k++) wram::u16(kSetupWords + 2 * k) = 0;
        g_cpu->a = 0;
        t.set_code(kNormalGameCode);
    } else {
        t.set_code(kPasswordCode);
    }
}

// The five logo pieces and the two background pieces: where, how fast, and which script.
void title_sprite(uint16_t x, uint16_t y, uint16_t speed, uint16_t timer, uint8_t look, uint32_t script,
                  uint16_t code, uint16_t extra = 0, bool has_extra = false) {
    const SceneTask t(g_cpu->x);
    SetM8(0);
    t.task().sprite_x() = x;
    t.task().sprite_y() = y;
    t.speed() = speed;
    t.timer() = timer;
    if (has_extra) t.aux() = extra;
    SetM8(1);
    t.task().sprite_flags() = look;
    pass_pointer(script);
    anim_start();
    t.set_code(code);
}

// FixAddY with the task's own speed.
void fall(const SceneTask &t) {
    SetM8(0);
    menu::leave_moved(menu::TaskPosition(g_cpu->x).move_y(t.speed()));
}

bool scene_in_menu() {
    SetM8(0);
    const uint16_t code = wram::u16(kScreenTaskCode);
    g_cpu->a = code;
    cmp16(code, kTitleMenuCode);
    return code == kTitleMenuCode;
}

// Run the remaining timer frames at once (the menu has appeared).
void fall_rest(const SceneTask &t) {
    for (;;) {
        SetM8(0);
        const uint16_t left = t.timer();
        g_cpu->a = left;
        SetNZ16(left);
        if (!left) return;
        t.timer() = uint16_t(left - 1);
        g_cpu->a = uint16_t(left - 1);
        fall(t);
    }
}

void title_back_run() {
    const SceneTask t(g_cpu->x);
    SetM8(0);
    uint16_t wait = t.aux();
    g_cpu->a = wait;
    SetNZ16(wait);
    if (wait) {
        wait = uint16_t(wait - 1);
        t.aux() = wait;
        g_cpu->a = wait;
        const uint16_t code = wram::u16(kScreenTaskCode);
        g_cpu->a = code;
        cmp16(code, kTitleMenuCode);
        if (code == kTitleMenuCode) {
            t.aux() = 0;
            load_a16(0);
        }
        return;
    }
    uint16_t left = t.timer();
    g_cpu->a = left;
    SetNZ16(left);
    if (left) {
        left = uint16_t(left - 1);
        t.timer() = left;
        g_cpu->a = left;
        fall(t);
    }
    draw_frame();
    if (!scene_in_menu()) return;
    fall_rest(t);
}

void title_logo_run() {
    const SceneTask t(g_cpu->x);
    SetM8(0);
    uint16_t left = t.timer();
    g_cpu->a = left;
    SetNZ16(left);
    if (left) {
        left = uint16_t(left - 1);
        t.timer() = left;
        g_cpu->a = left;
        fall(t);
    }
    draw_frame();
    SetM8(0);
    const uint16_t script = wram::u16(kTaskBase + g_cpu->x + 0x08);
    g_cpu->a = script;
    cmp16(script, kLogoWaveScript);
    if (script == kLogoWaveScript) {
        pass_pointer(0xC70000u | kLogoWaveNext);
        anim_start();
    }
    if (!scene_in_menu()) return;
    fall_rest(t);
}

void title_cursor_open() {
    const SceneTask t(g_cpu->x);
    SetM8(1);
    t.task().sprite_flags() = kCursorLook;
    pass_pointer(kCursorShowScript);
    anim_start();
    t.set_code(kCursorShownCode);
}

uint16_t cursor_row_y(uint16_t extra) {
    return uint16_t((wram::u16(kMenuSelection) & kRowMask) * 16 + extra + kCursorY0);
}

void title_cursor() {
    const SceneTask t(g_cpu->x);
    SetM8(0);
    t.task().sprite_x() = kCursorX;
    const uint16_t y = cursor_row_y(0);
    t.task().sprite_y() = y;
    g_cpu->a = y;
    SetNZ16(y);
    SetFlag(FC, 0);
    SetFlag(FV, 0);
    draw_frame();
}

bool title_cursor_moving();

// CC:1577 goes on into CC:15CB in the same frame.
bool title_cursor_move() {
    const SceneTask t(g_cpu->x);
    pass_pointer(kCursorMoveScript);
    anim_start();
    SetM8(0);
    const uint16_t row = wram::u16(kMenuSelection) & kRowMask;
    wram::u16(0x40) = row;
    const uint16_t index = uint16_t(row * 3);
    g_cpu->y = index;
    pass_pointer(kCursorScripts, 0x6D);
    SetM8(0);
    wram::u16(0x6A) = PeekLong16(kCursorScripts + index);
    wram::u16(0x6B) = PeekLong16(kCursorScripts + index + 1);
    g_cpu->a = 2;
    g_cpu->y = 0;
    SetNZ16(0);
    CallLong(kFadeSlotSetup);
    t.set_code(kCursorMovingCode);
    return title_cursor_moving();
}

bool title_cursor_moving() {
    const SceneTask t(g_cpu->x);
    SetM8(0);
    t.task().sprite_x() = kCursorX;
    t.task().sprite_y() = cursor_row_y(wram::u16(0x40));
    draw_frame();
    if (!GetFlag(FC)) return false;
    JumpLong(kAnimWrapped);
    return true;
}

}  // namespace
}  // namespace scenes

extern "C" void Scenes_TitleOpen(void) { scenes::title_open(); }
extern "C" void Scenes_TitleOpenWaited(void) { scenes::title_open_waited(); Ret_RTL(); }
extern "C" void Scenes_TitleRestart(void) { scenes::title_restart(); }
extern "C" void Scenes_TitleReopen(void) { scenes::title_reopen(); Ret_RTL(); }
extern "C" void Scenes_TitleSettle(void) { if (!scenes::title_settle()) Ret_RTL(); }
extern "C" void Scenes_TitleHold(void) { if (!scenes::title_hold()) Ret_RTL(); }
extern "C" void Scenes_TitleHoldWaited(void) { scenes::title_hold_waited(); Ret_RTL(); }
extern "C" void Scenes_TitleReady(void) { scenes::title_ready(); Ret_RTL(); }
extern "C" void Scenes_TitleMenu(void) { scenes::title_menu(); Ret_RTL(); }
extern "C" void Scenes_TitleDemo(void) { scenes::title_demo(); Ret_RTL(); }
extern "C" void Scenes_TitleLeave(void) { scenes::title_leave(); Ret_RTL(); }
extern "C" void Scenes_TitleSecretCode(void) { scenes::title_secret_code(); Ret_RTL(); }
extern "C" void Scenes_TitleBackSprite1(void) { scenes::title_sprite(0xC8, 0x0130, 0xF800, 0x11, 0x20, 0xC776AD, 0x10A5, 0x0120, true); Ret_RTL(); }
extern "C" void Scenes_TitleBackSprite2(void) { scenes::title_sprite(0x20, 0xFFC0, 0x0800, 0x17, 0x30, 0xC776B2, 0x10A5, 0x0120, true); Ret_RTL(); }
extern "C" void Scenes_TitleBackRun(void) { scenes::title_back_run(); Ret_RTL(); }
extern "C" void Scenes_TitleLogo1(void) { scenes::title_sprite(0x80, 0xFF80, 0x00C0, 0x100, 0x20, 0xC776B7, 0x1276); Ret_RTL(); }
extern "C" void Scenes_TitleLogo2(void) { scenes::title_sprite(0xA8, 0xFFB0, 0x00A0, 0x100, 0x20, 0xC776BC, 0x1276); Ret_RTL(); }
extern "C" void Scenes_TitleLogo3(void) { scenes::title_sprite(0x80, 0xFFD0, 0x0090, 0x100, 0x20, 0xC776CB, 0x1276); Ret_RTL(); }
extern "C" void Scenes_TitleLogo4(void) { scenes::title_sprite(0x5C, 0xFFAA, 0x00A0, 0x100, 0x20, 0xC776C1, 0x1276); Ret_RTL(); }
extern "C" void Scenes_TitleLogo5(void) { scenes::title_sprite(0x80, 0xFFB0, 0x00A0, 0x100, 0x20, 0xC776C6, 0x1276); Ret_RTL(); }
extern "C" void Scenes_TitleLogoRun(void) { scenes::title_logo_run(); Ret_RTL(); }
extern "C" void Scenes_TitleCursorOpen(void) { scenes::title_cursor_open(); Ret_RTL(); }
extern "C" void Scenes_TitleCursor(void) { scenes::title_cursor(); Ret_RTL(); }
extern "C" void Scenes_TitleCursorMove(void) { if (!scenes::title_cursor_move()) Ret_RTL(); }
extern "C" void Scenes_TitleCursorMoving(void) { if (!scenes::title_cursor_moving()) Ret_RTL(); }

// --- starting the stage (CC:26E9-2721) --------------------------------------------------------------
//
// The scenes between stages (the stage select, the story screens, the battle results) run with the game
// mode set to "scenes" ($1000); the mode the game had is kept at $1CAD (CC:273E). Starting the stage puts
// it back and hands over to the stage code in bank C0. Names, from the asm:
//   CC:26E9 StageStart          the next stage (C0:FD7C, which goes on at C0:FBFA)
//   CC:26FC StageRestart        through C0:FBD1: the power-on reset, the CPU/PPU set-up, or the stage
//   CC:270F StageRestartSetup   the same with the CPU/PPU registers set up again ($7E5C40 = 1)
namespace scenes {
namespace {

constexpr uint32_t kSavedGameMode = 0x001CAD;
constexpr uint32_t kStageSetUpRegisters = 0x7E5C40;   // C0:FBD1 sets the CPU/PPU registers up again (C0:FA48)
constexpr uint32_t kStageNext = 0xC0FD7C, kStageRestart = 0xC0FBD1;

enum class StageEntry { Next, Restart, RestartSetUp };

void start_stage(StageEntry entry) {
    SetM8(0);
    wram::u16(kStageSetUpRegisters) = entry == StageEntry::RestartSetUp ? 1 : 0;
    const uint16_t mode = wram::u16(kSavedGameMode);
    wram::u16(wram::addr::GameModeFlags) = mode;
    g_cpu->a = mode;
    SetNZ16(mode);
    JumpLong(entry == StageEntry::Next ? kStageNext : kStageRestart);
}

}  // namespace
}  // namespace scenes

extern "C" void Scenes_StageStart(void) { scenes::start_stage(scenes::StageEntry::Next); }
extern "C" void Scenes_StageRestart(void) { scenes::start_stage(scenes::StageEntry::Restart); }
extern "C" void Scenes_StageRestartSetup(void) { scenes::start_stage(scenes::StageEntry::RestartSetUp); }

// --- the story screens (CC:356E-37B4) ---------------------------------------------------------------
//
// Between worlds the game shows a story screen: a backdrop that scrolls up while the scene's sprite tasks
// play, until its timer runs out or Start/A is pressed; then it fades and the next stage starts (CC:26E9).
// CC:273E picks the screen through the table at CC:28A9, by the world the game enters. Names, from the asm:
//   CC:356E StoryOpenEarly     worlds 1-2: six scene tasks (CC:31A0 2EDB 2F57 3028 3088 2FC8), then the set-up
//   CC:35D8 / 362F / 3675      worlds 3, 4, 5: their own tasks (still interpreted: no replay reaches them)
//   CC:36AA StorySetUp         the music, the graphics, a fade in; 384 frames
//   CC:372E StoryRun           the backdrop scrolls (CC:37B5); Start/A or the timer: music down, fade out
//   CC:3780 StoryLeave         when the fade's 64 frames have run: the stage starts (next code CC:26E9)
namespace scenes {
namespace {

constexpr uint16_t kStoryEarlyTasks[] = { 0x31A0, 0x2EDB, 0x2F57, 0x3028, 0x3088, 0x2FC8 };
constexpr uint32_t kStorySongPack = 0xC3A267;
constexpr uint8_t kStoryMusic = 1;
constexpr uint32_t kStoryGraphics[3] = { 0xCC70FD, 0xCC7069, 0xCC7024 };   // banks, palettes, blocks
constexpr uint16_t kStoryFrames = 0x0180, kStoryFadeFrames = 0x40;
constexpr uint16_t kStoryRunCode = 0x372E, kStoryLeaveCode = 0x3780, kStageStartCode = 0x26E9,
                   kIdleTaskCode = 0x135C;
constexpr uint32_t kStoryScroll = 0xCC37B5;    // the backdrop: one line up every other frame

void play_music(uint32_t song_pack, uint8_t music) {
    pass_pointer(song_pack, 0x70);
    CallLong(kSongPackUpload);
    SetM8(1);
    g_cpu->a = (g_cpu->a & 0xFF00) | music;
    SetNZ8(music);
    CallLong(kSoundCmdRaw);
}

void story_set_up() {
    const Task t(g_cpu->x);
    CallLong(kScreenOff);
    play_music(kStorySongPack, kStoryMusic);
    CallLong(kScreenOff);
    pass_pointer(kStoryGraphics[0], 0x70);
    load_banks();
    pass_pointer(kStoryGraphics[1], 0x70);
    load_palettes();
    draw_block_list(kStoryGraphics[2]);
    insert_task(kFadeTask);
    clear_scroll();
    SetM8(0);
    t.counter() = kStoryFrames;
    t.set_code(kStoryRunCode);
}

template <size_t N>
void story_open(const uint16_t (&tasks)[N]) {
    for (const uint16_t code : tasks) insert_task(0xCC0000u | code);
    story_set_up();
}

void story_run() {
    const Task t(g_cpu->x);
    CallLong(kStoryScroll);
    if (fading()) return;
    if (!skip_pressed() && !ticked_out(t.counter())) return;
    SetM8(0);
    t.counter() = kStoryFadeFrames;
    g_cpu->a = kStoryFadeFrames;
    SetNZ16(kStoryFadeFrames);
    CallLong(kMusicVolume);
    insert_fade_task();
    t.set_code(kStoryLeaveCode);
}

void story_leave() {
    const Task t(g_cpu->x);
    CallLong(kStoryScroll);
    if (!ticked_out(t.counter())) return;
    t.next_code() = kStageStartCode;
    SetM8(1);
    t.next_code_bank() = kCodeBank;
    t.set_code(kIdleTaskCode);
}

}  // namespace
}  // namespace scenes

extern "C" void Scenes_StoryOpenEarly(void) {
    scenes::story_open(scenes::kStoryEarlyTasks);
    Ret_RTL();
}
extern "C" void Scenes_StorySetUp(void) { scenes::story_set_up(); Ret_RTL(); }
extern "C" void Scenes_StoryRun(void) { scenes::story_run(); Ret_RTL(); }
extern "C" void Scenes_StoryLeave(void) { scenes::story_leave(); Ret_RTL(); }

// --- the stage preview changing (CC:6295-6489) ------------------------------------------------------
//
// When the stage select's count changes (CC:61AA) its task keeps its code at +$38 and runs these: the preview
// blurs out (mosaic), the new stage's map is unpacked and sent to VRAM over four frames, its palette is set,
// the preview scrolls to the stage and sharpens again; then the kept code runs on. Names, from the asm:
//   CC:6295 PreviewChange       the scroll away, the mosaic starts at 2
//   CC:62BF PreviewBlur         mosaic +1 a frame (the scroll moves every second frame); then the map (CC:64F3)
//   CC:6360 PreviewUpload       a 2 KiB block of the map a frame (CC:7D41 waits for the frame), four times
//   CC:63C9 PreviewPalette      the stage's palette (table CC:6493, 6 bytes a stage)
//   CC:6401 PreviewScroll       the scroll target of the stage (CC:6523) + 1000, the mosaic at its largest
//   CC:6449 PreviewSharpen      mosaic -1 a frame (the scroll moves back); at the end the kept code
namespace scenes {
namespace {

constexpr uint32_t kMosaicReg = 0x002106;
constexpr uint32_t kPreviewMaps = 0xCC64F3, kPreviewPalettes = 0xCC6493;
constexpr uint32_t kPreviewScrollX = 0x7F4026, kPreviewScrollY = 0x7F4028;
constexpr uint32_t kLayerScrollX = 0x7F4022, kLayerScrollY = 0x7F4024;
constexpr uint16_t kPreviewAwayX = 0x0300, kPreviewScrollBase = 0x03E8;
constexpr uint8_t kMosaicFirst = 0x02, kMosaicLargest = 0xF2, kMosaicStep = 0x10;
constexpr uint32_t kMapBuffer = 0x7F2000;           // where UnpackRuns leaves the map
constexpr uint16_t kMapBlockBytes = 0x0800, kMapBlockVram = 0x0400, kMapBlocks = 4;
constexpr uint16_t kPreviewBlurCode = 0x62BF, kPreviewUploadCode = 0x6360, kPreviewPaletteCode = 0x63C9,
                   kPreviewScrollCode = 0x6401, kPreviewSharpenCode = 0x6449;
constexpr uint32_t kUnpackRuns = 0xCC7D95, kUploadBlock = 0xCC7D41, kSetPalette = 0xCC7CFC;

// `clc; adc` and `sec; sbc` with the flags they leave.
uint16_t add16(uint16_t a, uint16_t b) {
    const uint32_t r = uint32_t(a) + b;
    SetFlag(FC, r > 0xFFFF);
    SetFlag(FV, (~(a ^ b) & (a ^ r) & 0x8000) != 0);
    SetNZ16(uint16_t(r));
    return uint16_t(r);
}
uint8_t add8(uint8_t a, uint8_t b) {
    const unsigned r = unsigned(a) + b;
    SetFlag(FC, r > 0xFF);
    SetFlag(FV, (~(a ^ b) & (a ^ r) & 0x80) != 0);
    SetNZ8(uint8_t(r));
    return uint8_t(r);
}
uint8_t sub8(uint8_t a, uint8_t b) {
    const uint8_t r = uint8_t(a - b);
    SetFlag(FC, a >= b);
    SetFlag(FV, ((a ^ b) & (a ^ r) & 0x80) != 0);
    SetNZ8(r);
    return r;
}

// The fields the preview keeps in the task.
class PreviewTask {
public:
    explicit PreviewTask(uint16_t x) : task_(x), x_(x) {}
    const Task &task() const { return task_; }
    wram::Ref<uint8_t> mosaic() const { return wram::u8(kTaskBase + x_ + 0x20); }
    wram::Ref<uint16_t> source() const { return wram::u16(kTaskBase + x_ + 0x22); }   // 24-bit, the map block to send
    wram::Ref<uint8_t> source_bank() const { return wram::u8(kTaskBase + x_ + 0x24); }
    wram::Ref<uint16_t> vram() const { return wram::u16(kTaskBase + x_ + 0x26); }
    wram::Ref<uint8_t> flag() const { return wram::u8(kTaskBase + x_ + 0x28); }
    wram::Ref<uint16_t> blocks_left() const { return wram::u16(kTaskBase + x_ + 0x2A); }
    void set_code(uint16_t address) const { task_.set_code(address); }

private:
    Task task_;
    uint16_t x_;
};

uint16_t preview_stage() { return wram::u16(kCountWord) & 0xF; }

void preview_change() {
    const PreviewTask t(g_cpu->x);
    SetM8(0);
    wram::u16(kLayerScrollX) = kPreviewAwayX;
    wram::u16(kLayerScrollY) = 0;
    SetM8(1);
    t.mosaic() = kMosaicFirst;
    t.set_code(kPreviewBlurCode);
}

// One step of the scroll (every second mosaic step): both words move by `by`.
void preview_scroll_step(int by) {
    SetM8(0);
    wram::u16(kPreviewScrollX) = uint16_t(wram::u16(kPreviewScrollX) + by);
    const uint16_t y = uint16_t(wram::u16(kPreviewScrollY) + by);
    wram::u16(kPreviewScrollY) = y;
    g_cpu->a = y;
    SetNZ16(y);
}

void preview_unpack_map(const PreviewTask &t) {
    CallLong(kScreenApplyFade);
    SetM8(0);
    const uint16_t stage = preview_stage();
    wram::u16(0x40) = stage;
    const uint16_t entry = uint16_t(3 * stage);
    wram::u16(0x6A) = uint16_t(kPreviewMaps);
    wram::u8(0x6C) = uint8_t(kPreviewMaps >> 16);
    wram::u16(0x6D) = PeekLong16(kPreviewMaps + entry);
    const uint16_t high = PeekLong16(kPreviewMaps + entry + 1);
    wram::u16(0x6E) = high;
    g_cpu->a = high;
    g_cpu->y = uint16_t(entry + 1);
    SetNZ16(high);
    SetFlag(FC, 0);
    SetFlag(FV, 0);
    CallLong(kUnpackRuns);
    SetM8(0);
    wram::u16(kPreviewScrollY) = kPreviewAwayX;
    t.blocks_left() = kMapBlocks;
    t.source() = uint16_t(kMapBuffer);
    t.source_bank() = uint8_t(kMapBuffer >> 16);
    t.vram() = 0;
    t.flag() = 0;
    t.set_code(kPreviewUploadCode);
}

void preview_blur() {
    const PreviewTask t(g_cpu->x);
    SetM8(1);
    const uint8_t mosaic = add8(t.mosaic(), kMosaicStep);
    g_cpu->a = (g_cpu->a & 0xFF00) | mosaic;
    if (GetFlag(FC)) return preview_unpack_map(t);
    t.mosaic() = mosaic;
    WriteLong8(kMosaicReg, mosaic);
    SetFlag(FZ, !(mosaic & kMosaicStep));
    if (!(mosaic & kMosaicStep)) preview_scroll_step(+1);
}

void preview_palette() {
    const PreviewTask t(g_cpu->x);
    pass_pointer(kPreviewPalettes);
    SetM8(0);
    const uint16_t stage = preview_stage();
    wram::u16(0x40) = uint16_t(2 * stage);
    const uint16_t at = uint16_t(uint16_t(kPreviewPalettes) + 6 * stage);
    wram::u16(0x6A) = at;
    g_cpu->a = at;
    SetNZ16(at);
    SetFlag(FC, 0);
    SetFlag(FV, 0);
    CallLong(kSetPalette);
    t.set_code(kPreviewScrollCode);
}

void preview_scroll() {
    const PreviewTask t(g_cpu->x);
    SetM8(0);
    const uint16_t entry = uint16_t(wram::u16(kCountWord) << 2);
    pass_pointer(kScrollTargets);
    SetM8(0);
    wram::u16(kPreviewScrollX) = add16(PeekLong16(kScrollTargets + entry), kPreviewScrollBase);
    wram::u16(kPreviewScrollY) = add16(PeekLong16(kScrollTargets + uint16_t(entry + 2)), kPreviewScrollBase);
    g_cpu->y = uint16_t(entry + 2);
    SetM8(1);
    t.mosaic() = kMosaicLargest;
    t.set_code(kPreviewSharpenCode);
}

void preview_sharpen() {
    const PreviewTask t(g_cpu->x);
    SetM8(1);
    const uint8_t now = t.mosaic();
    WriteLong8(kMosaicReg, now);
    const uint8_t mosaic = sub8(now, kMosaicStep);
    g_cpu->a = (g_cpu->a & 0xFF00) | mosaic;
    if (!GetFlag(FC)) {
        // sharp again: back to the code the task kept
        WriteLong8(kMosaicReg, 0);
        SetM8(0);
        t.task().resume_saved();
        return;
    }
    t.mosaic() = mosaic;
    SetFlag(FZ, !(mosaic & kMosaicStep));
    if (!(mosaic & kMosaicStep)) preview_scroll_step(-1);
}

}  // namespace
}  // namespace scenes

extern "C" void Scenes_PreviewChange(void) { scenes::preview_change(); Ret_RTL(); }
extern "C" void Scenes_PreviewBlur(void) { scenes::preview_blur(); Ret_RTL(); }
extern "C" void Scenes_PreviewPalette(void) { scenes::preview_palette(); Ret_RTL(); }
extern "C" void Scenes_PreviewScroll(void) { scenes::preview_scroll(); Ret_RTL(); }
extern "C" void Scenes_PreviewSharpen(void) { scenes::preview_sharpen(); Ret_RTL(); }

// CC:6360 (and its continuation at CC:637C, after the frame CC:7D41 waits for).
extern "C" void Scenes_PreviewUpload(void) {
    using namespace scenes;
    CO_BEGIN;
    {
        const PreviewTask t(g_cpu->x);
        SetM8(0);
        wram::u16(0x40) = t.vram();
        const uint16_t source = t.source();
        wram::u16(0x6A) = source;
        SetM8(1);
        const uint8_t bank = t.source_bank();
        wram::u8(0x6C) = bank;
        g_cpu->a = uint16_t(source & 0xFF00) | bank;
        SetNZ8(bank);
    }
    CO_CALL(0xCC7D41, 0xCC637C);
    {
        const PreviewTask t(g_cpu->x);
        SetM8(0);
        t.source() = add16(t.source(), kMapBlockBytes);
        t.vram() = add16(t.vram(), kMapBlockVram);
        const uint16_t step = uint16_t((t.blocks_left() & 2) - 1);   // the scroll moves back and forth
        wram::u16(0x40) = step;
        wram::u16(kPreviewScrollX) = add16(wram::u16(kPreviewScrollX), step);
        const uint16_t left = uint16_t(t.blocks_left() - 1);
        t.blocks_left() = left;
        g_cpu->a = left;
        SetNZ16(left);
        if (!left) t.set_code(kPreviewPaletteCode);
        Ret_RTL();
    }
    CO_END;
}

// --- the continue screen (CC:41D5-4676) -------------------------------------------------------------
//
// After the last life is lost (CC:28D2) the game shows the world's password and asks whether to continue,
// counting down from 10. Names, from the asm:
//   CC:41D5 ContinueOpen        music 4, the graphics, the password of the world (CC:0000), the title task
//   CC:42F1 ContinueChoose      Start/A takes the row ($7F0032: continue / end), else the count runs down,
//                               its digits redrawn every 64 frames; left/right moves the cursor (CC:4471)
//   CC:4362 ContinueFade        128 frames, then the music down and the fade
//   CC:439E ContinueLeave       continue: 4 lives, the stage starts again (CC:26E9); else back to the start (CC:0157)
//   CC:43E2, CC:44EE            the count's two digit tiles and the two rows of the choice (menu.cpp)
//   CC:4578 ContinueTitle       the "continue?" sprite; CC:45B3 waits for the choice and plays its answer
//   CC:460B / 4610 / 4648       the answer: "game over" stays; "continue" shows, then rises off the screen
namespace scenes {
namespace {

constexpr uint8_t kContinueMusic = 4;
constexpr uint32_t kContinueGraphics[3] = { 0xCC6F6E, 0xCC6F3E, 0xCC4667 };
constexpr uint16_t kContinueFrames = 0x02C4, kContinueFadeWait = 0x80, kContinueFadeFrames = 0x20;
constexpr uint16_t kCountdownRedrawMask = 0x3F;
constexpr uint32_t kSavedRowVram = 0xCC1B32, kSavedRowTiles = 0xCC1B4A;
constexpr uint32_t kDrawDigitRow = 0xCC1ABA;
constexpr uint16_t kContinueChooseCode = 0x42F1, kContinueFadeCode = 0x4362, kContinueLeaveCode = 0x439E,
                   kRestartCode = 0x0157;
constexpr uint16_t kContinueTitleCode = 0x4578, kContinueWaitCode = 0x45B3, kAnswerEndCode = 0x460B,
                   kAnswerContinueCode = 0x4610, kAnswerRiseCode = 0x4648;
enum class ContinueChoice : uint16_t { Waiting = 0, Continue = 1, End = 2 };
constexpr uint32_t kTitleScript = 0xC6F031, kEndScript = 0xC6F04E, kContinueScript = 0xC6F0EB, kRiseScript = 0xC6F100;
constexpr uint16_t kTitleX = 0x80, kTitleY = 0xC8, kRiseFirst = 0x10, kRiseStep = 8, kRiseGone = 0xFFE0;
constexpr uint8_t kTitleLook = 0x30;
constexpr uint32_t kDeleteTask = 0xCC78B5;
constexpr uint32_t kListCursorStep = 0xCC4471;

// The VRAM port, DB-relative as the scene code writes it.
void vram_reg(uint32_t reg, uint8_t v) { WriteLong8(uint32_t(g_cpu->db) << 16 | reg, v); }
void vram_address(uint16_t at) {
    vram_reg(kVramAddressReg, uint8_t(at));
    vram_reg(kVramAddressReg + 1, uint8_t(at >> 8));
}
// A tile word through the scratch word $40 (`sta $40; sep; lda $40; sta $2118; lda $41; sta $2119`).
void vram_tile(uint16_t tile) {
    wram::u16(0x40) = tile;
    vram_reg(kVramDataReg, uint8_t(tile));
    vram_reg(kVramDataReg + 1, uint8_t(tile >> 8));
    SetM8(1);
    g_cpu->a = uint16_t(tile & 0xFF00) | uint8_t(tile >> 8);
    SetNZ8(uint8_t(tile >> 8));
}

void continue_open() {
    const Task t(g_cpu->x);
    play_music(kStorySongPack, kContinueMusic);
    CallLong(kScreenOff);
    pass_pointer(kContinueGraphics[0], 0x70);
    load_banks();
    pass_pointer(kContinueGraphics[1], 0x70);
    load_palettes();
    draw_block_list(kContinueGraphics[2]);
    SetM8(0);
    wram::u16(kMenuLast) = 1;
    wram::u16(kMenuFirst) = 0;
    load_a16(0);
    clear_scroll();
    insert_task(kFadeTask);
    SetM8(0);
    t.counter() = kContinueFrames;
    wram::u16(kMenuSelection + g_cpu->x) = uint16_t(ContinueChoice::Waiting);
    wram::u16(kMenuSelection + 2 + g_cpu->x) = 0;
    // The world's password, shown in the saved row.
    const uint16_t stage = wram::u16(wram::addr::CurrentStage);
    const uint16_t diff = uint16_t(stage - 0x10);
    SetFlag(FV, ((stage ^ 0x10) & (stage ^ diff) & 0x8000) != 0);
    SetFlag(FC, 0);
    const uint16_t code = uint16_t((diff & 0x70) >> 2);
    pass_pointer(kPasswordCodes);
    SetM8(0);
    uint16_t digit = 0;
    for (unsigned k = 0; k < PasswordScreen::kDigits; k++) {
        digit = PeekLong8(kPasswordCodes + code + k);
        wram::u16(kDigitWords + 2 * k) = digit;
        wram::u16(kSavedDigits + 2 * k) = digit;
    }
    g_cpu->y = uint16_t(code + PasswordScreen::kDigits - 1);
    g_cpu->a = digit;
    pass_pointer(kSavedRowTiles, 0x7C);
    pass_pointer(kSavedRowVram, 0x76);
    CallLong(kDrawDigitRow);
    insert_task(0xCC0000u | kContinueTitleCode);
    t.set_code(kContinueChooseCode);
}

void continue_fade_wait(const Task &t) {
    SetM8(0);
    t.counter() = kContinueFadeWait;
    t.set_code(kContinueFadeCode);
}

void continue_choose() {
    const Task t(g_cpu->x);
    if (fading()) return;
    if (skip_pressed()) {
        const uint16_t choice = uint16_t(wram::u16(kMenuSelection + 2 + g_cpu->x) + 1);
        wram::u16(kMenuSelection + g_cpu->x) = choice;
        g_cpu->a = choice;
        sound::send_effect(sound::Effect::MenuConfirm);
        return continue_fade_wait(t);
    }
    if (ticked_out(t.counter())) {
        load_a16(uint16_t(ContinueChoice::End));
        wram::u16(kMenuSelection + g_cpu->x) = uint16_t(ContinueChoice::End);
        return continue_fade_wait(t);
    }
    const uint16_t phase = t.counter() & kCountdownRedrawMask;
    g_cpu->a = phase;
    SetNZ16(phase);
    if (!phase) {
        const uint16_t tile = menu::draw_countdown(t.counter());
        wram::u16(0x40) = tile;   // (the draw leaves its last tile in the scratch word, and in A as a byte)
        SetM8(1);
        g_cpu->a = uint16_t(tile & 0xFF00) | uint8_t(tile >> 8);
        SetNZ8(uint8_t(tile >> 8));
        SetFlag(FC, 0);
    }
    SetM8(1);
    wram::u8(kCursorPointer + 2) = 0x7F;
    SetM8(0);
    const uint16_t cursor = add16(g_cpu->x, 0x32);
    wram::u16(kCursorPointer) = cursor;
    g_cpu->a = cursor;
    CallLong(kListCursorStep);
}

void continue_fade() {
    const Task t(g_cpu->x);
    if (!ticked_out(t.counter())) return;
    t.counter() = kContinueFadeFrames;
    g_cpu->a = kContinueFadeFrames;
    SetNZ16(kContinueFadeFrames);
    CallLong(kMusicVolume);
    insert_fade_task();
    t.set_code(kContinueLeaveCode);
}

void continue_leave() {
    const Task t(g_cpu->x);
    if (!ticked_out(t.counter())) return;
    const uint16_t choice = wram::u16(kMenuSelection + g_cpu->x);
    g_cpu->a = choice;
    SetNZ16(choice);
    bool goes_on = false;
    if (choice != uint16_t(ContinueChoice::Waiting)) {
        cmp16(choice, uint16_t(ContinueChoice::End));
        goes_on = choice != uint16_t(ContinueChoice::End);
    }
    uint16_t next = kRestartCode;
    if (goes_on) {
        wram::u16(wram::addr::Lives) = kTitleLives;
        next = kStageStartCode;
    }
    t.next_code() = next;
    SetM8(1);
    t.next_code_bank() = kCodeBank;
    g_cpu->a = uint16_t(next & 0xFF00) | kCodeBank;
    SetNZ8(kCodeBank);
}

// The sprite tasks: a position, a look and a script, then `code`.
void start_sprite(uint16_t x, uint16_t y, uint8_t look, uint32_t script, uint16_t code) {
    const Task t(g_cpu->x);
    SetM8(0);
    t.sprite_x() = x;
    t.sprite_y() = y;
    SetM8(1);
    t.sprite_flags() = look;
    pass_pointer(script);
    anim_start();
    t.set_code(code);
}

void start_script(uint32_t script, uint16_t code) {
    pass_pointer(script);
    anim_start();
    Task(g_cpu->x).set_code(code);
}

void continue_title_wait() {
    draw_frame();
    SetM8(0);
    const uint16_t choice = wram::u16(kMenuSelection);
    g_cpu->a = choice;
    SetNZ16(choice);
    if (!choice) return;
    cmp16(choice, uint16_t(ContinueChoice::End));
    if (choice == uint16_t(ContinueChoice::End)) start_script(kEndScript, kAnswerEndCode);
    else start_script(kContinueScript, kAnswerContinueCode);
}

// sec; sbc on the sprite's y: the new y (C and V as the subtraction leaves them).
uint16_t sprite_rise(const Task &t, uint16_t by) {
    SetM8(0);
    const uint16_t y = t.sprite_y();
    const uint16_t to = uint16_t(y - by);
    SetFlag(FC, y >= by);
    SetFlag(FV, ((y ^ by) & (y ^ to) & 0x8000) != 0);
    SetNZ16(to);
    t.sprite_y() = to;
    g_cpu->a = to;
    return to;
}

void continue_answer() {
    draw_frame();
    if (!GetFlag(FC)) return;
    pass_pointer(kRiseScript);
    anim_start();
    const Task t(g_cpu->x);
    sprite_rise(t, kRiseFirst);
    t.set_code(kAnswerRiseCode);
}

// True when the task ended (a jump to CC:78B5).
bool continue_rise() {
    draw_frame();
    const Task t(g_cpu->x);
    const uint16_t y = sprite_rise(t, kRiseStep);
    if (!(y & 0x8000)) return false;
    cmp16(y, kRiseGone);
    if (y >= kRiseGone) return false;
    JumpLong(kDeleteTask);
    return true;
}

}  // namespace
}  // namespace scenes

extern "C" void Scenes_ContinueOpen(void) { scenes::continue_open(); Ret_RTL(); }
extern "C" void Scenes_ContinueChoose(void) { scenes::continue_choose(); Ret_RTL(); }
extern "C" void Scenes_ContinueFade(void) { scenes::continue_fade(); Ret_RTL(); }
extern "C" void Scenes_ContinueLeave(void) { scenes::continue_leave(); Ret_RTL(); }
extern "C" void Scenes_ContinueTitle(void) {
    scenes::start_sprite(scenes::kTitleX, scenes::kTitleY, scenes::kTitleLook, scenes::kTitleScript, scenes::kContinueWaitCode);
    Ret_RTL();
}
extern "C" void Scenes_ContinueTitleWait(void) { scenes::continue_title_wait(); Ret_RTL(); }
extern "C" void Scenes_ContinueAnswer(void) { scenes::continue_answer(); Ret_RTL(); }
extern "C" void Scenes_ContinueRise(void) { if (!scenes::continue_rise()) Ret_RTL(); }

// --- a battle without a winner (CC:4677-48DE) -------------------------------------------------------
//
// When a battle ends with no winner ($7E5C3E = $FFFF, CC:2802) the game shows the "draw" screen: four
// bombers that turn and fly off; then the same battle is played again (CC:26FC). Names, from the asm:
//   CC:4677 TieOpen          music 2, the graphics, the fade in, the four bomber tasks, the players' panels
//                            (CC:2C91; CC:2C6A colours them for a team battle)
//   CC:474E TieWait          320 frames (Start/A cuts them short once 48 have run), then music down, fade
//   CC:47AE TieLeave         when the fade has run: the battle again
//   CC:47CE 47F1 4812 4833   the bombers: x $50 $70 $90 $B0, speed -1.25 / +1.25 px; CC:4852 their start
//   CC:487E TieBomberTurn    when the stand animation ends: flying left or right
//   CC:48BD TieBomberFly     128 frames of flight, then the task ends (CC:78B5)
namespace scenes {
namespace {

constexpr uint8_t kTieMusic = 2;
constexpr uint32_t kTieGraphics[3] = { 0xCC6F2C, 0xCC6EFC, 0xCC48F4 };
constexpr uint16_t kTieFrames = 0x0140, kTieSkipBelow = 0x0110, kTieFadeFrames = 0x20;
constexpr uint16_t kTieBomberCodes[] = { 0x47CE, 0x47F1, 0x4812, 0x4833 };
constexpr uint16_t kTieWaitCode = 0x474E, kTieLeaveCode = 0x47AE, kStageRestartCode = 0x26FC,
                   kBomberTurnCode = 0x487E, kBomberFlyCode = 0x48BD;
constexpr uint32_t kPlayerPanels = 0xCC2C91, kTeamColours = 0xCC2C6A;
constexpr uint16_t kTeamBattle = 0x2000;              // in the saved game mode
constexpr uint32_t kBomberStandScript = 0xC6F2EB, kBomberFlyRightScript = 0xC6F2CA, kBomberFlyLeftScript = 0xC6F2F0;
constexpr uint16_t kBomberY = 0xA0, kBomberFlyFrames = 0x80;
constexpr uint16_t kBomberSpeed = 0x30, kBomberFramesLeft = 0x32;   // fields of the bomber's record

// The next screen of the scheduler (+$3C), with the registers `rep; lda #code; sta; sep; lda #$CC; sta` leave.
void hand_over(const Task &t, uint16_t code) {
    SetM8(0);
    t.next_code() = code;
    SetM8(1);
    t.next_code_bank() = kCodeBank;
    g_cpu->a = uint16_t(code & 0xFF00) | kCodeBank;
    SetNZ8(kCodeBank);
}

// The saved game mode, loaded and tested for a team battle (Z as `bit #$2000` leaves it).
bool team_battle() {
    SetM8(0);
    const uint16_t mode = wram::u16(kSavedGameMode);
    g_cpu->a = mode;
    SetNZ16(mode);
    SetFlag(FZ, !(mode & kTeamBattle));
    return mode & kTeamBattle;
}

void tie_open() {
    const Task t(g_cpu->x);
    play_music(kStorySongPack, kTieMusic);
    CallLong(kScreenOff);
    load_scene_graphics(kTieGraphics);
    insert_task(kFadeTask);
    SetM8(0);
    t.counter() = kTieFrames;
    for (const uint16_t code : kTieBomberCodes) insert_task(0xCC0000u | code);
    CallLong(kPlayerPanels);
    if (team_battle()) CallLong(kTeamColours);
    t.set_code(kTieWaitCode);
}

void tie_wait() {
    const Task t(g_cpu->x);
    if (fading()) return;
    SetM8(0);
    const uint16_t left = t.counter();
    g_cpu->a = left;
    cmp16(left, kTieSkipBelow);
    if (left < kTieSkipBelow && skip_pressed()) {
        t.counter() = 1;
        load_a16(1);
    }
    if (!ticked_out(t.counter())) return;
    t.counter() = kTieFadeFrames;
    load_a16(kTieFadeFrames);
    CallLong(kMusicVolume);
    insert_fade_task();
    t.set_code(kTieLeaveCode);
}

void tie_leave() {
    const Task t(g_cpu->x);
    if (!ticked_out(t.counter())) return;
    hand_over(t, kStageRestartCode);
}

void tie_bomber(uint16_t x, uint16_t speed, uint8_t look) {
    const Task t(g_cpu->x);
    SetM8(0);
    t.sprite_x() = x;
    t.sprite_y() = kBomberY;
    t.field16(kBomberSpeed) = speed;
    SetM8(1);
    t.sprite_flags() = look;
    SetM8(0);
    t.field16(kBomberFramesLeft) = kBomberFlyFrames;
    start_script(kBomberStandScript, kBomberTurnCode);
}

void tie_bomber_turn() {
    draw_frame();
    if (!GetFlag(FC)) return;
    const Task t(g_cpu->x);
    pass_pointer(kBomberFlyRightScript);
    SetM8(0);
    const uint16_t speed = t.field16(kBomberSpeed);
    g_cpu->a = speed;
    SetNZ16(speed);
    if (speed & 0x8000) pass_pointer(kBomberFlyLeftScript);
    anim_start();
    t.set_code(kBomberFlyCode);
}

// True when the task ended (a jump to CC:78B5).
bool tie_bomber_fly() {
    const Task t(g_cpu->x);
    SetM8(0);
    menu::leave_moved(menu::TaskPosition(g_cpu->x).move_x(t.field16(kBomberSpeed)));
    draw_frame();
    if (!ticked_out(t.field16(kBomberFramesLeft))) return false;
    JumpLong(kDeleteTask);
    return true;
}

}  // namespace
}  // namespace scenes

extern "C" void Scenes_TieOpen(void) { scenes::tie_open(); Ret_RTL(); }
extern "C" void Scenes_TieWait(void) { scenes::tie_wait(); Ret_RTL(); }
extern "C" void Scenes_TieLeave(void) { scenes::tie_leave(); Ret_RTL(); }
extern "C" void Scenes_TieBomber1(void) { scenes::tie_bomber(0x50, 0xFEC0, 0x30); Ret_RTL(); }
extern "C" void Scenes_TieBomber2(void) { scenes::tie_bomber(0x70, 0xFEC0, 0x34); Ret_RTL(); }
extern "C" void Scenes_TieBomber3(void) { scenes::tie_bomber(0x90, 0x0140, 0x38); Ret_RTL(); }
extern "C" void Scenes_TieBomber4(void) { scenes::tie_bomber(0xB0, 0x0140, 0x3C); Ret_RTL(); }
extern "C" void Scenes_TieBomberTurn(void) { scenes::tie_bomber_turn(); Ret_RTL(); }
extern "C" void Scenes_TieBomberFly(void) { if (!scenes::tie_bomber_fly()) Ret_RTL(); }

// --- the battle results (CC:4904-5212) --------------------------------------------------------------
//
// After a battle with a winner ($7E5C3E = the winning player, CC:27C2) the results screen: the winner flies up,
// its trophy is added, every player's trophies ($7E5E66, one word each) are drawn. When the winner has the
// trophies the match needs ($7E5C5A) the champion screen follows (CC:5213), else the next battle (CC:26FC).
// Names, from the asm:
//   CC:4904 / 49EB ResultsOpenTeam / ResultsOpen   the graphics, the winner and trophy tasks, the four panels
//   CC:4ACD ResultsTally       when every player has a trophy: a line of tiles (CC:4B72 draws a pair)
//   CC:4BB8 (all_have_trophies) $7F402A = 1 when all four players have one
//   CC:4BE7 ResultsWait        the backdrop scrolls; 320 frames (Start/A after 48), then fade, music down
//   CC:4C5B ResultsLeave       the winner's trophy is counted; champion or the next battle
//   CC:4D16 WinnerOpen         the winner's bomber: where its new trophy goes (tables CC:4E2B/4E33/4E3B)
//   CC:4E43 / 4EB5 WinnerRise / WinnerFall   it flies (sparks every second frame), then falls onto the place
//   CC:4F2A TrophiesOpen       CC:4F72 / 4FAD draw the trophies (team / single battle) with CC:5032 (TrophiesDraw)
//   CC:5062 Spark              a spark beside the winner; CC:50B1 50C3 50D5 its animation, then it ends
//   CC:50E0 5100 512F 515E     the players' panels; CC:518B the winner's raised
//   CC:51E6 (accelerate)       the speed +$2E grows by +$2C, at most 7 px a frame either way
namespace scenes {
namespace {

constexpr uint32_t kResultsBanks = 0xCC6EEA, kResultsPalettes = 0xCC6EBA;
constexpr uint32_t kResultsBlocksTeam = 0xCC4CF7, kResultsBlocks = 0xCC4CD8;
constexpr uint32_t kResultsScrollY = 0x7F4028, kBackdropScroll = 0x7F4026;
constexpr uint16_t kResultsScrollTop = 0x30;
constexpr uint32_t kAllHaveTrophies = 0x7F402A;
constexpr uint32_t kTrophies = 0x7E5E66;              // a word per player
constexpr uint32_t kWinner = 0x7E5C3E, kTrophiesToWin = 0x7E5C5A;
constexpr uint32_t kTrophyCounters = 0xCC28F0;        // a pointer per player to its trophy word
constexpr uint16_t kResultsFrames = 0x0140, kResultsSkipBelow = 0x0110, kResultsFadeFrames = 0x20;
constexpr uint16_t kResultsTasks[] = { 0x4D16, 0x4F2A };
constexpr uint16_t kPanelTasks[] = { 0x50E0, 0x5100, 0x512F, 0x515E };
constexpr uint16_t kResultsWaitCode = 0x4BE7, kResultsLeaveCode = 0x4C5B, kChampionCode = 0x5213,
                   kWinnerRiseCode = 0x4E43, kWinnerFallCode = 0x4EB5, kWinnerLandedCode = 0x4F25,
                   kTrophiesCode = 0x4FAD, kTrophiesTeamCode = 0x4F72, kSparkCode = 0x5062,
                   kSparkRunCodes[3] = { 0x50B1, 0x50C3, 0x50D5 }, kPanelCode = 0x51E1;
constexpr uint32_t kResultsPanels = 0xCC292B, kResultsNamesTeam = 0xCC2AB3, kResultsNames = 0xCC2ADA;
constexpr uint32_t kTallyTiles = 0xCC9575;
struct TallyPair { uint16_t vram; uint8_t tile; };
constexpr TallyPair kTally[] = { { 0x4044, 0x95 }, { 0x4064, 0x97 }, { 0x4084, 0x99 }, { 0x40A4, 0x97 }, { 0x40C4, 0x99 },
                                 { 0x40E4, 0x97 }, { 0x4104, 0x99 }, { 0x4124, 0x97 }, { 0x4144, 0x9B } };
constexpr uint32_t kWinnerX = 0xCC4E2B, kWinnerY = 0xCC4E33, kWinnerFrames = 0xCC4E3B;
constexpr uint16_t kTrophySpacing = 0x20;
constexpr uint32_t kWinnerScript = 0xC77D06, kWinnerLandScript = 0xC77D0B, kSparkScript = 0xC77D24;
constexpr uint32_t kPanelScript = 0xC77CE4, kPanelWinnerScript = 0xC77CFD;
constexpr uint8_t kWinnerLook = 0x30, kSparkLook = 0x30;
constexpr uint16_t kWinnerPull = 0x20, kWinnerFallSpeed = 0xFE00, kWinnerFallFrames = 0x20, kWinnerDrift = 0xFF40;
constexpr uint16_t kSpeedMax = 0x0700, kSpeedMin = 0xF900;
constexpr uint16_t kPanelY = 0xC0, kPanelRaise = 8;
constexpr uint16_t kAccel = 0x2C, kSpeed = 0x2E;      // fields of the winner's record

uint16_t winner() { return wram::u16(kWinner); }

// CC:4B72: two tiles of the tally line at `vram` ($42), `tile` and the next ($44).
void draw_tally_pair() {
    SetM8(1);
    vram_address(wram::u16(0x42));
    SetM8(0);
    const uint8_t tile = wram::u8(0x44);
    vram_tile(PeekLong16(kTallyTiles + 2u * tile));
    SetM8(0);
    vram_tile(PeekLong16(kTallyTiles + 2u * uint8_t(wram::u16(0x44) + 1)));
    SetFlag(FC, 0);
    SetNZ16(g_cpu->x);    // plx
}

// CC:4BB8
void count_all_have_trophies() {
    SetM8(0);
    wram::u16(kAllHaveTrophies) = 0;
    for (unsigned player = 0; player < kPlayers; player++) {
        const uint16_t n = wram::u16(kTrophies + 2 * player);
        g_cpu->a = n;
        SetNZ16(n);
        if (!n) return;
    }
    wram::u16(kAllHaveTrophies) = 1;
    g_cpu->a = 1;
    SetNZ16(1);
}

}  // namespace

// CC:4ACD
void results_tally() {
    count_all_have_trophies();
    SetM8(0);
    const uint16_t all = wram::u16(kAllHaveTrophies);
    g_cpu->a = all;
    SetNZ16(all);
    if (!all) return;
    SetM8(1);
    vram_reg(kVramIncrementReg, kVramIncrementOnHighByte);
    for (const TallyPair &p : kTally) {
        SetM8(0);
        wram::u16(0x42) = p.vram;
        wram::u16(0x44) = p.tile;
        draw_tally_pair();
    }
}

namespace {

void results_open(bool team) {
    const Task t(g_cpu->x);
    CallLong(kScreenOff);
    const uint32_t graphics[3] = { kResultsBanks, kResultsPalettes, team ? kResultsBlocksTeam : kResultsBlocks };
    load_scene_graphics(graphics);
    SetM8(0);
    wram::u16(kResultsScrollY) = kResultsScrollTop;
    insert_task(kFadeTask);
    SetM8(0);
    t.counter() = kResultsFrames;
    for (const uint16_t code : kResultsTasks) insert_task(0xCC0000u | code);
    if (team) {
        load_a16(0);
        wram::u16(kAllHaveTrophies) = 0;
    } else {
        results_tally();
    }
    for (const uint16_t code : kPanelTasks) insert_task(0xCC0000u | code);
    CallLong(kResultsPanels);
    CallLong(team ? kResultsNamesTeam : kResultsNames);
    t.set_code(kResultsWaitCode);
}

// Every fourth frame the backdrop scrolls a line.
void scroll_backdrop() {
    SetM8(0);
    const uint16_t phase = wram::u16(kFrame) & 3;
    g_cpu->a = phase;
    SetNZ16(phase);
    if (phase) return;
    const uint16_t y = uint16_t(wram::u16(kBackdropScroll) + 1);
    wram::u16(kBackdropScroll) = y;
    g_cpu->a = y;
    SetNZ16(y);
}

void results_wait() {
    const Task t(g_cpu->x);
    scroll_backdrop();
    if (fading()) return;
    SetM8(0);
    const uint16_t left = t.counter();
    g_cpu->a = left;
    cmp16(left, kResultsSkipBelow);
    if (left < kResultsSkipBelow && skip_pressed()) {
        t.counter() = 1;
        load_a16(1);
    }
    if (!ticked_out(t.counter())) return;
    t.counter() = kResultsFadeFrames;
    load_a16(kResultsFadeFrames);
    insert_fade_task();
    CallLong(kMusicVolume);
    t.set_code(kResultsLeaveCode);
}

// The address of the winner's trophy word, as the routines find it: `y = 3 * (winner & 3)` through the
// table at CC:28F0 into [$6D] (Y left at the second read).
uint32_t winner_trophies() {
    SetM8(0);
    const uint16_t slot = winner() & 3;
    wram::u16(0x40) = slot;
    const uint16_t entry = add16(uint16_t(slot << 1), slot);
    pass_pointer(kTrophyCounters);
    SetM8(0);
    wram::u16(0x6D) = PeekLong16(kTrophyCounters + entry);
    const uint16_t high = PeekLong16(kTrophyCounters + entry + 1);
    wram::u16(0x6E) = high;
    g_cpu->y = uint16_t(entry + 1);
    return wram::ptr24(0x6D);
}

void results_leave() {
    const Task t(g_cpu->x);
    scroll_backdrop();
    if (!ticked_out(t.counter())) return;
    const uint32_t trophies = winner_trophies();
    const uint16_t count = uint16_t(PeekLong16(trophies) + 1);
    WriteLong16(trophies, count);
    g_cpu->a = count;
    cmp16(count, wram::u16(kTrophiesToWin));
    if (count < wram::u16(kTrophiesToWin)) return hand_over(t, kStageRestartCode);
    clear_tasks();
    t.set_code(kChampionCode);
}

// The index into the winner tables: the player (team battle: its team, 1 or 2), times two; C as `asl` leaves it.
uint16_t winner_entry() {
    SetM8(0);
    uint16_t entry = uint16_t((winner() & 3) << 1);
    g_cpu->y = entry;
    if (team_battle()) entry = uint16_t(((winner() & 1) + 1) << 1);
    g_cpu->a = entry;
    g_cpu->y = entry;
    SetNZ16(entry);
    SetFlag(FC, 0);
    return entry;
}

uint16_t winner_table(uint32_t table) {
    const uint16_t entry = winner_entry();
    pass_pointer(table);
    SetM8(0);
    const uint16_t v = PeekLong16(table + entry);
    g_cpu->a = v;
    SetNZ16(v);
    return v;
}

void winner_open() {
    const Task t(g_cpu->x);
    const uint16_t trophies = PeekLong16(winner_trophies());
    t.sprite_x() = uint16_t((trophies & 7) << 5);
    const uint16_t dx = winner_table(kWinnerX);
    t.sprite_x() = add16(dx, t.sprite_x());
    const bool v = GetFlag(FV);
    t.counter() = winner_table(kWinnerFrames);
    t.sprite_y() = winner_table(kWinnerY);
    SetFlag(FV, v);
    SetM8(1);
    t.sprite_flags() = kWinnerLook;
    SetM8(0);
    t.field16(kAccel) = kWinnerPull;
    t.field16(kSpeed) = 0;
    start_script(kWinnerScript, kWinnerRiseCode);
}

}  // namespace

// CC:51E6
void accelerate() {
    const Task t(g_cpu->x);
    SetM8(0);
    const uint16_t speed = add16(t.field16(kAccel), t.field16(kSpeed));
    t.field16(kSpeed) = speed;
    g_cpu->a = speed;
    if (speed & 0x8000) {
        cmp16(speed, kSpeedMin);
        if (speed >= kSpeedMin) return;
        t.field16(kSpeed) = kSpeedMin;
        load_a16(kSpeedMin);
    } else {
        cmp16(speed, kSpeedMax);
        if (speed < kSpeedMax) return;
        t.field16(kSpeed) = kSpeedMax;
        load_a16(kSpeedMax);
    }
}

namespace {

// One frame of the winner's flight; true when its counter ran out.
bool winner_fly() {
    const Task t(g_cpu->x);
    SetM8(0);
    const uint16_t phase = wram::u16(kFrame) & 1;
    g_cpu->a = phase;
    SetNZ16(phase);
    if (!phase) insert_task(0xCC0000u | kSparkCode);
    accelerate();
    SetM8(0);
    const menu::TaskPosition position(g_cpu->x);
    menu::leave_moved(position.move_y(t.field16(kSpeed)));
    menu::leave_moved(position.move_x(kWinnerDrift));
    draw_frame();
    return ticked_out(t.counter());
}

void winner_rise() {
    if (!winner_fly()) return;
    const Task t(g_cpu->x);
    t.field16(kAccel) = kWinnerPull;
    t.field16(kSpeed) = kWinnerFallSpeed;
    t.counter() = kWinnerFallFrames;
    g_cpu->a = kWinnerFallFrames;
    t.set_code(kWinnerFallCode);
}

void winner_fall() {
    if (!winner_fly()) return;
    pass_pointer(kWinnerLandScript);
    anim_start();
    sound::send_effect(sound::Effect::CueRecordStart);
    Task(g_cpu->x).set_code(kWinnerLandedCode);
}

void trophies_open() {
    const Task t(g_cpu->x);
    SetM8(1);
    t.sprite_flags() = kWinnerLook;
    start_script(kWinnerScript, kTrophiesCode);
    if (team_battle()) t.set_code(kTrophiesTeamCode);
}

// CC:5032: the player's trophies ([$6A]) in a row from the record's x; with every player holding one
// ($7F402A) the first place is left out.
void trophies_draw() {
    const Task t(g_cpu->x);
    SetM8(0);
    const uint16_t count = PeekLong16(wram::ptr24(0x6A));
    g_cpu->a = count;
    SetNZ16(count);
    if (!count) return;
    wram::u16(0x40) = count;
    const uint16_t skip = wram::u16(kAllHaveTrophies);
    g_cpu->a = skip;
    SetNZ16(skip);
    bool draw = !skip;
    for (;;) {
        if (draw) {
            SetM8(0);
            const uint16_t left = wram::u16(0x40);
            push16(left);
            scene_task::leave_pieces(scene_task::Animation(g_cpu->x).draw_pieces());
            SetM8(0);
            const uint16_t back = pull16();
            g_cpu->a = back;
            wram::u16(0x40) = back;
        }
        draw = true;
        SetM8(0);
        t.sprite_x() = add16(kTrophySpacing, t.sprite_x());
        g_cpu->a = t.sprite_x();
        const uint16_t left = uint16_t(wram::u16(0x40) - 1);
        wram::u16(0x40) = left;
        SetNZ16(left);
        if (!left) return;
    }
}

void trophy_row(uint32_t trophies, uint16_t x, uint16_t y, bool bytes) {
    const Task t(g_cpu->x);
    pass_pointer(trophies);
    if (bytes) {
        // (the team rows store only the low bytes)
        t.field8(0x11) = uint8_t(x);
        t.field8(0x14) = uint8_t(y);
        g_cpu->a = uint16_t(g_cpu->a & 0xFF00) | uint8_t(y);
        SetNZ8(uint8_t(y));
    } else {
        SetM8(0);
        t.sprite_x() = x;
        t.sprite_y() = y;
        g_cpu->a = y;
        SetNZ16(y);
    }
    trophies_draw();
}

void trophies_team() {
    trophy_row(kTrophies, 0x4C, 0x58, true);
    trophy_row(kTrophies + 2, 0x4C, 0x78, true);
}

void trophies_single() {
    for (unsigned player = 0; player < kPlayers; player++) trophy_row(kTrophies + 2 * player, 0x4C, uint16_t(0x38 + 0x20 * player), false);
}

void spark_open() {
    const Task t(g_cpu->x);
    SetM8(0);
    const uint16_t spread = uint16_t((g_cpu->x & 0xC0) >> 4);
    const uint16_t d = uint16_t(spread - 2);
    SetFlag(FC, spread >= 2);
    wram::u16(0x40) = d;
    t.sprite_x() = add16(d, t.sprite_x());
    t.sprite_y() = add16(d, t.sprite_y());
    SetM8(1);
    t.sprite_flags() = kSparkLook;
    start_script(kSparkScript, kSparkRunCodes[0]);
}

// True when the spark ended (a jump to CC:78B5).
bool spark_last() {
    draw_frame();
    if (!GetFlag(FC)) return false;
    JumpLong(kDeleteTask);
    return true;
}

// The panels: `slot` is the player the panel stands for; in a team battle `team_slot` (kNoTeamSlot: the
// first panel, which does not look) is the team instead.
constexpr uint8_t kNoTeamSlot = 0xFF;
void panel_open(uint16_t x, uint8_t look, uint8_t slot, uint8_t team_slot) {
    const Task t(g_cpu->x);
    SetM8(0);
    t.sprite_x() = x;
    t.sprite_y() = kPanelY;
    SetM8(1);
    t.sprite_flags() = look;
    g_cpu->a = (g_cpu->a & 0xFF00) | slot;
    SetNZ8(slot);
    wram::u8(0x40) = slot;
    if (team_slot != kNoTeamSlot && team_battle()) {
        SetM8(1);
        g_cpu->a = (g_cpu->a & 0xFF00) | team_slot;
        SetNZ8(team_slot);
        wram::u8(0x40) = team_slot;
    }
    SetM8(0);
    const uint16_t mine = wram::u16(0x40) & 3;
    push16(mine);
    pass_pointer(kPanelScript);
    SetM8(0);
    const uint16_t won = winner() & 3;
    wram::u16(0x40) = won;
    const uint16_t back = pull16();
    g_cpu->a = back;
    cmp16(back, won);
    if (back == won) {
        pass_pointer(kPanelWinnerScript);
        SetM8(0);
        t.sprite_y() = add16(t.sprite_y(), kPanelRaise);
        g_cpu->a = t.sprite_y();
    }
    anim_start();
    t.set_code(kPanelCode);
}

}  // namespace
}  // namespace scenes

extern "C" void Scenes_ResultsOpenTeam(void) { scenes::results_open(true); Ret_RTL(); }
extern "C" void Scenes_ResultsOpen(void) { scenes::results_open(false); Ret_RTL(); }
extern "C" void Scenes_ResultsTally(void) { scenes::results_tally(); Ret_RTL(); }
extern "C" void Scenes_TallyPair(void) {
    const uint16_t x = g_cpu->x;
    scenes::draw_tally_pair();
    g_cpu->x = x;
    Ret_RTL();
}
extern "C" void Scenes_CountAllTrophies(void) { scenes::count_all_have_trophies(); Ret_RTL(); }
extern "C" void Scenes_ResultsWait(void) { scenes::results_wait(); Ret_RTL(); }
extern "C" void Scenes_ResultsLeave(void) { scenes::results_leave(); Ret_RTL(); }
extern "C" void Scenes_WinnerOpen(void) { scenes::winner_open(); Ret_RTL(); }
extern "C" void Scenes_WinnerRise(void) { scenes::winner_rise(); Ret_RTL(); }
extern "C" void Scenes_WinnerFall(void) { scenes::winner_fall(); Ret_RTL(); }
extern "C" void Scenes_TrophiesOpen(void) { scenes::trophies_open(); Ret_RTL(); }
extern "C" void Scenes_TrophiesTeam(void) { scenes::trophies_team(); Ret_RTL(); }
extern "C" void Scenes_TrophiesSingle(void) { scenes::trophies_single(); Ret_RTL(); }
extern "C" void Scenes_TrophiesDraw(void) { scenes::trophies_draw(); Ret_RTL(); }
extern "C" void Scenes_SparkOpen(void) { scenes::spark_open(); Ret_RTL(); }
extern "C" void Scenes_SparkRun1(void) { scenes::Task(g_cpu->x).set_code(scenes::kSparkRunCodes[1]); Ret_RTL(); }
extern "C" void Scenes_SparkRun2(void) { scenes::Task(g_cpu->x).set_code(scenes::kSparkRunCodes[2]); Ret_RTL(); }
extern "C" void Scenes_SparkLast(void) { if (!scenes::spark_last()) Ret_RTL(); }
extern "C" void Scenes_Panel1(void) { scenes::panel_open(0x38, 0x31, 0, scenes::kNoTeamSlot); Ret_RTL(); }
extern "C" void Scenes_Panel2(void) { scenes::panel_open(0x68, 0x33, 1, 0); Ret_RTL(); }
extern "C" void Scenes_Panel3(void) { scenes::panel_open(0x98, 0x35, 2, 1); Ret_RTL(); }
extern "C" void Scenes_Panel4(void) { scenes::panel_open(0xC8, 0x37, 3, 1); Ret_RTL(); }
extern "C" void Scenes_Accelerate(void) { scenes::accelerate(); Ret_RTL(); }

// --- the champion (CC:5213-5A60) --------------------------------------------------------------------
//
// The player (or team) that has won the match: the champion screen, its banner spelt out a column a frame,
// confetti, the four bombers cheering or sulking. Then the lottery (CC:5B0E, when $7E5C5C is set) or the
// battle menu (CC:1D6E). Names, from the asm:
//   CC:5213 ChampionOpen        music, graphics, 24 confetti tasks, the bombers, the fade in; the backdrop's
//                               animation is a script of VRAM copies at CC:5661 (+$10)
//   CC:537E ChampionPlay        the script runs (CC:556B) until it reaches its long wait; Start/A leaves
//   CC:53CC ChampionShow        the banner (CC:5466); 448 frames or Start/A, then fade, music down
//   CC:5420 ChampionLeave       the lottery or the battle menu
//   CC:5466 (banner_step)       a column of the banner each second frame: five blank ones, then 17 of letters
//   CC:556B (script_step)       the backdrop script: wait N frames / copy two tile rows (CC:55F4) / restart
//   CC:56AC ChampionCheer       the crowd's sound every 128 frames, the fanfare at random
//   CC:5727 5762 579B 57D4      the bombers; CC:580D (single battle) / 5895 (team) pick cheering or sulking
//   CC:5957 / 59F1 Confetti     a piece of confetti in the champion's colour, falling and swaying
namespace scenes {
namespace {

constexpr uint32_t kChampionSongPack = 0xC3A2F7;
constexpr uint8_t kChampionMusic = 1;
constexpr uint32_t kChampionBanks = 0xCC7012, kChampionMap = 0xC4AAB3, kChampionPalettes = 0xCC6FE2,
                   kChampionBlocks = 0xCC6FD2;
constexpr uint32_t kChampionPanels = 0xCC2BA8;
constexpr uint16_t kChampionScroll = 8, kConfettiPerBatch = 0x0C;
constexpr uint16_t kChampionTasks[] = { 0x5727, 0x5762, 0x579B, 0x57D4, 0x56AC };
constexpr uint16_t kConfettiCode = 0x5957, kConfettiFallCode = 0x59F1;
constexpr uint16_t kChampionShowFrames = 0x01C0, kChampionScriptEnd = 0x0FFC, kChampionFadeFrames = 0x20;
constexpr uint16_t kChampionScript = 0x5661;
constexpr uint16_t kChampionPlayCode = 0x537E, kChampionShowCode = 0x53CC, kChampionLeaveCode = 0x5420,
                   kLotteryCode = 0x5B0E, kBattleMenuCode2 = 0x1D6E, kSingleBomberCode = 0x5890, kTeamBomberCode = 0x593A;
constexpr uint32_t kLotteryWon = 0x7E5C5C;
constexpr uint32_t kBannerBlank = 0xCC5557, kBannerLetters = 0xCAE6F4, kBannerLetterTiles = 0xCAE8F4;
constexpr uint16_t kBannerBlankColumns = 5, kBannerColumns = 0x11, kBannerVram = 0x4000, kBannerRowStep = 0x10,
                   kBannerRows = 0x80;
constexpr uint16_t kTilePaletteBits = 0x1C00;
constexpr uint16_t kScriptCopyBytes = 0x40;
constexpr uint32_t kCheerRandom = 0xCC5A92;
constexpr uint32_t kCheerScript = 0xC6EF2E, kCheerLeftScript = 0xC6F12A, kSulkAfterScript = 0xC6EF9C,
                   kSulkBeforeScript = 0xC6EF7B;
constexpr uint32_t kConfettiScripts = 0xCC593F;
constexpr uint16_t kConfettiFall = 0x0380, kConfettiBottom = 0xE0;
constexpr uint32_t kDmaParams = 0x4300, kDmaStart = 0x420B;
constexpr uint32_t kMusicFade = 0xCC8182;

// The fields the champion's tasks keep.
constexpr uint16_t kWait = 0x30, kStep = 0x32, kColumn = 0x34, kRow = 0x36;   // banner / script
constexpr uint16_t kScriptPointer = 0x10;
// the bombers' x shift beside the champion: standing after it (its player or team number is higher) / before it
constexpr uint16_t kShiftAfter = 0x30, kShiftBefore = 0x32;

uint16_t random_word() {
    CallLong(kCheerRandom);
    return g_cpu->a;
}

// `and #mask` on A (16 bits), with N/Z.
uint16_t and16(uint16_t v, uint16_t mask) {
    SetM8(0);
    const uint16_t r = v & mask;
    g_cpu->a = r;
    SetNZ16(r);
    return r;
}

void insert_confetti(const Task &t) {
    SetM8(0);
    t.counter() = kConfettiPerBatch;
    for (;;) {
        insert_task(0xCC0000u | kConfettiCode);
        if (ticked_out(t.counter())) return;
    }
}

void champion_open() {
    const Task t(g_cpu->x);
    play_music(kChampionSongPack, kChampionMusic);
    CallLong(kMusicFade);
    CallLong(kScreenOff);
    pass_pointer(kChampionBanks, 0x70);
    load_banks();
    pass_pointer(kChampionMap, 0x6D);
    CallLong(kUnpackRuns);
    pass_pointer(kChampionPalettes, 0x70);
    load_palettes();
    draw_block_list(kChampionBlocks, true);
    clear_scroll();
    SetM8(0);
    wram::u16(kLayerScrollX) = kChampionScroll;
    wram::u16(kBackdropScroll) = kChampionScroll;
    CallLong(kChampionPanels);
    CallLong(kPlayerPanels);
    insert_confetti(t);
    for (const uint16_t code : kChampionTasks) insert_task(0xCC0000u | code);
    insert_confetti(t);
    insert_task(kFadeTask);
    SetM8(0);
    t.field16(0x22) = kChampionShowFrames;
    t.field16(kScriptPointer) = kChampionScript;
    SetM8(1);
    t.field8(kScriptPointer + 2) = kCodeBank;
    load_a16(0);
    t.field16(kWait) = 0;
    t.field16(kStep) = 0;
    t.set_code(kChampionPlayCode);
}

}  // namespace

// CC:55F4: two DMA copies of [$44] bytes to VRAM: [$6A] to the word address $42, and the bytes 512 on to
// the row after it ($42 + 256).
void copy_tile_rows() {
    SetM8(1);
    auto reg = [](uint32_t r, uint8_t v) { WriteLong8(uint32_t(g_cpu->db) << 16 | r, v); };
    reg(kVramIncrementReg, kVramIncrementOnHighByte);
    wram::u8(0x40) = 0x01;       // DMA mode: two registers, one write each
    wram::u8(0x41) = 0x18;       // to $2118
    for (unsigned half = 0; half < 2; half++) {
        if (half == 0) {
            reg(kDmaParams, wram::u8(0x40));
            reg(kDmaParams + 1, wram::u8(0x41));
        }
        reg(kVramAddressReg, wram::u8(0x42));
        reg(kVramAddressReg + 1, uint8_t(wram::u8(0x43) + half));
        reg(kDmaParams + 2, wram::u8(0x6A));
        reg(kDmaParams + 3, uint8_t(wram::u8(0x6B) + 2 * half));
        reg(kDmaParams + 4, wram::u8(0x6C));
        reg(kDmaParams + 5, wram::u8(0x44));
        reg(kDmaParams + 6, wram::u8(0x45));
        reg(kDmaStart, 0x01);
    }
    g_cpu->a = uint16_t(g_cpu->a & 0xFF00) | 0x01;
    SetNZ8(0x01);
}

// CC:556B (CC:555E restarts it): one frame of the backdrop script at [+$10] + [+$30]. Entries of 3 bytes:
// a word and a kind (0: wait the word's frames, 1: back to the start, else the bank of a copy's entry).
void script_step() {
    const Task t(g_cpu->x);
    for (;;) {
        SetM8(0);
        const uint16_t wait = t.field16(kStep);
        g_cpu->a = wait;
        SetNZ16(wait);
        if (wait) break;
        const uint16_t at = add16(t.field16(kWait), t.field16(kScriptPointer));
        wram::u16(0x6A) = at;
        SetM8(1);
        wram::u8(0x6C) = t.field8(kScriptPointer + 2);
        SetM8(0);
        const uint16_t word = PeekLong16(wram::ptr24(0x6A));
        wram::u16(0x6D) = word;
        wram::u16(0x6A) = uint16_t(at + 2);
        SetM8(1);
        const uint8_t kind = PeekLong8(wram::ptr24(0x6A));
        wram::u8(0x6F) = kind;
        g_cpu->a = uint16_t(word & 0xFF00) | kind;
        SetFlag(FC, 1);
        SetNZ8(kind);
        if (kind == 0) {
            SetM8(0);
            t.field16(kStep) = word;
            g_cpu->a = word;
            break;
        }
        SetNZ8(uint8_t(kind - 1));
        if (kind == 1) {
            SetM8(0);
            load_a16(0);
            t.field16(kWait) = 0;
            t.field16(kStep) = 0;
            continue;
        }
        // a copy: [$6D] holds the source (3 bytes) and the VRAM word address
        SetM8(0);
        const uint32_t entry = wram::ptr24(0x6D);
        wram::u16(0x6A) = PeekLong16(entry);
        SetM8(1);
        wram::u8(0x6C) = PeekLong8(entry + 2);
        SetM8(0);
        g_cpu->y = 3;
        wram::u16(0x42) = PeekLong16(entry + 3);
        wram::u16(0x44) = kScriptCopyBytes;
        load_a16(kScriptCopyBytes);
        copy_tile_rows();
        break;
    }
    SetM8(0);
    uint16_t wait = t.field16(kStep);
    g_cpu->a = wait;
    SetNZ16(wait);
    if (wait) {
        wait = uint16_t(wait - 1);
        t.field16(kStep) = wait;
        g_cpu->a = wait;
        SetNZ16(wait);
        if (wait) return;
    }
    const uint16_t next = add16(t.field16(kWait), 3);
    t.field16(kWait) = next;
    g_cpu->a = next;
}

// CC:5466: one column of the banner (8 tile rows) a step, a step every second call.
void banner_step() {
    const Task t(g_cpu->x);
    SetM8(0);
    const uint16_t wait = t.field16(kWait);
    g_cpu->a = wait;
    SetNZ16(wait);
    if (wait) {
        t.field16(kWait) = uint16_t(wait - 1);
        g_cpu->a = uint16_t(wait - 1);
        SetNZ16(uint16_t(wait - 1));
        return;
    }
    t.field16(kWait) = 1;
    t.field16(kRow) = 0;
    for (;;) {
        SetM8(0);
        const uint16_t step = t.field16(kStep);
        g_cpu->a = step;
        cmp16(step, kBannerBlankColumns);
        uint32_t source;
        uint16_t index;
        if (step < kBannerBlankColumns) {
            pass_pointer(kBannerBlank);
            source = kBannerBlank;
            index = step;
        } else {
            t.field16(kStep) = 0xFFFF;
            pass_pointer(kBannerLetters);
            SetM8(0);
            source = kBannerLetters;
            index = add16(t.field16(kRow), t.field16(kColumn));
        }
        g_cpu->y = index;
        SetM8(0);
        const uint8_t letter = PeekLong8(source + index);
        uint16_t tile = PeekLong16(kBannerLetterTiles + 2u * letter);
        tile = uint16_t((tile & ~kTilePaletteBits) | (((wram::u8(kWinner) & 3) + 1) << 10));
        wram::u16(0x40) = tile;
        const uint16_t row2 = uint16_t(t.field16(kRow) << 1);
        const uint16_t at = add16(add16(row2, t.field16(kColumn)), kBannerVram);
        wram::u16(0x42) = at;
        SetM8(1);
        vram_address(at);
        vram_reg(kVramDataReg, uint8_t(tile));
        vram_reg(kVramDataReg + 1, uint8_t(tile >> 8));
        SetM8(0);
        const uint16_t row = add16(t.field16(kRow), kBannerRowStep);
        t.field16(kRow) = row;
        g_cpu->a = row;
        cmp16(row, kBannerRows);
        if (row >= kBannerRows) break;
    }
    t.field16(kRow) = 0;
    const uint16_t step = uint16_t(t.field16(kStep) + 1);
    t.field16(kStep) = step;
    g_cpu->a = step;
    SetNZ16(step);
    if (step) return;
    const uint16_t column = uint16_t(t.field16(kColumn) + 1);
    t.field16(kColumn) = column;
    g_cpu->a = column;
    cmp16(column, kBannerColumns);
    if (column < kBannerColumns) return;
    t.field16(kWait) = 0xFFFF;
    load_a16(0);
    t.field16(kColumn) = 0;
}

namespace {

void champion_fade(const Task &t) {
    SetM8(0);
    t.field16(0x22) = kChampionFadeFrames;
    insert_fade_task();
    CallLong(kMusicVolume);
    t.set_code(kChampionLeaveCode);
}

void champion_play() {
    const Task t(g_cpu->x);
    if (fading()) return;
    if (skip_pressed()) return champion_fade(t);
    script_step();
    SetM8(0);
    const uint16_t wait = t.field16(kStep);
    g_cpu->a = wait;
    cmp16(wait, kChampionScriptEnd);
    if (wait != kChampionScriptEnd) return;
    load_a16(1);
    t.field16(kWait) = 1;
    load_a16(0);
    t.field16(kStep) = 0;
    t.field16(kColumn) = 0;
    t.set_code(kChampionShowCode);
}

void champion_show() {
    const Task t(g_cpu->x);
    if (skip_pressed()) {
        t.field16(0x22) = 1;
        load_a16(1);
    }
    banner_step();
    if (!ticked_out(t.field16(0x22))) return;
    champion_fade(t);
}

void champion_leave() {
    const Task t(g_cpu->x);
    if (!ticked_out(t.field16(0x22))) return;
    const uint16_t lottery = wram::u16(kLotteryWon);
    g_cpu->a = lottery;
    SetNZ16(lottery);
    clear_tasks();
    if (lottery) return t.set_code(kLotteryCode);
    write_registers();
    t.set_code(kBattleMenuCode2);
}

// The crowd's sound every 128 frames; the fanfare when the random wait (+$30, a byte) runs out, and at
// frame $70 of every 256.
void champion_cheer() {
    const Task t(g_cpu->x);
    if (!and16(wram::u16(kFrame), 0x7F)) sound::send_effect(sound::Effect::CuePasswordIdle);
    const uint16_t phase = and16(wram::u16(kFrame), 0xFF);
    cmp16(phase, 0x70);
    if (phase != 0x70) {
        const uint16_t left = and16(uint16_t(t.field16(kWait) - 1), 0xFF);
        t.field16(kWait) = left;
        if (left) return;
        const uint16_t wait = random_word();
        SetM8(0);
        t.field16(kWait) = wait;
    }
    sound::send_effect(sound::Effect::PasswordChecked);
}

// The single battle: the champion cheers (8 px higher), the others sulk facing it.
void bomber_pick_single(const Task &t) {
    SetM8(0);
    const uint16_t mine = and16(wram::u16(0x40), 3);
    push16(mine);
    const uint16_t won = and16(winner(), 3);
    wram::u16(0x40) = won;
    const uint16_t back = pull16();
    g_cpu->a = back;
    cmp16(back, won);
    if (back == won) {
        pass_pointer(kCheerScript);
        wram::u8(0x40) = 0;
        t.field8(0x14) = sub8(t.field8(0x14), kPanelRaise);
        g_cpu->a = uint16_t(g_cpu->a & 0xFF00) | t.field8(0x14);
    } else {
        const bool after = GetFlag(FC);
        SetM8(0);
        const uint16_t shift = t.field16(kShiftAfter);
        wram::u16(0x40) = shift;
        g_cpu->a = shift;
        pass_pointer(kSulkAfterScript);
        if (!after) {
            SetM8(0);
            const uint16_t s = t.field16(kShiftBefore);
            wram::u16(0x40) = s;
            pass_pointer(kSulkBeforeScript);
        }
    }
    SetM8(0);
    t.sprite_x() = add16(wram::u16(0x40), t.sprite_x());
    g_cpu->a = t.sprite_x();
    anim_start();
    t.set_code(kSingleBomberCode);
}

// The team battle: the champion team cheers (facing the middle), the other sulks.
void bomber_pick_team(const Task &t) {
    SetM8(0);
    const uint16_t mine = and16(wram::u16(0x40), 1);
    push16(mine);
    const uint16_t won = and16(winner(), 1);
    wram::u16(0x40) = won;
    const uint16_t back = pull16();
    g_cpu->a = back;
    cmp16(back, won);
    if (back == won) {
        pass_pointer(kCheerScript);
        SetM8(0);
        const uint16_t x = t.sprite_x();
        g_cpu->a = x;
        cmp16(x, 0x80);
        if (x < 0x80) pass_pointer(kCheerLeftScript);
        SetM8(0);
        wram::u16(0x40) = 0;
        const uint16_t y = t.sprite_y();
        const uint16_t to = uint16_t(y - kPanelRaise);
        SetFlag(FC, y >= kPanelRaise);
        SetFlag(FV, ((y ^ kPanelRaise) & (y ^ to) & 0x8000) != 0);
        t.sprite_y() = to;
        g_cpu->a = to;
        SetNZ16(to);
    } else {
        SetM8(0);
        wram::u16(0x40) = t.field16(kShiftAfter);
        const uint16_t x = t.sprite_x();
        cmp16(x, 0x80);
        pass_pointer(kSulkAfterScript);
        if (x < 0x80) {
            SetM8(0);
            const uint16_t s = t.field16(kShiftBefore);
            wram::u16(0x40) = s;
            pass_pointer(kSulkBeforeScript);
        }
    }
    SetM8(0);
    t.sprite_x() = add16(wram::u16(0x40), t.sprite_x());
    g_cpu->a = t.sprite_x();
    anim_start();
    t.set_code(kTeamBomberCode);
}

// CC:56E7 / 5708: a team battle's bomber takes its team's look and number (`other`: the champion's
// opponents, else the champion's team).
void bomber_team(const Task &t, uint16_t other) {
    SetM8(1);
    const uint8_t look = uint8_t((((wram::u8(kWinner) + other) & 1) << 2) | 0x30);
    t.sprite_flags() = look;
    SetM8(0);
    const uint16_t slot = and16(uint16_t(winner() + other), 1);
    wram::u16(0x40) = slot;
    bomber_pick_team(t);
}

// CC:5727 5762 579B 57D4: where the bomber stands, how far it steps aside, its look and player; in a team
// battle `other_team` gives it the opponents' look (CC:56E7) or the champion team's (CC:5708).
void champion_bomber(uint16_t x, uint16_t after, uint16_t before, uint8_t look, uint8_t slot, bool other_team) {
    const Task t(g_cpu->x);
    SetM8(0);
    t.sprite_x() = x;
    t.sprite_y() = kPanelY;
    t.field16(kShiftAfter) = after;
    t.field16(kShiftBefore) = before;
    SetM8(1);
    t.sprite_flags() = look;
    g_cpu->a = uint16_t(g_cpu->a & 0xFF00) | slot;
    SetNZ8(slot);
    wram::u8(0x40) = slot;
    if (!team_battle()) return bomber_pick_single(t);
    bomber_team(t, other_team ? 1 : 0);
}

void confetti_open() {
    const Task t(g_cpu->x);
    const uint16_t r = and16(random_word(), 0xE);
    wram::u16(0x40) = r;
    const uint16_t entry = add16(uint16_t(r >> 1), r);
    g_cpu->y = entry;
    pass_pointer(kConfettiScripts, 0x6D);
    SetM8(0);
    wram::u16(0x6A) = PeekLong16(kConfettiScripts + entry);
    const uint16_t high = PeekLong16(kConfettiScripts + entry + 1);
    wram::u16(0x6B) = high;
    g_cpu->a = high;
    SetNZ16(high);
    g_cpu->y = uint16_t(entry + 1);
    anim_start();
    t.sprite_x() = and16(random_word(), 0xFF);
    t.sprite_y() = and16(random_word(), 0xFF);
    SetM8(1);
    const uint8_t look = uint8_t(((wram::u8(kWinner) & 3) << 2) | 0x30);
    t.sprite_flags() = look;
    SetNZ8(look);
    load_a16(0);
    t.field16(kSpeed) = 0;
    auto sway = [&]() {
        const uint16_t v = and16(random_word(), 0x1F);
        const uint16_t to = uint16_t(v - 0x10);
        SetFlag(FC, v >= 0x10);
        SetFlag(FV, ((v ^ 0x10) & (v ^ to) & 0x8000) != 0);
        SetNZ16(to);
        g_cpu->a = to;
        return to;
    };
    t.field16(kAccel) = sway();
    for (const uint16_t field : { 0x0C, 0x0D }) {
        const uint8_t v = uint8_t(random_word() & 3);
        SetM8(1);
        g_cpu->a = uint16_t(g_cpu->a & 0xFF00) | v;
        SetNZ8(v);
        t.field8(field) = v;
    }
    t.set_code(kConfettiFallCode);
}

void confetti_fall() {
    const Task t(g_cpu->x);
    accelerate();
    SetM8(0);
    const menu::TaskPosition position(g_cpu->x);
    menu::leave_moved(position.move_x(t.field16(kSpeed)));
    menu::leave_moved(position.move_y(kConfettiFall));
    draw_frame();
    t.sprite_x() = and16(t.sprite_x(), 0xFF);
    const uint16_t y = t.sprite_y();
    g_cpu->a = y;
    SetNZ16(y);
    if (y & 0x8000) return;
    cmp16(y, kConfettiBottom);
    if (y < kConfettiBottom) return;
    // at the bottom: again from the top somewhere
    t.sprite_x() = and16(random_word(), 0xFF);
    auto top = [&](uint16_t below) {
        const uint16_t v = and16(random_word(), 0x1F);
        const uint16_t to = uint16_t(v - below);
        SetFlag(FC, v >= below);
        SetFlag(FV, ((v ^ below) & (v ^ to) & 0x8000) != 0);
        SetNZ16(to);
        g_cpu->a = to;
        return to;
    };
    t.sprite_y() = top(0x20);
    load_a16(0);
    t.field16(kSpeed) = 0;
    t.field16(kAccel) = top(0x10);
}

}  // namespace
}  // namespace scenes

extern "C" void Scenes_ChampionOpen(void) { scenes::champion_open(); Ret_RTL(); }
extern "C" void Scenes_ChampionPlay(void) { scenes::champion_play(); Ret_RTL(); }
extern "C" void Scenes_ChampionShow(void) { scenes::champion_show(); Ret_RTL(); }
extern "C" void Scenes_ChampionLeave(void) { scenes::champion_leave(); Ret_RTL(); }
extern "C" void Scenes_BannerStep(void) { scenes::banner_step(); Ret_RTL(); }
extern "C" void Scenes_BackdropScriptStep(void) { scenes::script_step(); Ret_RTL(); }
extern "C" void Scenes_CopyTileRows(void) { scenes::copy_tile_rows(); Ret_RTL(); }
extern "C" void Scenes_ChampionCheer(void) { scenes::champion_cheer(); Ret_RTL(); }
extern "C" void Scenes_ChampionBomber1(void) { scenes::champion_bomber(0x4C, 0x0000, 0xFFD0, 0x30, 0, true); Ret_RTL(); }
extern "C" void Scenes_ChampionBomber2(void) { scenes::champion_bomber(0x64, 0x003C, 0xFFD8, 0x34, 1, false); Ret_RTL(); }
extern "C" void Scenes_ChampionBomber3(void) { scenes::champion_bomber(0x9C, 0x0028, 0xFFC4, 0x38, 2, false); Ret_RTL(); }
extern "C" void Scenes_ChampionBomber4(void) { scenes::champion_bomber(0xB4, 0x0030, 0x0000, 0x3C, 3, true); Ret_RTL(); }
extern "C" void Scenes_ConfettiOpen(void) { scenes::confetti_open(); Ret_RTL(); }
extern "C" void Scenes_ConfettiFall(void) { scenes::confetti_fall(); Ret_RTL(); }

// --- the lottery (CC:5B0E-60FF) ---------------------------------------------------------------------
//
// After the champion screen of a match with the lottery on ($7E5C5C): a wheel (mode 7) spins and slows, six
// prizes light up in turn until the roll stops; the prize ($7F0034, a handicap for the next match) is kept at
// $7E5C42 / $1CB1 and the battle menu comes back (CC:1D6E). Names, from the asm:
//   CC:5B0E LotteryOpen       music 2, the graphics (a packed tile set, CC:6105 / 613A), mode 7, the spin speed
//   CC:5C0A LotterySpin       the wheel turns (CC:7F0B) and slows; at its end the six prize tasks (CC:6033)
//   CC:5CC2 LotteryStop       the wheel set straight, the arrow and the button tasks
//   CC:5D1E LotteryWait       Start/A or the wait: the roll's length (shorter when the champion's lucky flag, CC:681E)
//   CC:5D9B LotteryRoll       the light moves along the prizes, slower and slower; the tick sound each step
//   CC:5E3D / 5E60            the roll's prize blinks 30 times (Start/A cuts it short), then fade, music down
//   CC:5F4A LotteryLeave      the prize is kept; the battle menu
//   CC:5FA4 / 5FE4            the arrow and the "press a button" tasks (the latter ends with the roll)
//   CC:6033 / 609A            a prize: its script and place (CC:60DB, CC:60BB), lit while it is the roll's
namespace scenes {
namespace {

constexpr uint8_t kLotteryMusic = 2;
constexpr uint32_t kLotteryBanks = 0xCC60F3, kLotteryTiles = 0xC4CB55, kLotteryMap = 0xC4EFC3,
                   kLotteryPalettes = 0xCC617A;
constexpr uint32_t kBackdropColour = 0x7E2420, kLotteryColour = 0xC4F3C3;
constexpr uint32_t kMode7Origin[2] = { 0x7F400C, 0x7F400E };
constexpr uint32_t kMode7Scale = 0x7F4010, kMode7Rotation[2] = { 0x7F4012, 0x7F4018 };
constexpr uint32_t kMode7Zero[4] = { 0x7F401A, 0x7F401C, 0x7F4014, 0x7F4016 };
constexpr uint16_t kMode7Centre = 0x80, kLotteryScale = 0xC0, kLotteryRotation = 0x7F00;
constexpr uint16_t kSpinStart = 0x1000, kSpinAngleStart = 0x86, kSpinStop = 0xD0, kFullTurn = 0x0169;
constexpr uint16_t kPrizes = 6, kNoPrize = 0x0F;
constexpr uint32_t kSetWheel = 0xCC7F0B;
constexpr uint32_t kLuckyFlags = 0xCC681E;                 // per player, a pointer to its flag
constexpr uint16_t kRollBase = 0x0200, kLuckyRoll = 0x40, kRollStepFirst = 2, kRollSlow = 0x0C, kRollSlower = 8;
constexpr uint16_t kRollLastSteps = 0x0A, kBlinkEnd = 0xE8, kBlinkSkipFrom = 0x40, kBlinkSkipTo = 0xE7;
constexpr uint16_t kLotteryFadeFrames = 0x20, kArrowWait = 0x40, kRollWaitFirst = 8;
constexpr uint16_t kLotterySpinCode = 0x5C0A, kLotteryStopCode = 0x5CC2, kLotteryWaitCode = 0x5D1E,
                   kLotteryRollCode = 0x5D9B, kLotteryRolledCode = 0x5E3D, kLotteryBlinkCode = 0x5E60, kLotteryLeaveCode = 0x5F4A,
                   kPrizeCode = 0x6033, kPrizeLitCode = 0x609A, kArrowCode = 0x5FA4, kButtonsCode = 0x5FE4,
                   kArrowRunCode = 0x5FDF, kButtonsRunCode = 0x601F;
constexpr uint32_t kPrizeScripts = 0xCC60DB, kPrizePlaces = 0xCC60BB;
constexpr uint32_t kArrowScript = 0xC77F29, kButtonsScript = 0xC77F20;
constexpr uint32_t kPadNewAny = 0x7F402C;                 // buttons newly pressed, any pad
constexpr uint32_t kPrizeKept[2] = { 0x7E5C42, 0x001CB1 }, kChampionKept[2] = { 0x001CAF, 0x7E5C3C };
constexpr uint8_t kPrizeLook = 0x02, kPrizeLitLook = 0x00;

// The lottery task's fields.
constexpr uint16_t kSpin = 0x30, kAngle = 0x32;              // while the wheel turns
constexpr uint16_t kLit = 0x30, kStepWait = 0x32, kStepLength = 0x34, kLastSteps = 0x36, kRollWait = 0x38;
constexpr uint16_t kBlink = 0x32, kPrize = 0x34;

bool any_pressed(uint16_t buttons) {
    SetM8(0);
    const uint16_t pressed = wram::u16(kPadNewAny);
    g_cpu->a = pressed;
    SetNZ16(pressed);
    SetFlag(FZ, !(pressed & buttons));
    return pressed & buttons;
}

void lottery_open() {
    const Task t(g_cpu->x);
    play_music(kChampionSongPack, kLotteryMusic);
    CallLong(kMusicFade);
    CallLong(kScreenOff);
    pass_pointer(kLotteryBanks, 0x70);
    load_banks();
    pass_pointer(kLotteryTiles);
    unpack_nibbles();
    pass_pointer(kLotteryMap);
    copy_rows();
    pass_pointer(kLotteryPalettes, 0x70);
    load_palettes();
    load_a16(0);
    wram::u16(kBackdropColour) = 0;
    insert_task(kFadeTask);
    clear_scroll();
    SetM8(1);
    g_cpu->a = (g_cpu->a & 0xFF00) | kBannerBgMode;
    WriteLong8(kBgModeReg, kBannerBgMode);
    g_cpu->a &= 0xFF00;
    SetNZ8(0);
    WriteLong8(kColourMathReg, 0);
    WriteLong8(kSubscreenReg, 0);
    WriteLong8(kSubscreenDesignateReg, 0);
    SetM8(0);
    for (const uint32_t at : kMode7Origin) wram::u16(at) = kMode7Centre;
    wram::u16(kMode7Scale) = kLotteryScale;
    for (const uint32_t at : kMode7Zero) wram::u16(at) = 0;
    for (const uint32_t at : kMode7Rotation) wram::u16(at) = kLotteryRotation;
    for (const uint32_t at : kMode7Origin) wram::u16(at) = kMode7Centre;
    load_a16(kMode7Centre);
    t.field16(kSpin) = kSpinStart;
    t.field16(kAngle) = kSpinAngleStart;
    sound::send_effect(sound::Effect::CueAccepted);
    t.set_code(kLotterySpinCode);
}

void lottery_spin() {
    const Task t(g_cpu->x);
    SetM8(0);
    wram::u16(0x40) = t.field16(kSpin);
    wram::u16(0x42) = t.field16(kAngle);
    g_cpu->a = t.field16(kAngle);
    CallLong(kSetWheel);
    SetM8(0);
    // the faster it turns, the more it slows: speed / 8 below $100, / 16 below $200, / 32 below $400, else / 64
    uint16_t speed = t.field16(kSpin);
    cmp16(speed, 0x100);
    unsigned shifts = 3;
    if (speed >= 0x100) {
        cmp16(speed, 0x200);
        shifts++;
        if (speed >= 0x200) {
            cmp16(speed, 0x400);
            shifts++;
            if (speed >= 0x400) shifts++;
        }
    }
    SetFlag(FC, (speed >> (shifts - 1)) & 1);
    const uint16_t slow = uint16_t(speed >> shifts);
    wram::u16(0x40) = slow;
    const uint16_t to = uint16_t(speed - slow);
    SetFlag(FC, speed >= slow);
    SetFlag(FV, ((speed ^ slow) & (speed ^ to) & 0x8000) != 0);
    t.field16(kSpin) = to;
    g_cpu->a = to;
    cmp16(to, kSpinStop);
    if (to >= kSpinStop) {
        uint16_t angle = add16(uint16_t(to >> 5), t.field16(kAngle));
        cmp16(angle, kFullTurn);
        if (angle >= kFullTurn) {
            const uint16_t r = uint16_t(angle - kFullTurn);
            SetFlag(FC, 1);
            SetFlag(FV, ((angle ^ kFullTurn) & (angle ^ r) & 0x8000) != 0);
            SetNZ16(r);
            angle = r;
        }
        t.field16(kAngle) = angle;
        g_cpu->a = angle;
        return;
    }
    // stopped: the six prizes
    SetM8(0);
    t.field16(kLit) = 0;
    for (;;) {
        insert_task(0xCC0000u | kPrizeCode);
        SetM8(0);
        const uint16_t prize = t.field16(kLit);
        g_cpu->y = 0x30;
        WriteLong16(wram::ptr24(kCursorPointer) + 0x30, prize);
        const uint16_t next = uint16_t(prize + 1);
        t.field16(kLit) = next;
        g_cpu->a = next;
        cmp16(next, kPrizes);
        if (next == kPrizes) break;
    }
    t.field16(kLit) = and16(random_word(), 3);
    load_a16(kRollStepFirst);
    t.field16(kStepWait) = kRollStepFirst;
    t.field16(kStepLength) = kRollStepFirst;
    t.set_code(kLotteryStopCode);
}

void lottery_stop() {
    const Task t(g_cpu->x);
    SetM8(0);
    wram::u16(0x40) = kSpinStop;
    load_a16(0);
    wram::u16(0x42) = 0;
    CallLong(kSetWheel);
    SetM8(0);
    wram::u16(kBackdropColour) = PeekLong16(kLotteryColour);
    t.field16(kRollWait) = kArrowWait;
    t.field16(kLit) = kRollWaitFirst;
    for (const uint16_t code : { kArrowCode, kButtonsCode }) insert_task(0xCC0000u | code);
    t.set_code(kLotteryWaitCode);
}

void lottery_wait() {
    const Task t(g_cpu->x);
    if (!any_pressed(kSkipButtons) && !ticked_out(t.field16(kRollWait))) return;
    SetM8(0);
    load_a16(0);
    t.field16(kLastSteps) = 0;
    t.field16(kRollWait) = add16(and16(random_word(), 0x1F), kRollBase);
    // the champion's lucky flag shortens the roll
    const uint16_t slot = and16(winner(), 3);
    wram::u16(0x40) = slot;
    const uint16_t entry = add16(uint16_t(slot << 1), slot);
    pass_pointer(kLuckyFlags);
    SetM8(0);
    wram::u16(0x6D) = PeekLong16(kLuckyFlags + entry);
    wram::u16(0x6E) = PeekLong16(kLuckyFlags + entry + 1);
    g_cpu->y = uint16_t(entry + 1);
    const uint16_t lucky = PeekLong16(wram::ptr24(0x6D));
    g_cpu->a = lucky;
    SetNZ16(lucky);
    if (lucky) {
        const uint16_t wait = t.field16(kRollWait);
        const uint16_t less = uint16_t(wait - kRollBase);
        SetFlag(FC, wait >= kRollBase);
        SetFlag(FV, ((wait ^ kRollBase) & (wait ^ less) & 0x8000) != 0);
        t.field16(kRollWait) = add16(less, kLuckyRoll);
        g_cpu->a = t.field16(kRollWait);
    }
    t.set_code(kLotteryRollCode);
}

void lottery_roll() {
    const Task t(g_cpu->x);
    if (ticked_out(t.field16(kStepWait))) {
        // the light moves on
        t.field16(kStepWait) = t.field16(kStepLength);
        uint16_t lit = uint16_t(t.field16(kLit) + 1);
        g_cpu->a = lit;
        cmp16(lit, kPrizes);
        if (lit >= kPrizes) {
            const uint16_t length = t.field16(kStepLength);
            g_cpu->a = length;
            cmp16(length, kRollSlow);
            if (length >= kRollSlow) t.field16(kStepLength) = add16(length, kRollSlower);
            lit = 0;
            load_a16(0);
        }
        t.field16(kLit) = lit;
        SetM8(0);
        bool ticked = true;
        const uint16_t last = t.field16(kLastSteps);
        g_cpu->a = last;
        SetNZ16(last);
        if (last && ticked_out(t.field16(kLastSteps))) {
            sound::send_effect(sound::Effect::CueCountdownEnd);
            t.set_code(kLotteryRolledCode);
            ticked = false;
        }
        if (ticked) sound::send_effect(sound::Effect::CueCountdown);
    }
    SetM8(0);
    const uint16_t length = t.field16(kStepLength);
    g_cpu->a = length;
    cmp16(length, kRollSlow);
    if (length >= kRollSlow) return;
    if (!ticked_out(t.field16(kRollWait)) && !any_pressed(kSkipButtons)) return;
    // the roll ends: the last few steps, slow
    load_a16(kRollSlow);
    t.field16(kStepWait) = kRollSlow;
    t.field16(kStepLength) = kRollSlow;
    t.field16(kLastSteps) = add16(and16(random_word(), 1), kRollLastSteps);
    g_cpu->a = t.field16(kLastSteps);
}

void lottery_rolled() {
    const Task t(g_cpu->x);
    SetM8(0);
    load_a16(0);
    t.field16(kBlink) = 0;
    const uint16_t prize = t.field16(kLit);
    t.field16(kPrize) = prize;
    g_cpu->a = prize;
    SetNZ16(prize);
    t.set_code(kLotteryBlinkCode);
}

void lottery_blink() {
    const Task t(g_cpu->x);
    SetM8(0);
    const uint16_t blink = t.field16(kBlink);
    g_cpu->a = blink;
    cmp16(blink, kBlinkSkipFrom);
    if (blink >= kBlinkSkipFrom && any_pressed(kSkipButtons)) {
        t.field16(kBlink) = kBlinkSkipTo;
        load_a16(kBlinkSkipTo);
    }
    SetM8(0);
    const uint16_t now = uint16_t(t.field16(kBlink) + 1);
    t.field16(kBlink) = now;
    g_cpu->a = now;
    // on at frames 8, $18, $30, $50 ... $D0, off at $10, $20, $40 ... $E0
    static constexpr uint16_t kSwitches[] = { 0x08, 0x10, 0x18, 0x20, 0x30, 0x40, 0x50, 0x60, 0x70, 0x80, 0x90,
                                              0xA0, 0xB0, 0xC0, 0xD0, 0xE0 };
    for (unsigned k = 0; k < sizeof kSwitches / sizeof *kSwitches; k++) {
        cmp16(now, kSwitches[k]);
        if (now != kSwitches[k]) continue;
        const uint16_t lit = k % 2 == 0 ? uint16_t(t.field16(kPrize)) : kNoPrize;
        t.field16(kLit) = lit;
        g_cpu->a = lit;
        SetNZ16(lit);
        return;
    }
    cmp16(now, kBlinkEnd);
    if (now != kBlinkEnd) return;
    t.field16(0x22) = kLotteryFadeFrames;
    load_a16(kLotteryFadeFrames);
    CallLong(kMusicVolume);
    insert_fade_task();
    t.set_code(kLotteryLeaveCode);
}

void lottery_leave() {
    const Task t(g_cpu->x);
    if (!ticked_out(t.field16(0x22))) return;
    SetM8(0);
    const uint16_t prize = t.field16(kPrize);
    for (const uint32_t at : kPrizeKept) wram::u16(at) = prize;
    const uint16_t champion = and16(winner(), 3);
    for (const uint32_t at : kChampionKept) wram::u16(at) = champion;
    clear_tasks();
    write_registers();
    t.set_code(kBattleMenuCode2);
}

// True when the task ended (the roll is over: a jump to CC:78B5).
bool lottery_buttons() {
    SetM8(0);
    const uint16_t length = wram::u16(kTaskBase + kStepLength);
    g_cpu->a = length;
    cmp16(length, kRollSlow);
    if (length >= kRollSlow) {
        JumpLong(kDeleteTask);
        return true;
    }
    draw_frame();
    return false;
}

void prize_open() {
    const Task t(g_cpu->x);
    SetM8(0);
    const uint16_t prize = and16(t.field16(kLit), 7);
    wram::u16(0x40) = prize;
    const uint16_t entry = add16(uint16_t(prize << 1), prize);
    pass_pointer(kPrizeScripts, 0x6D);
    SetM8(0);
    wram::u16(0x6A) = PeekLong16(kPrizeScripts + entry);
    const uint16_t high = PeekLong16(kPrizeScripts + entry + 1);
    wram::u16(0x6B) = high;
    g_cpu->a = high;
    SetNZ16(high);
    g_cpu->y = uint16_t(entry + 1);
    anim_start();
    const uint16_t place = uint16_t(and16(t.field16(kLit), 7) << 2);
    pass_pointer(kPrizePlaces, 0x6D);
    SetM8(0);
    t.sprite_x() = PeekLong16(kPrizePlaces + place);
    const uint16_t y = PeekLong16(kPrizePlaces + place + 2);
    t.sprite_y() = y;
    g_cpu->a = y;
    SetNZ16(y);
    g_cpu->y = uint16_t(place + 2);
    SetFlag(FC, 0);
    t.set_code(kPrizeLitCode);
}

void prize_lit() {
    const Task t(g_cpu->x);
    SetM8(1);
    t.sprite_flags() = kPrizeLook;
    SetM8(0);
    const uint16_t lit = wram::u16(kTaskBase + kLit);
    g_cpu->a = lit;
    cmp16(lit, t.field16(kLit));
    if (lit == t.field16(kLit)) {
        SetM8(1);
        g_cpu->a &= 0xFF00;
        SetNZ8(0);
        t.sprite_flags() = kPrizeLitLook;
    }
    draw_frame();
}

}  // namespace
}  // namespace scenes

extern "C" void Scenes_LotteryOpen(void) { scenes::lottery_open(); Ret_RTL(); }
extern "C" void Scenes_LotterySpin(void) { scenes::lottery_spin(); Ret_RTL(); }
extern "C" void Scenes_LotteryStop(void) { scenes::lottery_stop(); Ret_RTL(); }
extern "C" void Scenes_LotteryWait(void) { scenes::lottery_wait(); Ret_RTL(); }
extern "C" void Scenes_LotteryRoll(void) { scenes::lottery_roll(); Ret_RTL(); }
extern "C" void Scenes_LotteryRolled(void) { scenes::lottery_rolled(); Ret_RTL(); }
extern "C" void Scenes_LotteryBlink(void) { scenes::lottery_blink(); Ret_RTL(); }
extern "C" void Scenes_LotteryLeave(void) { scenes::lottery_leave(); Ret_RTL(); }
extern "C" void Scenes_LotteryArrow(void) {
    scenes::start_sprite(0x88, 0x30, 0x30, scenes::kArrowScript, scenes::kArrowRunCode);
    Ret_RTL();
}
extern "C" void Scenes_LotteryButtonsOpen(void) {
    scenes::start_sprite(0x80, 0xC8, 0x30, scenes::kButtonsScript, scenes::kButtonsRunCode);
    Ret_RTL();
}
extern "C" void Scenes_LotteryButtons(void) { if (!scenes::lottery_buttons()) Ret_RTL(); }
extern "C" void Scenes_PrizeOpen(void) { scenes::prize_open(); Ret_RTL(); }
extern "C" void Scenes_PrizeLit(void) { scenes::prize_lit(); Ret_RTL(); }

// --- the option screens' list task (CC:1F52) -------------------------------------------------------
//
// The first of the option screens shows a list (its cursor is the word at $1CC7). Every 4th frame the
// backdrop's scroll count goes up; unless the screen is busy (fading), Start or A takes the row the
// cursor is on (the last row goes to the screen's end, any other one to the next list) and the cursor
// steps with up / down.
namespace scenes {
namespace {

constexpr uint32_t kScreenBusy = 0x7F4004;           // set while the screen fades: no input
constexpr uint32_t kListCursor = 0x1CC7;
constexpr uint16_t kBackdropPeriodMask = 3;
constexpr uint16_t kConfirm = Pad::Start | Pad::A;
constexpr uint16_t kLastRow = 2;
constexpr uint16_t kNextListCode = 0x20BE, kLeaveCode = 0x1FCA;

void options_task() {
    const Task t(g_cpu->x);
    SetM8(0);
    uint16_t held = wram::u16(kFrame) & kBackdropPeriodMask;   // (what A holds when the busy flag is read)
    if (!held) held = ++wram::u16(kBackdropScroll);
    SetM8(1);   // (the busy flag is read as a byte)
    const uint8_t busy = wram::u8(kScreenBusy);
    g_cpu->a = uint16_t(held & 0xFF00) | busy;
    SetNZ8(busy);
    if (busy) return;
    SetM8(0);
    if (wram::u16(kPadNew) & kConfirm) {
        t.set_code(wram::u16(kListCursor) == kLastRow ? kLeaveCode : kNextListCode);
        sound::send_effect(sound::Effect::MenuConfirm);
        return;
    }
    wram::u16(kCursorPointer) = kListCursor;
    wram::u8(kCursorPointer + 2) = 0;
    wram::u16(kDrawOffset) = 0;
    step_cursor(MenuCursor::Axis::Vertical, redraw_menu_pointer);
}

}  // namespace
}  // namespace scenes

extern "C" void Scenes_OptionsTask(void) { scenes::options_task(); Ret_RTL(); }
