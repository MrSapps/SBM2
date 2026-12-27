// What the scenes' tasks are written with: the task that runs, and what a screen does when it opens.
//
// A task is a function that runs once a frame, and what it has to know from frame to frame. It says itself which
// function goes on from the next frame; so a screen is a chain of short steps.
#pragma once
#include <cstdint>
#include <optional>
#include <type_traits>

#include "data.hpp"
#include "state.hpp"

namespace scene {

class Task {
public:
    using State = TaskRecord::State;

    explicit Task(uint16_t number) : number_(number) {}

    uint16_t number() const { return number_; }
    TaskRecord *operator->() const { return &g_state->scene.tasks[number_]; }
    // What the task keeps for itself: all zero when it starts.
    template <class Own> Own &own() const {
        static_assert(sizeof(Own) <= sizeof(TaskRecord::own) && std::is_trivially_copyable<Own>::value);
        return *reinterpret_cast<Own *>((*this)->own);
    }

    bool does(State state) const { return (*this)->state == state; }
    void go_on(State state) const { (*this)->state = state; }
    // A new task beside this one, where this one is.
    void start(State state) const;
    std::optional<Task> start(State state, uint8_t priority) const;
    void end() const;
    // The scene is over: `next` comes after this frame.
    void leave_for(Next next) const;
    // What the task does is taken up again after something else.
    void keep(State state) const { (*this)->kept = state; }
    void resume() const { go_on((*this)->kept); }

    // Counts a frame; true when that was the last one.
    bool waited() const { return waited((*this)->wait); }
    static bool waited(uint16_t &frames) { return --frames == 0; }

    void place(uint16_t x, uint16_t y) const;
    // By a speed in 256ths of a pixel, with a sign.
    void move_x(uint16_t speed) const;
    void move_y(uint16_t speed) const;
    void show(uint32_t script) const;
    // Draws a frame of the animation. True when it was the last one (it starts again).
    bool draw() const;

private:
    uint16_t number_;
};

// The screen's own task, which the others follow.
inline Task screen_task() { return Task(0); }
// The first task of the list that does this.
std::optional<Task> find(Task::State state);

// ---- tasks that many screens have ----

// Light and darken the screen, and are over.
void fade_in(Task t);
void fade_out(Task t);
void idle(Task t);
// Only shows its animation.
void show(Task t);

// ---- a screen opens ----

// The lists of what a screen shows (data): its tile banks, its palettes, its picture blocks.
struct Graphics { data::Ref banks, palettes, blocks; };
void load_graphics(const Graphics &g);
// The parts of it, for the screens that load them in another order.
void load_banks(uint32_t list);
void load_palettes(uint32_t list);
void play_music(sound::Music music, int tune);

// ---- while it is there ----

// The fade in or out is not done yet.
bool fading();
// Start or A was pressed.
bool confirmed();
// The same, on any of the pads.
bool confirmed_on_any_pad();
uint16_t frame_count();

// `count` colours from the data, to the one with number `first` on.
void copy_colours(uint32_t from, int first, int count = 16);

}  // namespace scene
