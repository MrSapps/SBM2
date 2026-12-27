// A stage or a battle starts: the variables of its frames, the window it scrolls in, the players and their
// kits, the music.
#pragma once
#include <cstdint>

namespace player { class Player; }

namespace stage {

// Nothing has happened yet and the screen is dark.
void reset_for_stage();
void reset_for_battle();

// How far the stage scrolls, and where it starts.
void load_window();
uint32_t window_record();            // (data) of the stage: the player's start, then the window

// The players at their places, with what they own.
void place_player();
void place_players_for_battle();
// In a world's last two stages it stands still, facing the boss.
void face_the_boss(const player::Player &p);
// What the player owns, kept for the next stage.
void keep_kit();

void play_stage_music();
void play_intro_music();
void play_battle_music();

}  // namespace stage
