// The things of a dead player go back onto the field of a battle: they are put in a line, and each
// frame one of it turns up on a free cell.
//
// Replaces C0:9712 (the free cells), C0:97A0 (a dead player's things), C0:9615, 963E and 96B9 (one
// of them turns up).
#pragma once
#include <cstdint>

namespace player { class Player; }


namespace field_items {

// C0:97A0  Everything `p` has collected joins the line; the free cells are listed for it.
void give_back(const player::Player &p);

// C0:9615  Every battle frame: the first in line turns up on a random one of the listed cells. If
// something is there by now, it is lost.
void put_next();

}  // namespace field_items

extern "C" void FieldItems_PutNext(void);
