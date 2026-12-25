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
// The brightness, then the tasks of the list. A task may wait for frames itself: the loop is then entered again
// when it returns, and goes on with the one after it.
void run_list();
void run_from(uint16_t task);
// CC:013C  The palettes' fades; then the scene that a task has asked for, or the next frame.
void end_frame();

}  // namespace scene_loop

extern "C" void SceneLoop_Step(void);
