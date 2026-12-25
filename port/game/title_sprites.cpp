// The tasks of the title screen (CC:1005-15F0): the two background pieces and the five pieces of the logo fly in
// from the edges of the screen, and the cursor sits beside the menu's rows and flashes when one is chosen. The
// screen's own task is in title_screen.cpp.
#include "menu.hpp"
#include "palette_fades.hpp"
#include "scene.hpp"
#include "title_screen.hpp"

namespace {

using scene::Task;

namespace code {
constexpr uint16_t kBackRun = 0x10A5, kLogoRun = 0x1276, kCursorMoving = 0x15CB;
}  // namespace code

// A flying piece's fields: the speed it falls at, the frames of its fall left, the frames it waits at the start.
constexpr uint16_t kSpeed = 0x20, kFallLeft = 0x22, kWaitLeft = 0x24;
constexpr uint16_t kScript = 0x08;                       // the animation's script (Animation)

// The pieces of the background and of the logo: where they start, how fast they fall and for how long, what they
// look like. The logo's pieces wait for nothing.
struct Piece { uint16_t x, y, speed, frames; uint8_t look; uint32_t script; };
constexpr Piece kBack[] = {
    {0xC8, 0x0130, 0xF800, 0x11, 0x20, 0xC776AD},
    {0x20, 0xFFC0, 0x0800, 0x17, 0x30, 0xC776B2},
};
constexpr Piece kLogo[] = {
    {0x80, 0xFF80, 0x00C0, 0x100, 0x20, 0xC776B7}, {0xA8, 0xFFB0, 0x00A0, 0x100, 0x20, 0xC776BC},
    {0x80, 0xFFD0, 0x0090, 0x100, 0x20, 0xC776CB}, {0x5C, 0xFFAA, 0x00A0, 0x100, 0x20, 0xC776C1},
    {0x80, 0xFFB0, 0x00A0, 0x100, 0x20, 0xC776C6},
};
constexpr uint16_t kBackWaits = 0x0120;

// The logo's second script and the one it shows when the first has run its course.
constexpr uint16_t kWaveScript = 0x76CC;
constexpr uint32_t kWaveNext = 0xC776D0;


void open_piece(Task t, const Piece &p, uint16_t then) {
    t.place(p.x, p.y);
    t.u16(kSpeed) = p.speed;
    t.u16(kFallLeft) = p.frames;
    t.u8(Task::Flags) = p.look;
    t.show(p.script);
    t.go_on_at(then);
}

template <unsigned n> void open_back(Task t) {
    t.u16(kWaitLeft) = kBackWaits;
    open_piece(t, kBack[n - 1], code::kBackRun);
}
template <unsigned n> void open_logo(Task t) { open_piece(t, kLogo[n - 1], code::kLogoRun); }

// The title's own task has opened the menu: the pieces that still fly arrive at once.
bool menu_is_open() { return Task(0).u16(0) == title::code::kMenu; }

void fall(Task t) { menu::TaskPosition(t.record()).move_y(t.u16(kSpeed)); }

void fall_rest(Task t) {
    while (t.u16(kFallLeft)) {
        --t.u16(kFallLeft);
        fall(t);
    }
}

void fall_one_frame(Task t) {
    if (!t.u16(kFallLeft)) return;
    --t.u16(kFallLeft);
    fall(t);
}

void run_back(Task t) {
    if (const uint16_t wait = t.u16(kWaitLeft)) {
        t.u16(kWaitLeft) = uint16_t(wait - 1);
        if (menu_is_open()) t.u16(kWaitLeft) = 0;
        return;
    }
    fall_one_frame(t);
    t.draw();
    if (menu_is_open()) fall_rest(t);
}

void run_logo(Task t) {
    fall_one_frame(t);
    t.draw();
    if (t.u16(kScript) == kWaveScript) t.show(kWaveNext);
    if (menu_is_open()) fall_rest(t);
}

// ---- the cursor ----

constexpr uint32_t kShowScript = 0xC7769C, kMoveScript = 0xC776D5;
constexpr uint32_t kRowFades = 0xCC156B;                 // per row: the pointer to the colours it flashes to
constexpr uint8_t kCursorLook = 0x30, kFlashPalette = 2, kFlashSpeed = 0;
constexpr uint16_t kCursorX = 0x3E, kFirstRowY = 0x98, kRowHeight = 16, kRowMask = 3;

uint16_t row() { return wram::u16(title::kSelectedRow) & kRowMask; }

void open_cursor(Task t) {
    t.u8(Task::Flags) = kCursorLook;
    t.show(kShowScript);
    t.go_on_at(title::code::kCursorShown);
}

void run_cursor(Task t) {
    t.place(kCursorX, uint16_t(row() * kRowHeight + kFirstRowY));
    t.draw();
}

// The cursor is moved to the row that was chosen: a flash of colours, then it keeps flashing until its animation
// is over. The step is the same as the next one in the frame it starts.
bool cursor_moving(Task t) {
    t.place(kCursorX, uint16_t(row() * kRowHeight + wram::u16(menu::Pads::kLeftOver) + kFirstRowY));
    return t.draw();
}

bool move_cursor(Task t) {
    t.show(kMoveScript);
    wram::u16(menu::Pads::kLeftOver) = row();           // (on its first frame the row itself: menu.hpp)
    palette_fades::start(kFlashPalette, wram::rom24(kRowFades + 3 * row()), kFlashSpeed);
    t.go_on_at(code::kCursorMoving);
    return cursor_moving(t);
}

void end_when_over(Task t, bool over) {
    if (over) t.end();
}

}  // namespace

extern "C" {
void Scenes_TitleBackSprite1(void) { scene::run(open_back<1>); }
void Scenes_TitleBackSprite2(void) { scene::run(open_back<2>); }
void Scenes_TitleBackRun(void) { scene::run(run_back); }
void Scenes_TitleLogo1(void) { scene::run(open_logo<1>); }
void Scenes_TitleLogo2(void) { scene::run(open_logo<2>); }
void Scenes_TitleLogo3(void) { scene::run(open_logo<3>); }
void Scenes_TitleLogo4(void) { scene::run(open_logo<4>); }
void Scenes_TitleLogo5(void) { scene::run(open_logo<5>); }
void Scenes_TitleLogoRun(void) { scene::run(run_logo); }
void Scenes_TitleCursorOpen(void) { scene::run(open_cursor); }
void Scenes_TitleCursor(void) { scene::run(run_cursor); }
void Scenes_TitleCursorMove(void) { scene::run([](Task t) { end_when_over(t, move_cursor(t)); }); }
void Scenes_TitleCursorMoving(void) { scene::run([](Task t) { end_when_over(t, cursor_moving(t)); }); }
}
