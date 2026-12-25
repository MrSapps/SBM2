// Between the play and its scenes: the title after power-on, the scene that follows a stage or a battle, and the
// way from the menus into a demo, a new game or a battle.
//
// Replaces CC:0157 - 03E0 and CC:26E9 - 28F5.
#pragma once

extern "C" {
void SceneStart_Step(void);      // CC:0157 (the title), CC:273E (after a stage), and where their waits end
void SceneStart_Demo(void);      // CC:0204
void SceneStart_NewGame(void);   // CC:02B0
void SceneStart_Battle(void);    // CC:02C4
void Scenes_StageStart(void);          // CC:26E9  the next stage
void Scenes_StageRestart(void);        // CC:26FC  the same stage or battle again
void Scenes_StageRestartSetup(void);   // CC:270F  the same with the picture chip's registers set up again
}
