// A stage's or a battle's graphics and maps, from the data to the work area, the cell maps and tile memory.
#pragma once

namespace stage {

// The tiles of what moves about.
void load_object_tiles();
// ... and those of the stage's introduction.
void load_intro_tiles();
// The tiles of the field.
void load_background();
// The field, cell by cell, with what its blocks hide; the third layer; where it is on screen.
void build_field();

}  // namespace stage
