// The loop of everything outside the play field: menus, cutscenes, results. Once a frame the picture is brought
// up to date, then the screen's own task runs, and then the tasks of the list (scene_tasks.hpp).
//
// Replaces CC:003C - 0156.
#pragma once
#include <cstdint>

namespace scene_loop {

// CC:003C  To the next frame.
void wait_for_frame();
// CC:0054  The frame's picture and the pads, then the screen's own task.
void begin_frame();
// The brightness, then the tasks of the list, one after the other (a task may wait for frames itself). At the end
// the palettes' fades, and the scene that a task has asked for, or the next frame.
void run_list();
void run_task_after(uint16_t task);
}  // namespace scene_loop
