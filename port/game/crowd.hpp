// Arena 2: players that touch cannot walk through each other. Two or more that touch are a crowd; who walks
// away walks, who walks against another pushes it at half speed, and in a row the side that pushes harder wins.
#pragma once
#include <cstdint>

namespace crowd {

// Sets the speeds of all four players for this frame.
void move_players();

}  // namespace crowd
