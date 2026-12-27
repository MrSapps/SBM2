// The password screen: four digits, looked up among the eleven passwords. Four signs beside them say whether it
// was one.
#pragma once
#include "data.hpp"
#include <cstdint>

namespace password_screen {

constexpr unsigned kDigits = 4;
constexpr data::Ref kPasswords = data::Name::Passwords;      // (data) their digits, a byte each

// A row of digits: `cells` has the tile memory words of its places, `tiles` the pictures
// of the digits.
void draw_digits(const uint16_t (&digits)[kDigits], uint32_t cells, uint32_t tiles);

}  // namespace password_screen
