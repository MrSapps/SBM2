// The cells of a stage that do something, found once as it starts: switches, buttons, gold panels ...
//
// Replaces C1:2451-2675, C1:226F.
#pragma once

namespace stage {

// C1:2451
void find_special_cells();
// C1:2609  The light switch of world 5, in either position.
void find_light_switch();
// C1:226F
void clear_blast_map();

}  // namespace stage

extern "C" void Stage_FindSpecialCells(void);
extern "C" void Stage_ClearBlastMap(void);
