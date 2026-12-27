// Between the play and its scenes: the title after power-on, the scene that follows a stage or a battle, and the
// way from the menus into a demo, a new game or a battle.
#pragma once
#include "scene_record.hpp"

namespace scene_start {

// The title, behind a dark screen first.
void open_title();
void show_title();
// The play is over: the scene that follows it.
void leave_play();
void after_play();
// A task of a scene has asked for this.
void go_on_to(scene::Next next);

}  // namespace scene_start
