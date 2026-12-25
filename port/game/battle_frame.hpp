// A frame of a battle: everything on the field, one after the other.
//
// Replaces C0:1E1D.
#pragma once

namespace battle_frame {

// C0:1E1D  While the screen is dark or fading the objects are drawn but do nothing.
void update_objects();

}  // namespace battle_frame

extern "C" void BattleFrame_UpdateObjects(void);
