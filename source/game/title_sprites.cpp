// The tasks of the title screen: the two background pieces and the five pieces of the logo fly in
// from the edges of the screen, and the cursor sits beside the menu's rows and flashes when one is chosen. The
// screen's own task is in title_screen.cpp.
#include "menu.hpp"
#include "palette_fades.hpp"
#include "scene.hpp"
#include "title_screen.hpp"
#include "state.hpp"
#include "data.hpp"

namespace {

using scene::Task;

// The steps that others go on to.
void run_back(Task t), run_logo(Task t);

struct Falling { uint16_t speed, fall_left; };
Falling &own(Task t) { return t.own<Falling>(); }

// The pieces of the background and of the logo: where they start, how fast they fall and for how long, what they
// look like. The logo's pieces wait for nothing.
struct Piece { uint16_t x, y, speed, frames; uint8_t look; data::Ref script; };
constexpr Piece kBack[] = {
    {0xC8, 0x0130, 0xF800, 0x11, 0x20, data::Name::TitleBackScript1},
    {0x20, 0xFFC0, 0x0800, 0x17, 0x30, data::Name::TitleBackScript2},
};
constexpr Piece kLogo[] = {
    {0x80, 0xFF80, 0x00C0, 0x100, 0x20, data::Name::TitleLogoScript1}, {0xA8, 0xFFB0, 0x00A0, 0x100, 0x20, data::Name::TitleLogoScript2},
    {0x80, 0xFFD0, 0x0090, 0x100, 0x20, data::Name::TitleLogoScript3}, {0x5C, 0xFFAA, 0x00A0, 0x100, 0x20, data::Name::TitleLogoScript4},
    {0x80, 0xFFB0, 0x00A0, 0x100, 0x20, data::Name::TitleLogoScript5},
};
constexpr uint16_t kBackWaits = 0x0120;

// The logo's second script and the one it shows when the first has run its course.
constexpr data::Ref kWaveFrames = data::Name::TitleSpritesWaveFrames, kWaveNext = data::Name::TitleSpritesWaveNext;

void open_piece(Task t, const Piece &p, Task::State then) {
    t.place(p.x, p.y);
    own(t).speed = p.speed;
    own(t).fall_left = p.frames;
    t->look = p.look;
    t.show(p.script);
    t.go_on(then);
}

template <unsigned n> void open_back(Task t) {
    t->wait = kBackWaits;
    open_piece(t, kBack[n - 1], run_back);
}
template <unsigned n> void open_logo(Task t) { open_piece(t, kLogo[n - 1], run_logo); }

// (Once the menu is open, the pieces that still fly arrive at once.)
using title_screen::menu_is_open;

void fall(Task t) { t.move_y(own(t).speed); }

void fall_rest(Task t) {
    while (own(t).fall_left) {
        --own(t).fall_left;
        fall(t);
    }
}

void fall_one_frame(Task t) {
    if (!own(t).fall_left) return;
    --own(t).fall_left;
    fall(t);
}

void run_back(Task t) {
    if (const uint16_t wait = t->wait) {
        t->wait = uint16_t(wait - 1);
        if (menu_is_open()) t->wait = 0;
        return;
    }
    fall_one_frame(t);
    t.draw();
    if (menu_is_open()) fall_rest(t);
}

void run_logo(Task t) {
    fall_one_frame(t);
    t.draw();
    if (t->script == kWaveFrames) t.show(kWaveNext);
    if (menu_is_open()) fall_rest(t);
}

// ---- the cursor ----

constexpr data::Ref kShowScript = data::Name::TitleSpritesShowScript, kMoveScript = data::Name::TitleSpritesMoveScript;
constexpr data::Ref kRowFades = data::Name::TitleSpritesRowFades;                 // per row: the pointer to the colours it flashes to
constexpr uint8_t kCursorLook = 0x30, kFlashPalette = 2, kFlashSpeed = 0;
constexpr uint16_t kCursorX = 0x3E, kFirstRowY = 0x98, kRowHeight = 16;

using title_screen::row;

uint16_t row_y() { return uint16_t(kFirstRowY + row() * kRowHeight); }

// `off_row`: the original's slip, which shows: a number it had left behind moves the cursor down while it flashes.
void flash(Task t, uint16_t off_row) {
    t.place(kCursorX, uint16_t(row_y() + off_row));
    if (t.draw()) t.end();
}
void go_on_flashing(Task t) { flash(t, g_state->battle.winner & 3); }

}  // namespace

const TaskRecord::State title_screen::kStartSprites[kSprites] = {
    cursor_waits, open_logo<1>, open_logo<2>, open_logo<4>, open_logo<5>, open_logo<3>, open_back<1>, open_back<2>,
};

void title_screen::cursor_waits(Task) {}

void title_screen::cursor_comes(Task t) {
    t->look = kCursorLook;
    t.show(kShowScript);
    t.go_on(cursor_follows);
}

void title_screen::cursor_follows(Task t) {
    t.place(kCursorX, row_y());
    t.draw();
}

void title_screen::cursor_flashes(Task t) {
    t.show(kMoveScript);
    palette_fades::start(kFlashPalette, data::packed_places(kRowFades)[row()], kFlashSpeed);
    t.go_on(go_on_flashing);
    flash(t, row());
}
