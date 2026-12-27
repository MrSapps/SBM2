// The password screen: four digits, looked up among the eleven passwords. Four signs beside them say whether it
// was one.
//
// Replaces CC:165C - 1D6D.
#pragma once
#include <cstdint>

namespace password_screen {

constexpr unsigned kDigits = 4;
constexpr uint32_t kPasswords = 0xCC0000;      // (ROM) their digits, a byte each

// CC:1ABA  A row of the digits entered: `cells` has the video memory words of its places, `tiles` the pictures
// of the digits.
void draw_digits(uint32_t cells, uint32_t tiles);

}  // namespace password_screen
