// What a stage's soft blocks hide, and how many of them a battle takes away.
//
// Replaces C0:F50D, C0:1CEA, C1:2166, C1:21B8, C1:210C.
#pragma once

namespace stage {

// C0:F50D  A battle starts with some of its arena's soft blocks gone.
void thin_out_blocks();
// C0:1CEA  A battle's blocks draw from a pool of pictures, a stage's items get a block each.
void hide_items();

}  // namespace stage

extern "C" void Stage_ThinOutBlocks(void);
extern "C" void Stage_HideItems(void);
