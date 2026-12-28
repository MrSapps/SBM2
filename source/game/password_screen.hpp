// The password screen: four digits, looked up among the eleven passwords. Four signs beside them say whether it
// was one.
#pragma once
#include <array>
#include <cstdint>

namespace password_screen {

constexpr unsigned kDigits = 4;

// A row of digits: where each of them goes in the tile memory, and the tiles of 0 to 9.
void draw_digits(const uint16_t (&digits)[kDigits], const std::array<uint16_t, kDigits> &places, const std::array<uint16_t, 10> &tiles);

}  // namespace password_screen
