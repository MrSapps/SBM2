// What the scenes' tasks are written with: see scene.hpp.
#include "scene.hpp"

#include "menu.hpp"
#include "scene_graphics.hpp"
#include "scene_tasks.hpp"
#include "scene_screen.hpp"
#include "sound.hpp"
#include "state.hpp"
#include "data.hpp"

namespace scene {
namespace {

constexpr uint16_t kStart = 0x1000, kA = 0x0080;

// The brightness of the scenes, and the fades that run.
constexpr uint8_t kLit = 0x0F, kFadeInRuns = 1, kFadeOutRuns = 2;

void set_level(uint8_t level) {
    g_state->scene.fade_level = level;
    g_state->frame.brightness = level;
}

}  // namespace

// ---- the task ----

void Task::start(State state) const { (void)start(state, scene_task::TaskList::kDefaultPriority); }
std::optional<Task> Task::start(State state, uint8_t priority) const {
    return scene_task::TaskList::insert(state, priority, *this);
}
void Task::end() const { scene_task::TaskList::remove(*this); }

void Task::leave_for(Next next) const {
    (*this)->next = next;
    go_on(idle);
}

void Task::place(uint16_t x, uint16_t y) const {
    (*this)->x = x;
    (*this)->y = y;
}

namespace {
void move(uint16_t &at, uint8_t &fraction, uint16_t speed) {
    const int moved = (at << 8 | fraction) + int16_t(speed);
    at = uint16_t(moved >> 8);
    fraction = uint8_t(moved);
}
}  // namespace

void Task::move_x(uint16_t speed) const { move((*this)->x, (*this)->x_fraction, speed); }
void Task::move_y(uint16_t speed) const { move((*this)->y, (*this)->y_fraction, speed); }

void Task::show(uint32_t script) const { scene_task::Animation(*this).start(script); }
bool Task::draw() const { return scene_task::Animation(*this).draw_frame(); }

std::optional<Task> find(Task::State state) { return scene_task::TaskList::find(state); }

// ---- tasks that many screens have ----

// A step every other frame.
void fade_in(Task t) {
    g_state->scene.fades |= kFadeInRuns;
    if (frame_count() & 1) return;
    const uint8_t level = g_state->scene.fade_level & kLit;
    if (level != kLit) return set_level(level + 1);
    set_level(level);
    g_state->scene.fades &= uint8_t(~kFadeInRuns);
    t.end();
}

void fade_out(Task t) {
    g_state->scene.fades |= kFadeOutRuns;
    const uint8_t level = g_state->scene.fade_level;
    if (level) return set_level(level - 1);
    scene_screen::turn_off();
    g_state->scene.fades &= uint8_t(~kFadeOutRuns);
    t.end();
}

void idle(Task) {}
void show(Task t) { t.draw(); }

// ---- a screen opens ----

void load_banks(uint32_t list) { scene_graphics::Loader::load_banks(list); }
void load_palettes(uint32_t list) { scene_graphics::Loader::load_palettes(list); }

void load_graphics(const Graphics &g) {
    load_banks(g.banks);
    load_palettes(g.palettes);
    menu::TileBlocks::draw_list_plain(g.blocks);
    scene_graphics::Loader::clear_scroll();
}

void play_music(sound::Music music, int tune) {
    sound::load_music(music);
    sound::play_tune(tune);
}

bool fading() { return g_state->scene.fades != 0; }
bool confirmed() { return g_state->scene.pressed & (kStart | kA); }
bool confirmed_on_any_pad() { return g_state->scene.pressed_on_any_pad & (kStart | kA); }
uint16_t frame_count() { return g_state->scene.frame; }

void copy_colours(uint32_t from, int first, int count) {
    for (int i = 0; i < count; i++) g_state->graphics.colours[first + i] = data::word(from + 2u * i);
}

}  // namespace scene
