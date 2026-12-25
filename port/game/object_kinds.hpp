// What an object does in a frame by its kind (the players and what they set in motion; the enemies have
// their own dispatch, Enemy::dispatch).
//
// Replaces C0:8230 with its table at C0:826D, and C1:5383.
#pragma once

#include "objects.hpp"

namespace object_kinds {

// C0:8230  A player leaves a cell that has turned solid; a bomb, an item, a block that is under way
// moves on.
void update_by_kind(Object o);

// C1:5383  A frame of an object that is not an enemy, in a stage of the normal game.
void update_in_stage(Object o);

}  // namespace object_kinds

extern "C" void ObjectKinds_Update(void);
