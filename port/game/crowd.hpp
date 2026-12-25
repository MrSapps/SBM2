// Arena 2: players that touch cannot walk through each other. Two or more that touch are a crowd; who walks
// away walks, who walks against another pushes it at half speed, and in a row the side that pushes harder wins.
//
// Replaces C0:69D8-7DD6, 7EAE-81A0 and 81DC-821B.
#pragma once
#include <cstdint>

namespace crowd {

// Which players touch (a bit for each pair) and, by that, the crowds: one, or two of two players each.
// A tunnel reads them: who goes in brings those along that touch it.
constexpr uint32_t kContacts = 0x7E5C8C, kTwoCrowds = 0x7E5C8E;
constexpr uint32_t kMembers = 0x7E5C90, kSecondPair = 0x7E5C98;   // a player's address each, 0-ended
constexpr uint32_t kMembersKept = 0x7E5C9C;                       // the same, before the second pair takes the place

// C0:69D8  Sets the speeds of all four players for this frame.
void move_players();

}  // namespace crowd
