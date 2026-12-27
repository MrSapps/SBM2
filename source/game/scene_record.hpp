// What a task of a scene keeps: see scene.hpp.
#pragma once
#include <cstdint>

namespace scene {
class Task;

// What comes when a scene is over.
enum class Next : uint8_t {
    None,
    Restart,       // the title, from the start
    Demo,
    NewGame,
    Battle,        // with the settings of the menu
    Stage,         // the next one
    StageAgain,    // the same stage or battle
};
}  // namespace scene

struct TaskRecord {
    // What it does in a frame (scene::Task::go_on); none: the record is free.
    using State = void (*)(scene::Task);
    State state;
    State kept;                        // what it goes on with once something else is done
    scene::Next next;                  // of the screen's own task

    // The list they run in, by priority.
    uint8_t priority;
    uint16_t before, after;

    // Its picture: an animation (scene_tasks.hpp).
    uint32_t script;
    uint8_t pictures, picture, picture_frames;    // how many, the current one, the frames it stays
    uint8_t look;                      // the palette, in front of or behind the layers, turned over
    uint16_t x, y;
    uint8_t x_fraction, y_fraction;

    uint16_t wait;                     // frames, until it does something else
    alignas(4) unsigned char own[24];  // what a screen keeps besides (scene::Task::own)
};

// The first is the screen's own; then come the head of the list, its tail, and the tasks in it.
constexpr uint16_t kMostTasks = 65;
