// The title screen: the scene's own task (opening, settling, the menu, the choice) and the tasks of its logo,
// background and cursor (title_sprites.cpp).
#pragma once
#include <cstdint>

namespace title {

// The codes of the tasks (CC bank) that name each other.
namespace code {
constexpr uint16_t kMenu = 0x12D5;
constexpr uint16_t kLogoLogic = 0x151E, kCursorOpen = 0x151F, kCursorShown = 0x154A, kCursorMove = 0x1577;
}  // namespace code

// The row of the menu the cursor is on (the screen's own task, +$30).
constexpr uint32_t kSelectedRow = 0x7F0030;
enum Row : uint16_t { NormalGame = 0, Battle = 1, Password = 2 };

}  // namespace title

namespace title_screen {

// What the screen's own task does a frame after the title has opened, and after it has settled.
void opened(uint16_t record);
void credits_shown(uint16_t record);

}  // namespace title_screen
