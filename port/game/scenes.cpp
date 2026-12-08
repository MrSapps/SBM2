#include "scenes.hpp"

#include "dead_scratch.h"
#include <initializer_list>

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
constexpr uint32_t kChoicePointer = 0x6D;
constexpr uint32_t kValuePointer = 0x73;
constexpr uint32_t kCountWord = 0x1CCD;               // the count CC:61AA steps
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
void cursor_step(MenuCursor::Axis axis, Redraw redraw) {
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
    Ret_RTL();
}

// The cursor columns of two other screens (still the original drawing code).
// TODO(scenes): CC:44EE and CC:6C2B belong to those screens' own conversions.
void redraw_list_cursor_a() { CallLong(0xCC44EE); }
void redraw_list_cursor_b() { CallLong(0xCC6C2B); }

}  // namespace
}  // namespace scenes

extern "C" void Scenes_MenuCursorStep(void) { scenes::cursor_step(scenes::MenuCursor::Axis::Vertical, nullptr); }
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
    scenes::cursor_step(scenes::MenuCursor::Axis::Horizontal, scenes::redraw_list_cursor_a);
}
extern "C" void Scenes_ListCursorStepVertical(void) {
    scenes::cursor_step(scenes::MenuCursor::Axis::Vertical, scenes::redraw_list_cursor_b);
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

void option_row_step(OptionRows::Rule rule, uint32_t redraw) {
    SetM8(0);
    const OptionRows::Outcome o = OptionRows(kCursorPointer, kChoicePointer, kValuePointer, rule).step();
    if (!o.changed) {
        leave_unchanged(o.input);
    } else {
        CallLong(redraw);   // TODO(scenes): the options screens' own drawing
        sound::send_effect(sound::Effect::MenuMove);
    }
    dead_scratch_poison(DEAD_SCENES);
    Ret_RTL();
}

}  // namespace
}  // namespace scenes

extern "C" void Scenes_OptionRowStep(void) { scenes::option_row_step(scenes::OptionRows::Rule::Wrap, 0xCC661F); }
extern "C" void Scenes_OptionRowStepFloor(void) { scenes::option_row_step(scenes::OptionRows::Rule::FloorFromFlag, 0xCC661F); }
extern "C" void Scenes_OptionRowStepFloorB(void) { scenes::option_row_step(scenes::OptionRows::Rule::FloorFromFlag, 0xCC69C1); }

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
    wram::u16(0x46) = 0x0410;
    c->a = 0x0410;
    SetNZ16(0x0410);
    CallLong(0xCC6CC2);   // TODO(scenes): the screen's drawing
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
//   (CC:26E9 / 26FC start the stage: still the generated code)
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
    wram::Ref<uint16_t> blink_left() const { return wram::u16(kTaskBase + x_ + 0x22); }
    wram::Ref<uint16_t> blink_period() const { return wram::u16(kTaskBase + x_ + 0x24); }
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
constexpr uint32_t kDrawOffset = 0x46;                 // added to the column's VRAM addresses
constexpr uint16_t kCountDrawOffset = 0x0410;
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
// TODO(scenes): they move into the animation and record modules.
constexpr uint32_t kScreenOff = 0xCC7235, kAnimStart = 0xCC72C0, kAnimDrawFrame = 0xCC73ED;
constexpr uint32_t kFindRecord = 0xCC78F0, kRecInsertDefault = 0xCC780A, kFixAddXFlip = 0xCC7E75;
constexpr uint32_t kDrawCount = 0xCC6CC2, kMusicVolume = 0xCC816F;

// The three-byte argument the helpers take at $6A (M8 afterwards, A = its high word's low byte).
void pass_pointer(uint32_t pointer, uint8_t dp = 0x6A) {
    SetM8(0);
    wram::u16(dp) = uint16_t(pointer);
    SetM8(1);
    wram::u8(dp + 2) = uint8_t(pointer >> 16);
    g_cpu->a = uint16_t(pointer & 0xFF00) | uint8_t(pointer >> 16);
    SetNZ8(uint8_t(pointer >> 16));
}

void draw_frame() { CallLong(kAnimDrawFrame); }

