// The screens of the game that are not the play field: what a screen's own task starts with.
#pragma once
#include "scene_record.hpp"

namespace screens {

using scene::Task;

void intro(Task t);
void title(Task t), title_after_banner(Task t);     // (the banner leads to it without its fade)
void password(Task t);

void battle_menu(Task t), battle_rules(Task t);     // (the arena select goes back to the rules)
void arena_select(Task t);
void tie(Task t);
void results(Task t), results_of_teams(Task t);
void champion(Task t);
void lottery(Task t);

void story_map(Task t);                             // of a new game
void story_after_world1(Task t), story_after_world2(Task t), story_after_world3(Task t), story_after_world4(Task t);
void continue_game(Task t);

void ending(Task t), ending_wheel(Task t), ending_credits(Task t), ending_photo(Task t);

}  // namespace screens
