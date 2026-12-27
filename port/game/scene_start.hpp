// Between the play and its scenes: the title after power-on, the scene that follows a stage or a battle, and the
// way from the menus into a demo, a new game or a battle.
//
// Replaces CC:0157 - 03E0 and CC:26E9 - 28F5.
#pragma once
#include <cstdint>

namespace scene_start {

// The title, behind a dark screen first.
void open_title();
void show_title();
// The play is over: the scene that follows it.
void leave_play();
void after_play();
// A task of a scene has asked for another scene, or for the play (scene_codes.hpp).
void go_on_at(uint16_t scene);

}  // namespace scene_start
