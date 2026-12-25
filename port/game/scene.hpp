// What the scenes' tasks are written with: the task that runs, and what a screen does when it opens.
//
// A task is a record of the scenes' list (scene_tasks.hpp) whose code runs once a frame. It keeps what it has to
// know in its record, and says there which code runs next; so a screen is a chain of short steps.
#pragma once
#include <cstdint>

#include "scene_tasks.hpp"
#include "wram.hpp"

namespace scene {

class Task {
public:
    // Fields of a record. Those from Wait on are the task's own: a screen gives them their meaning.
    static constexpr uint16_t Flags = 0x0E;       // byte: the sprite's palette and priority (scene_tasks.cpp)
    static constexpr uint16_t X = 0x11, Y = 0x14;
    static constexpr uint16_t Wait = 0x20;
    static constexpr uint16_t NextScene = 0x3C;   // the screen's own task: the code of the scene to go on to

    explicit Task(uint16_t record) : record_(record) {}

    uint16_t record() const { return record_; }
    wram::Ref<uint16_t> u16(uint16_t field) const { return wram::u16(kRecords + record_ + field); }
    wram::Ref<uint8_t> u8(uint16_t field) const { return wram::u8(kRecords + record_ + field); }
    void set_pointer(uint16_t field, uint32_t pointer) const;

    // The code (of the CC bank) that runs from the next frame on.
    void go_on_at(uint16_t code) const { set_pointer(0, kCodeBank | code); }
    // A new task beside this one, where this one is.
    void start(uint16_t code) const { (void)start(code, scene_task::TaskList::kDefaultPriority); }
    std::optional<Task> start(uint16_t code, uint8_t priority) const;
    // CC:78B5  The task is over.
    void end() const { scene_task::TaskList::remove(record_); }
    // The scene is over: the game goes on at `code` of the CC bank after this frame.
    void leave_for(uint16_t code) const;

    // Counts a frame of `field`; true when that was the last one.
    bool waited(uint16_t field = Wait) const { return --u16(field) == 0; }

    void place(uint16_t x, uint16_t y) const { u16(X) = x; u16(Y) = y; }
    void show(uint32_t script) const { scene_task::Animation(record_).start(script); }
    // Draws a frame of the animation. True when it was the last one (it starts again).
    bool draw() const;

private:
    static constexpr uint32_t kRecords = 0x7F0000, kCodeBank = 0xCC0000;
    uint16_t record_;
};

// Runs a step for the task the scene loop is at (a hook adapter's body).
void run(void (*step)(Task));

// ---- a screen opens ----

// The lists of what a screen shows (ROM): its tile banks, its palettes, its picture blocks.
struct Graphics { uint32_t banks, palettes, blocks; };
void load_graphics(const Graphics &g);
void play_music(uint32_t song_pack, uint8_t tune);

// ---- while it is there ----

// The fade in or out is not done yet.
bool fading();
// Start or A was pressed.
bool confirmed();
uint16_t frame_count();

// CC:724F, 7290  The tasks that light and darken the screen.
constexpr uint16_t kFadeIn = 0x724F, kFadeOut = 0x7290;
// CC:135C  A task that does nothing.
constexpr uint16_t kIdle = 0x135C;

// Colours of the palette buffer: a row of 16.
constexpr uint32_t kPaletteBuffer = 0x7E2420;
constexpr uint16_t kRowBytes = 0x20;
void copy_colours(uint32_t from, uint16_t to_offset, uint16_t bytes = kRowBytes);

}  // namespace scene

extern "C" {
void Scene_FadeIn(void);
void Scene_FadeOut(void);
void Scene_Idle(void);
}
