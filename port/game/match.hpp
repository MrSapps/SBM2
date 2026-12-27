// The rules around the players (docs/restructure-plan.md, "Core module plan"): diseases that jump from
// player to player, when a battle or a stage is over, who won, the golden bomber.
#pragma once
#include <cstdint>

namespace match {

// Who won a battle: a player's number (in a team battle: the team's, 0 or 1).
constexpr uint16_t kNobody = 0xFFFF;

// Power-on and every return to the title: no golden bomber, no score, the music stops.
void reset();
// The winner of the last battle starts as the golden bomber (when the option is on).
void crown_last_winner();
// Every battle frame: two players on one cell swap diseases (once a meeting).
void swap_diseases();
// Every battle frame: whether it is over (one player or team left, the demo's time is up);
// then the frames until it closes run down.
void check_battle_over();
// Every frame of a normal stage: left, lost, or (the demo) out of time.
void check_stage_over();
// Works out the winner of the battle that closes.
void find_winner();

}  // namespace match
