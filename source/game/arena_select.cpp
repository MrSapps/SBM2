// The arena select: the battle menu's arena row leads here. A count of the arenas steps with left and
// right (the arena's picture changes with it, arena_preview.cpp); Start or A chooses, B goes back to the rules. Two
// arrows beside the count blink.
#include "arena_preview.hpp"
#include "arena_select.hpp"
#include "menu.hpp"
#include "menu_input.hpp"
#include "scene.hpp"
#include "screens.hpp"
#include "scene_screen.hpp"
#include "sound.hpp"
#include "data.hpp"

using scene::Task;

namespace {

// The steps that others go on to.
void choose(Task t), confirm(Task t), flash(Task t), leave(Task t), blink(Task t);
void left_arrow_stays(Task t), right_arrow_stays(Task t);

constexpr uint16_t kHighest = 9, kHighestWithExtras = 11;        // the last count; the extra stages add two
constexpr uint16_t kCountAt = 0x0410;                            // where the count's column is drawn
constexpr uint16_t kSelectScrollBase = 0x03E0;

constexpr uint16_t kConfirmFrames = 0x60, kFlashFrames = 0x40;
constexpr data::Ref kArrowsAppearScript = data::Name::ArenaSelectArrowsAppearScript, kBlinkScript = data::Name::ArenaSelectBlinkScript, kStayScript = data::Name::ArenaSelectStayScript;

// The arrows: where they are, how they look, how fast they blink.
constexpr uint8_t kLeftLook = 0x31, kRightLook = 0x73, kBlinkFlag = 0x40;
constexpr uint16_t kLeftX = 0x3C, kRightX = 0xC4, kArrowY = 0xC4, kArrowsX = 0x40, kArrowsSpeed = 0x0500;
constexpr uint16_t kBlinkFrames = 0x1A;
struct Blinking { bool right_lit; };

// ---- the count ----

// The count steps up and down with right and left, round and round, a step a frame while held. The screen's task
// then changes the picture, and goes on here after it.
void step_count(Task t) {
    using Poll = scenes::RepeatingPad::Poll;
    const scenes::RepeatingPad pad({g_state->scene.repeat_wait, 1, 1});
    const Poll input = pad.poll(scenes::Pad::Left | scenes::Pad::Right, uint16_t(scenes::Pad::Left)).poll;
    if (input == Poll::Waiting || input == Poll::Idle) return;
    const uint16_t highest = g_state->scene.last;
    uint16_t &count = g_state->menu.arena;
    if (input == Poll::Higher) count = count == highest ? uint16_t(0) : uint16_t(count + 1);
    else count = count == 0 ? highest : uint16_t(count - 1);
    menu::CountColumn::draw(kCountAt, count);
    t.keep(choose);
    t.go_on(arena_preview::change);
}

void draw_count() {
    g_state->objects.last_cell_tested = kCountAt;
    menu::CountColumn::draw(kCountAt, g_state->menu.arena);
}

// ---- choosing ----

void open(Task t) {
    scene_screen::turn_off();
    g_state->scene.last = g_state->menu.extra_arenas ? kHighestWithExtras : kHighest;
    g_state->scene.first = 0;
    arena_preview::aim_scroll(g_state->menu.arena, kSelectScrollBase);
    draw_count();
    t.keep(choose);
    t.go_on(arena_preview::change);
}

void choose(Task t) {
    const uint16_t pressed = g_state->scene.pressed;
    if (pressed & (scenes::Pad::Start | scenes::Pad::A)) return t.go_on(confirm);
    if (pressed & uint16_t(scenes::Pad::B)) return t.go_on(screens::battle_rules);
    draw_count();
    step_count(t);
}

void confirm(Task t) {
    sound::play(sound::Effect::MenuConfirm);
    t->wait = kConfirmFrames;
    t.go_on(flash);
}

// The arrows stay while the music fades.
void flash(Task t) {
    if (!t.waited()) return;
    t->wait = kFlashFrames;
    t.start(scene::fade_out);
    sound::fade_out_music();
    t.go_on(leave);
}

void leave(Task t) {
    if (t.waited()) t->next = scene::Next::Battle;
}

// ---- the arrows ----

void retarget(Task::State from, Task::State then) {
    if (const auto arrow = scene::find(from)) arrow->go_on(then);
}

void left_arrow_shows(Task t) { t.draw(); }
void right_arrow_shows(Task t) { t.draw(); }

void blink(Task t) {
    bool &right_lit = t.own<Blinking>().right_lit;
    if (scene::screen_task().does(flash)) {            // the screen is leaving: both arrows stay
        retarget(left_arrow_shows, left_arrow_stays);
        retarget(right_arrow_shows, right_arrow_stays);
        t.go_on(scene::show);
    }
    t.draw();
    t.move_x(right_lit ? uint16_t(-kArrowsSpeed) : kArrowsSpeed);
    if (!t.waited()) return;
    t->wait = kBlinkFrames;
    t->look ^= kBlinkFlag;
    right_lit = !right_lit;
    if (right_lit) retarget(right_arrow_shows, arena_select::right_arrow);
    else retarget(left_arrow_shows, arena_select::left_arrow);
}

void light_up(Task t, uint8_t look, uint16_t x, Task::State then) {
    t.show(kBlinkScript);
    t->look = look;
    t.place(x, kArrowY);
    t.go_on(then);
    t.draw();
}

void stay(Task t, Task::State then) {
    t.show(kStayScript);
    t.go_on(then);
    t.draw();
}
void left_arrow_stays(Task t) { stay(t, left_arrow_shows); }
void right_arrow_stays(Task t) { stay(t, right_arrow_shows); }

}  // namespace

void arena_select::start_blinking(Task t) {
    t.show(kArrowsAppearScript);
    t->look = kLeftLook;
    t.place(kArrowsX, kArrowY);
    t->wait = kBlinkFrames;
    t.go_on(blink);
}

void arena_select::left_arrow(Task t) { light_up(t, kLeftLook, kLeftX, left_arrow_shows); }
void arena_select::right_arrow(Task t) { light_up(t, kRightLook, kRightX, right_arrow_shows); }

void screens::arena_select(Task t) { open(t); }
