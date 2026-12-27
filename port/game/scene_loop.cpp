// The loop of the menus and cutscenes: see scene_loop.hpp.
#include "scene_loop.hpp"

#include "flow.hpp"
#include "menu.hpp"
#include "pads.hpp"
#include "palette_fades.hpp"
#include "scene_screen.hpp"
#include "sprites.hpp"
#include "scene_start.hpp"
#include "scene_steps.hpp"
#include "scene_tasks.hpp"
#include "wram.hpp"
#include "shared_constants.hpp"

namespace scene_loop {
namespace {

namespace addr = wram::addr;

constexpr uint32_t kTasks = 0x7F0000;                  // the records: the code to run, ...
constexpr uint32_t kNext = 0x06;                       // ... the next record's offset
constexpr uint16_t kScreenTask = 0;                     // the screen's own task; the list's first one
constexpr uint16_t kListHead = scene_task::kRecordSize;

constexpr uint32_t kNextScene = 0x7F003C;              // its code, once a task has asked for one
constexpr uint32_t kSpriteCursor = 0x7F4000;           // the next free sprite of the buffer (scene_tasks.cpp)
constexpr uint32_t kFrameCount = 0x7F4006;             // of the screen ...
constexpr uint32_t kFrameCountCopy = 0x001C7A;         // ... which the bosses count in as well


uint16_t after(uint16_t task) { return wram::u16(kTasks + kNext + task); }

void write_pointer(uint32_t at, uint32_t pointer) {
    wram::u16(at) = uint16_t(pointer);
    wram::u8(at + 2) = uint8_t(pointer >> 16);
}

// The task in the record at `task` runs; `ran` comes after it, also when it waits.
void run_task(uint16_t task, flow::Step ran) {
    flow::then(ran, task);
    scene::run_step(scene::Task(task));
}

// The palettes' fades; then the scene that a task has asked for, or the next frame.
void end_frame() {
    palette_fades::step();
    if (!wram::u16(kNextScene)) return wait_for_frame();
    scene_start::go_on_at(wram::u16(kNextScene));
}

void run_from(uint16_t task) {
    if (task == kListEnd) return end_frame();
    run_task(task, flow::Step::SceneTaskRan);
}

}  // namespace

void wait_for_frame() {
    wram::u16(addr::LogicDone) = 0;
    flow::next_frame(flow::Step::SceneFrame);
}

void begin_frame() {
    scene_screen::turn_off();
    scene_screen::write_plane();
    const uint16_t frame = uint16_t(wram::u16(kFrameCount) + 1);
    wram::u16(kFrameCount) = frame;
    wram::u16(kFrameCountCopy) = frame;
    sprites::send();
    scene_screen::clear_sprites();
    write_pointer(kSpriteCursor, addr::OamBuffer);
    scene_screen::write_scroll();
    core::Pads::update();
    menu::Pads::update();
    run_task(kScreenTask, flow::Step::SceneScreenTaskRan);
}

void run_list() {
    scene_screen::apply_fade();
    run_from(kListHead);
}

void run_task_after(uint16_t task) { run_from(after(task)); }

}  // namespace scene_loop
