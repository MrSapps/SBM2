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

// The tasks (scene.hpp).
extern "C" {
void Scenes_TitleOpen(void);              // CC:0C0C
void Scenes_TitleOpenWaited(void);        // CC:0D14, the exit of its frame wait
void Scenes_TitleRestart(void);           // CC:0D3A
void Scenes_TitleReopen(void);            // CC:0D63
void Scenes_TitleSettle(void);            // CC:0E61
void Scenes_TitleHold(void);              // CC:0EF9
void Scenes_TitleHoldWaited(void);        // CC:0F1A
void Scenes_TitleReady(void);             // CC:0F25
void Scenes_TitleMenu(void);              // CC:12D5
void Scenes_TitleDemo(void);              // CC:131D
void Scenes_TitleLeave(void);             // CC:1409
void Scenes_TitleSecretCode(void);        // CC:14C0
}
