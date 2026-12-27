// The loop of the menus and cutscenes: see scene_loop.hpp.
#include "scene_loop.hpp"

#include "flow.hpp"
#include "menu.hpp"
#include "pads.hpp"
#include "palette_fades.hpp"
#include "scene_screen.hpp"
#include "sprites.hpp"
#include "scene_start.hpp"
#include "scene_tasks.hpp"
#include "state.hpp"
#include "shared_constants.hpp"

namespace scene_loop {
namespace {

constexpr uint16_t kListHead = scene_task::TaskList::kHead;

// The task runs; `ran` comes after it, also when it waits.
void run_task(uint16_t task, flow::Step ran) {
    flow::then(ran, task);
    scene::Task t(task);
    t->state(t);
}

// The palettes' fades; then the scene that a task has asked for, or the next frame.
void end_frame() {
    palette_fades::step();
    const scene::Next next = scene::screen_task()->next;
    if (next == scene::Next::None) return wait_for_frame();
    scene_start::go_on_to(next);
}

void run_from(uint16_t task) {
    if (task == kListEnd) return end_frame();
    run_task(task, flow::Step::SceneTaskRan);
}

}  // namespace

void wait_for_frame() {
    g_state->frame.logic_done = 0;
    flow::next_frame(flow::Step::SceneFrame);
}

void begin_frame() {
    scene_screen::turn_off();
    scene_screen::write_plane();
    const uint16_t frame = uint16_t(g_state->scene.frame + 1);
    g_state->scene.frame = frame;
    g_state->boss.frames = frame;
    sprites::send();
    scene_screen::clear_sprites();
    g_state->graphics.next_sprite = 0;
    scene_screen::write_scroll();
    core::Pads::update();
    menu::Pads::update();
    run_task(scene::screen_task().number(), flow::Step::SceneScreenTaskRan);
}

void run_list() {
    scene_screen::apply_fade();
    run_from(kListHead);
}

void run_task_after(uint16_t task) { run_from(scene::Task(task)->after); }

}  // namespace scene_loop
