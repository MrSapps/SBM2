// The rules around the players (docs/restructure-plan.md, "Core module plan"): diseases that jump from
// player to player, when a battle or a stage is over, who won, the golden bomber.
//
// Replaces C0:05EA with 02AB / 0445 / 055A / 01EE, C0:0A38 with 0A27 / 0AC8, C1:363E, C0:0B05 with
// 0B52, C0:0B8A and C0:0D34.
#pragma once
#include <cstdint>

namespace match {

// Who won a battle: a player's number (in a team battle: the team's, 0 or 1).
constexpr uint16_t kNobody = 0xFFFF;

// C0:0D34  Power-on and every return to the title: no golden bomber, no score, the music stops.
void reset();
// C0:0B8A  The winner of the last battle starts as the golden bomber (when the option is on).
void crown_last_winner();
// C0:05EA  Every battle frame: two players on one cell swap diseases (once a meeting).
void swap_diseases();
// C0:0A38  Every battle frame: whether it is over (one player or team left, the demo's time is up);
// then the frames until it closes run down.
void check_battle_over();
// C1:363E  Every frame of a normal stage: left, lost, or (the demo) out of time.
void check_stage_over();
// C0:0B05  Works out the winner of the battle that closes.
void find_winner();

}  // namespace match
