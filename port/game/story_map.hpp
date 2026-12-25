// The map of the five worlds, each with its castle: at the start of a new game, and after a world is won, when
// its castle burns down and the way to the next one appears.
//
// Replaces CC:2D5F - 37C9.
#pragma once

namespace story_map {

// CC:37B5  The sky behind the map: a line up every other frame.
void scroll_sky();

}  // namespace story_map

// The tasks (scene.hpp).
extern "C" {
void StoryMap_OpenFirst(void);        // CC:2D5F  a new game
void StoryMap_WatchFirst(void);       // CC:2E49
void StoryMap_LeaveFirst(void);       // CC:2E9F
void StoryMap_OpenAfterWorld1(void);  // CC:356E
void StoryMap_OpenAfterWorld2(void);  // CC:35D8
void StoryMap_OpenAfterWorld3(void);  // CC:362F
void StoryMap_OpenAfterWorld4(void);  // CC:3675
void StoryMap_Watch(void);            // CC:372E
void StoryMap_Leave(void);            // CC:3780
void StoryMap_Castle1Burns(void), StoryMap_Castle1(void);   // CC:2EDB, 2EE6
void StoryMap_Castle2Burns(void), StoryMap_Castle2(void);   // CC:2F4C, 2F57
void StoryMap_Castle3Burns(void), StoryMap_Castle3(void);   // CC:2FBD, 2FC8
void StoryMap_Castle4Burns(void), StoryMap_Castle4(void);   // CC:301D, 3028
void StoryMap_Castle5Burns(void), StoryMap_Castle5(void);   // CC:307D, 3088
void StoryMap_Castle(void);           // CC:30EE
void StoryMap_WayTo1(void), StoryMap_WayTo2(void), StoryMap_WayTo3(void), StoryMap_WayTo4(void), StoryMap_WayTo5(void);
void StoryMap_Way(void);              // CC:3330
void StoryMap_FireStart(void);        // CC:3365
void StoryMap_Fire(void);             // CC:33B0
void StoryMap_BlastStart(void);       // CC:343D
void StoryMap_Blast(void);            // CC:3468
void StoryMap_Castle1Lights(void), StoryMap_Castle2Lights(void), StoryMap_Castle5Lights(void);   // CC:3473, 34DB, 3515
}
