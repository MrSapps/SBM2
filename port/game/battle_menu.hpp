// The menu before a battle: the kind of match, who plays and as whom, the rules. The arena is picked after it
// (arena_select.cpp).
//
// Replaces CC:1D6E - 2398.
#pragma once

// The tasks (scene.hpp).
extern "C" {
void BattleMenu_Open(void);           // CC:1D6E
void BattleMenu_DrawPointers(void);   // CC:1EDB  the lists are drawn, a screen a frame
void BattleMenu_DrawPlayers(void);    // CC:1EF5
void BattleMenu_DrawTeams(void);      // CC:1F0B
void BattleMenu_DrawRules(void);      // CC:1F21
void BattleMenu_Match(void);          // CC:1F52
void BattleMenu_ShowTeams(void);      // CC:1FCA
void BattleMenu_Teams(void);          // CC:2002
void BattleMenu_ShowPlayers(void);    // CC:20BE
void BattleMenu_Players(void);        // CC:20F6
void BattleMenu_OpenRules(void);      // CC:2286
void BattleMenu_ShowRules(void);      // CC:22D5
void BattleMenu_Rules(void);          // CC:22F7
}
