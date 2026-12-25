// A stage or a battle starts: the variables of its frames, the window it scrolls in, the players and their
// kits, the music.
//
// Replaces C1:56EC, C0:0D55 (stage_reset.cpp); C1:3978, 3A13 (stage_window.cpp); C1:3C17, 3A7C, 3ACC, 3B07,
// 3B9B, 0245, C0:1B9B, 1A38, 1AF3, 190D, 19CB, 1D63, 1D7A (player_start.cpp); C1:0319, 0399, 0E8D (stage_music.cpp).
#pragma once
#include <cstdint>

namespace player { class Player; }

namespace stage {

// C1:56EC, C0:0D55  Nothing has happened yet and the screen is dark.
void reset_for_stage();
void reset_for_battle();

// C1:3978  How far the stage scrolls, and where it starts.
void load_window();
uint32_t window_record();            // (ROM) of the stage: the player's start, then the window

// C1:3C17, C0:1B9B  The players at their places, with what they own.
void place_player();
void place_players_for_battle();
// C1:3ACC  In a world's last two stages it stands still, facing the boss.
void face_the_boss(const player::Player &p);
// C1:3B07  What the player owns, kept for the next stage.
void keep_kit();

// C1:0319, C1:0E8D, C0:0399
void play_stage_music();
void play_intro_music();
void play_battle_music();

}  // namespace stage

extern "C" {
void Stage_ResetForStage(void);
void Stage_ResetForBattle(void);
void Stage_LoadWindow(void);
void Stage_PlacePlayer(void);
void Stage_PlacePlayersForBattle(void);
void Stage_KeepKit(void);
void Stage_PlayMusic(void);
void Stage_PlayIntroMusic(void);
void Stage_PlayBattleMusic(void);
}
