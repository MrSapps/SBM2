// Between the play and its scenes: the title after power-on, the scene that follows a stage or a battle, and the
// way from the menus into a demo, a new game or a battle.
//
// Replaces CC:0157 - 03E0 and CC:273E - 28F5.
#pragma once

extern "C" {
void SceneStart_Step(void);      // CC:0157 (the title), CC:273E (after a stage), and where their waits end
void SceneStart_Demo(void);      // CC:0204
void SceneStart_NewGame(void);   // CC:02B0
void SceneStart_Battle(void);    // CC:02C4
}
