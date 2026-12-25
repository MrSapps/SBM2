// A stage's or a battle's graphics and maps, from the ROM to the work area, the cell maps and video memory.
//
// Replaces C0:1EE8-2024, F05B-F2A0, F36F-F3E4, F5AF-F601, F672-F815, F840, C1:0EEE.
#pragma once

namespace stage {

// C0:1EE8  The tiles of what moves about.
void load_object_tiles();
// C1:0EEE  ... and those of the stage's introduction.
void load_intro_tiles();
// C0:F1E0  The tiles of the field.
void load_background();
// C0:F3E4  The field, cell by cell, with what its blocks hide; the third layer; where it is on screen.
void build_field();

}  // namespace stage

extern "C" void Stage_LoadObjectTiles(void);
extern "C" void Stage_LoadIntroTiles(void);
extern "C" void Stage_LoadBackground(void);
extern "C" void Stage_BuildField(void);
