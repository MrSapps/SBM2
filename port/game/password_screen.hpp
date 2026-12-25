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

// The tasks (scene.hpp).
extern "C" {
void Password_Open(void);          // CC:165C
void Password_Begin(void);         // CC:174D
void Password_Enter(void);         // CC:1767
void Password_Accepted(void);      // CC:17FC
void Password_Secret(void);        // CC:188B
void Password_Leave(void);         // CC:1902
void Password_Sign1(void), Password_Sign2(void), Password_Sign3(void), Password_Sign4(void);   // CC:1C53 - 1CA1
void Password_Sign(void);          // CC:1CDC
void Password_SignWrong(void);     // CC:1D34
void Password_SignRight(void);     // CC:1D3F
void Password_SignStays(void);     // CC:1D69
}
