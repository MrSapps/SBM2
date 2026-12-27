// The things of a dead player go back onto the field of a battle: they are put in a line, and each
// frame one of it turns up on a free cell.
#pragma once
#include <cstdint>

namespace player { class Player; }


namespace field_items {

// Everything `p` has collected joins the line; the free cells are listed for it.
void give_back(const player::Player &p);

// Every battle frame: the first in line turns up on a random one of the listed cells. If
// something is there by now, it is lost.
void put_next();

}  // namespace field_items
