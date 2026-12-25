// The lists of the live objects, made anew each frame: the objects themselves, the cell each stands on,
// and the cell each is heading for (enemies keep out of each other's way with them).
//
// Replaces C1:540F, C0:28F6, C1:0592, C1:05F7, C1:0652, C0:1EB1 with 1ED5, C0:1D91 with 2460 / 2153, and C1:531D.
#pragma once

namespace object_list {

// C0:1EB1  Stage setup: no objects, no sprites, the frame counters start at 0.
void reset();
// C0:1D91  Stage setup: the players and whatever else the stage starts with, one slot after another.
void create_stage_objects();
// C1:540F  A stage: objects that are dormant or cannot be met count as standing nowhere.
void rebuild();
// C0:28F6  A battle: all slots, without the cells they are heading for.
void rebuild_for_battle();
// C1:0592  The players' cells ahead.
void note_player_headings();
// C1:05F7  Everybody's (in a battle).
void note_all_headings();
// C1:0652  Player 1 again, after it moved.
void note_first_player_heading();
// C1:531D  The exit stays shut while an enemy that counts is alive.
void update_exit_blocked();

}  // namespace object_list