// CC:6CC2 draws the count's column at the offset the screen keeps in $46.
void draw_count() {
    SetM8(0);
    wram::u16(kCursorPointer) = kCountWord;
    wram::u8(kCursorPointer + 2) = 0;
    wram::u16(kDrawOffset) = kCountDrawOffset;
    g_cpu->a = kCountDrawOffset;
    SetNZ16(kCountDrawOffset);
    CallLong(kDrawCount);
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
    CallLong(kRecInsertDefault);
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
    CallLong(kAnimStart);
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
    CallLong(kFindRecord);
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
    wram::u16(0x40) = t.counter();
    g_cpu->a = t.counter();
    CallLong(kFixAddXFlip);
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
    CallLong(kAnimStart);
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
constexpr uint32_t kLoadVramBanks = 0xCC7C4B, kLoadPalettes = 0xCC7C1A, kDrawBlockList = 0xCC7A64,
                   kClearScroll = 0xCC7784, kClearRecords = 0xCC791F, kWriteRegTable = 0xCC7DED,
                   kVramNibbleUnpack = 0xCC6105, kVramCopyBytes = 0xCC613A, kFadeSlotSetup = 0xCCE998,
                   kSongPackUpload = 0xC3A385, kSoundCmdRaw = 0xCC814E, kFixAddY = 0xCC7ED3;

// A task and the fields the intro keeps in it.
class IntroTask {
public:
    explicit IntroTask(uint16_t x) : task_(x), x_(x) {}
    const Task &task() const { return task_; }
    wram::Ref<uint16_t> speed() const { return wram::u16(kTaskBase + x_ + 0x20); }
    wram::Ref<uint16_t> timer() const { return wram::u16(kTaskBase + x_ + 0x22); }
    wram::Ref<uint8_t> flips() const { return wram::u8(kTaskBase + x_ + 0x24); }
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
    CallLong(kRecInsertDefault);
}

void insert_fade_task() { insert_task(kScriptDefaultRecord); }

void load_scene_graphics(const uint32_t (&g)[3]) {
    pass_pointer(g[0], 0x70);
    CallLong(kLoadVramBanks);
    pass_pointer(g[1], 0x70);
    CallLong(kLoadPalettes);
    pass_pointer(g[2], 0x70);
    CallLong(kDrawBlockList);
    CallLong(kClearScroll);
}

void intro_open() {
    const IntroTask t(g_cpu->x);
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
void intro_skip(const IntroTask &t) {
    SetM8(0);
    t.speed() = kSceneFallSpeed;
    t.timer() = kFadeFrames;
    g_cpu->a = kFadeFrames;
    insert_fade_task();
    CallLong(kMusicVolume);
    t.set_code(kSkipHold);
}

void intro_wait() {
    const IntroTask t(g_cpu->x);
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
    const IntroTask t(g_cpu->x);
    SetM8(0);
    t.speed() = kSceneFallSpeed;
    g_cpu->a = kSceneFallSpeed;
    if (!ticked_out(t.timer())) return;
    CallLong(kClearRecords);
    t.set_code(kSecondOpen);
}

void intro_second_open() {
    const IntroTask t(g_cpu->x);
    CallLong(kScreenOff);
    load_scene_graphics(kSecondGraphics);
    for (const uint16_t code : { 0x0A2F, 0x0A71, 0x0AB3, 0x0AF5, 0x0B37 }) insert_task(0xCC0000u | code);
    insert_task(kFadeTask);
    SetM8(0);
    t.timer() = kSecondSceneTimer;
    t.set_code(kSecondRun);
}

void intro_second_run() {
    const IntroTask t(g_cpu->x);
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
    const IntroTask t(g_cpu->x);
    if (!ticked_out(t.timer())) return;
    CallLong(kClearRecords);
    t.set_code(kBannerOpen);
}

void intro_banner_open() {
    const IntroTask t(g_cpu->x);
    CallLong(kScreenOff);
    SetM8(1);
    WriteLong8(kObjectSelectReg, kBannerObjects);
    pass_pointer(kBannerBanks, 0x70);
    CallLong(kLoadVramBanks);
    pass_pointer(kBannerTiles);
    CallLong(kVramNibbleUnpack);
    pass_pointer(kBannerMap);
    CallLong(kVramCopyBytes);
    insert_task(0xCC0BB7);
    pass_pointer(kBannerPalettes, 0x70);
    CallLong(kLoadPalettes);
    CallLong(kClearScroll);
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
    const IntroTask t(g_cpu->x);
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
void banner_end(const IntroTask &t, uint16_t next) {
    SetM8(0);
    uint16_t zoom = t.zoom();
    banner_show_zoom(zoom);
    zoom = uint16_t(zoom - 1);
    t.zoom() = zoom;
    g_cpu->a = zoom;
    SetNZ16(zoom);
    if (!ticked_out(t.timer())) return;
    CallLong(kClearRecords);
    CallLong(kWriteRegTable);
    t.set_code(next);
}

void place(const IntroTask &t, uint16_t x, uint16_t y) {
    SetM8(0);
    t.task().sprite_x() = x;
    t.task().sprite_y() = y;
}

// A bomber of the first scene: (a shadow task), its place, its look and its script.
void first_scene_sprite(uint16_t shadow, uint16_t x, uint16_t y, uint32_t script) {
    const IntroTask t(g_cpu->x);
    if (shadow) insert_task(0xCC0000u | shadow);
    place(t, x, y);
    SetM8(1);
    t.task().sprite_flags() = kFirstSceneLook;
    pass_pointer(script);
    CallLong(kAnimStart);
    t.set_code(kSpriteDrift);
}

void second_scene_sprite(uint16_t x, uint16_t y, uint16_t delay, uint8_t look, uint32_t script) {
    const IntroTask t(g_cpu->x);
    place(t, x, y);
    t.timer() = delay;
    SetM8(1);
    t.task().sprite_flags() = look;
    pass_pointer(script);
    CallLong(kAnimStart);
    t.set_code(kSpriteWait);
}

void intro_sprite_drift() {
    SetM8(0);
    const uint16_t speed = wram::u16(kSceneSpeed);
    g_cpu->a = speed;
    SetNZ16(speed);
    wram::u16(0x40) = speed;
    CallLong(kFixAddY);
    draw_frame();
}

void intro_sprite_wait() {
    const IntroTask t(g_cpu->x);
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
    const IntroTask t(g_cpu->x);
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
    const IntroTask t(g_cpu->x);
    place(t, kEmblemX, kEmblemY);
    SetM8(1);
    t.task().sprite_flags() = kEmblemLook;
    t.set_code(kEmblemRun);
}

// One of the emblem's two layers: restart its script and draw.
void emblem_layer(uint32_t script) {
    pass_pointer(script);
    CallLong(kAnimStart);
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
extern "C" void Scenes_IntroBannerHold(void) { scenes::banner_end(scenes::IntroTask(g_cpu->x), scenes::kTitleAfterBanner); Ret_RTL(); }
extern "C" void Scenes_IntroSkip(void) { scenes::intro_skip(scenes::IntroTask(g_cpu->x)); Ret_RTL(); }
extern "C" void Scenes_IntroSkipHold(void) { scenes::banner_end(scenes::IntroTask(g_cpu->x), scenes::kTitleSetup); Ret_RTL(); }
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
