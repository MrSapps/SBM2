// What the scenes' tasks are written with: see scene.hpp.
#include "scene.hpp"

#include "frame_wait.hpp"
#include "menu.hpp"
#include "scene_graphics.hpp"
#include "scene_screen.hpp"
#include "sound.hpp"

namespace scene {
namespace {

constexpr uint32_t kFrameCount = 0x7F4006, kPressed = 0x7F402E, kPressedOnAnyPad = 0x7F402C;
constexpr uint16_t kStart = 0x1000, kA = 0x0080;

// The brightness of the scenes, and the fades that run.
constexpr uint32_t kFadeLevel = 0x7F4003, kFades = 0x7F4004, kBrightness = 0x30;
constexpr uint8_t kLit = 0x0F, kFadeInRuns = 1, kFadeOutRuns = 2;

void set_level(uint8_t level) {
    wram::u8(kFadeLevel) = level;
    wram::u8(kBrightness) = level;
}

// A step every other frame.
void fade_in(Task t) {
    wram::u8(kFades) |= kFadeInRuns;
    if (frame_count() & 1) return;
    const uint8_t level = wram::u8(kFadeLevel) & kLit;
    if (level != kLit) return set_level(level + 1);
    set_level(level);
    wram::u8(kFades) &= uint8_t(~kFadeInRuns);
    t.end();
}

void fade_out(Task t) {
    wram::u8(kFades) |= kFadeOutRuns;
    const uint8_t level = wram::u8(kFadeLevel);
    if (level) return set_level(level - 1);
    scene_screen::turn_off();
    wram::u8(kFades) &= uint8_t(~kFadeOutRuns);
    t.end();
}

}  // namespace

void Task::set_pointer(uint16_t field, uint32_t pointer) const {
    u16(field) = uint16_t(pointer);
    u8(field + 2) = uint8_t(pointer >> 16);
}

std::optional<Task> Task::start(uint16_t code, uint8_t priority) const {
    const auto record = scene_task::TaskList::insert(kCodeBank | code, priority, record_);
    if (!record) return std::nullopt;
    return Task(*record);
}

void Task::leave_for(uint16_t code) const {
    set_pointer(NextScene, kCodeBank | code);
    go_on_at(kIdle);
}

bool Task::draw() const {
    return scene_task::Animation(record_).draw_frame();
}

std::optional<Task> find(uint16_t code) {
    const auto record = scene_task::TaskList::find(code);
    if (!record) return std::nullopt;
    return Task(*record);
}

void run(void (*step)(Task)) {
    SetM8(0);
    SetX8(0);
    const uint16_t record = g_cpu->x;
    step(Task(record));
    SetM8(0);
    g_cpu->x = record;                                 // (the scene loop knows by it where it is)
    Ret_RTL();
}

void run_waiting(bool (*step)(Task), uint32_t loop) {
    SetM8(0);
    SetX8(0);
    const uint16_t record = g_cpu->x;
    const bool waits = step(Task(record));
    g_cpu->x = record;
    if (waits) return core::begin_frame_wait(loop);
    SetM8(0);
    Ret_RTL();
}

void load_banks(uint32_t list) { scene_graphics::Loader::load_banks(list); }
void load_palettes(uint32_t list) { scene_graphics::Loader::load_palettes(list); }

void load_graphics(const Graphics &g) {
    load_banks(g.banks);
    load_palettes(g.palettes);
    if (g.blocks) {
        if (g.winners_colour) menu::TileBlocks::draw_list_coloured(g.blocks);
        else menu::TileBlocks::draw_list_plain(g.blocks);
    }
    scene_graphics::Loader::clear_scroll();
}

void play_music(uint32_t song_pack, uint8_t tune) {
    sound::upload_music_pack(song_pack);
    sound::send_raw(tune);
}

bool fading() { return wram::u8(kFades) != 0; }
bool confirmed() { return wram::u16(kPressed) & (kStart | kA); }
bool confirmed_on_any_pad() { return wram::u16(kPressedOnAnyPad) & (kStart | kA); }
uint16_t frame_count() { return wram::u16(kFrameCount); }

void copy_colours(uint32_t from, uint16_t to_offset, uint16_t bytes) {
    for (uint16_t i = 0; i < bytes; i += 2) wram::u16(kPaletteBuffer + to_offset + i) = wram::rom16(from + i);
}

}  // namespace scene

extern "C" {
void Scene_FadeIn(void) { scene::run(scene::fade_in); }     // CC:724F
void Scene_FadeOut(void) { scene::run(scene::fade_out); }   // CC:7290
void Scene_Idle(void) { Ret_RTL(); }
void Scene_DrawFrame(void) { scene::run([](scene::Task t) { t.draw(); }); }
}
