// What an object does in a frame by its kind (the players and what they set in motion; the enemies have
// their own dispatch, Enemy::dispatch).
#pragma once

#include "objects.hpp"

namespace object_kinds {

// A player leaves a cell that has turned solid; a bomb, an item, a block that is under way
// moves on.
void update_by_kind(Object o);

// A frame of an object that is not an enemy, in a stage of the normal game.
void update_in_stage(Object o);

}  // namespace object_kinds
