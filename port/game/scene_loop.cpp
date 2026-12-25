// The loop of the menus and cutscenes: see scene_loop.hpp.
#include "scene_loop.hpp"

#include "frame_wait.hpp"
#include "menu.hpp"
#include "pads.hpp"
#include "palette_fades.hpp"
#include "scene_screen.hpp"
#include "scene_tasks.hpp"
#include "wram.hpp"

namespace scene_loop {
namespace {

namespace addr = wram::addr;

// Where the loop is entered.
enum class At : uint32_t {
    NextFrame = 0xCC003C,
    Frame = 0xCC0054,
    ScreenTaskRan = 0xCC0119,
    ListTaskRan = 0xCC0132,
};
constexpr uint32_t kFrameWait = 0xCC004C;

constexpr uint32_t kTasks = 0x7F0000;                  // the records: the code to run, ...
constexpr uint32_t kNext = 0x06;                       // ... the next record's offset
constexpr uint16_t kListHead = scene_task::kRecordSize, kListEnd = 0xFFFF;
constexpr uint32_t kTaskCode = 0x6A;                   // the code of the task that runs

constexpr uint32_t kNextScene = 0x7F003C;              // its code, once a task has asked for one
constexpr uint32_t kSpriteCursor = 0x7F4000;           // the next free sprite of the buffer (scene_tasks.cpp)
constexpr uint32_t kFrameCount = 0x7F4006;             // of the screen ...
constexpr uint32_t kFrameCountCopy = 0x001C7A;         // ... which the bosses count in as well

constexpr uint16_t kLineTablesOn = 0x420C;

uint16_t after(uint16_t task) { return wram::u16(kTasks + kNext + task); }

void write_pointer(uint32_t at, uint32_t pointer) {
    wram::u16(at) = uint16_t(pointer);
    wram::u8(at + 2) = uint8_t(pointer >> 16);
}

// The task in the record at `task` runs. False when it waits: the loop is then entered again at `returns`.
bool run_task(uint16_t task, At returns) {
    const uint32_t code = wram::ptr24(kTasks + task);
    write_pointer(kTaskCode, code);
    SetM8(0);
    SetX8(0);
    g_cpu->x = task;                                   // (what a task knows itself by)
    return CallLongC(code, uint32_t(returns));
}

}  // namespace

void wait_for_frame() {
    wram::u16(addr::LogicDone) = 0;
    core::begin_frame_wait(kFrameWait);
}

void begin_frame() {
    core::take_interrupts();
    WriteLong8(kLineTablesOn, 0);
    scene_screen::turn_off();
    scene_screen::write_plane();
    const uint16_t frame = uint16_t(wram::u16(kFrameCount) + 1);
    wram::u16(kFrameCount) = frame;
    wram::u16(kFrameCountCopy) = frame;
    scene_screen::upload_sprites();
    scene_screen::clear_sprites();
    write_pointer(kSpriteCursor, addr::OamBuffer);
    scene_screen::write_scroll();
    core::Pads::update();
    core::take_interrupts();
    menu::Pads::update();
    if (run_task(0, At::ScreenTaskRan)) run_list();
}

void run_list() {
    scene_screen::apply_fade();
    run_from(kListHead);
}

void run_from(uint16_t task) {
    while (task != kListEnd) {
        if (!run_task(task, At::ListTaskRan)) return;
        task = after(g_cpu->x);
    }
    end_frame();
}

void end_frame() {
    palette_fades::step();
    if (!wram::u16(kNextScene)) return wait_for_frame();
    JumpLong(wram::ptr24(kNextScene));
}

}  // namespace scene_loop

extern "C" void SceneLoop_Step(void) {
    using scene_loop::At;
    SetM8(0);
    SetX8(0);
    switch (At(g_entry_pc)) {
    case At::NextFrame: return scene_loop::wait_for_frame();
    case At::Frame: core::end_frame_wait(); return scene_loop::begin_frame();
    case At::ScreenTaskRan: return scene_loop::run_list();
    case At::ListTaskRan: return scene_loop::run_from(scene_loop::after(g_cpu->x));
    }
}
