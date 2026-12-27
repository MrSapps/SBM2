// What a stage's soft blocks hide, and how many of them a battle takes away.
#pragma once

namespace stage {

// A battle starts with some of its arena's soft blocks gone.
void thin_out_blocks();
// A battle's blocks draw from a pool of pictures, a stage's items get a block each.
void hide_items();

}  // namespace stage
