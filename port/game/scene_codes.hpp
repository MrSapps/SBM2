// The codes (CC bank) of the screens that others hand over to.
#pragma once
#include <cstdint>

namespace scene::to {

constexpr uint16_t kRestart = 0x0157;        // back to the start of the game (scene_start.cpp)
constexpr uint16_t kDemo = 0x0204;
constexpr uint16_t kTitle = 0x0C0C;          // the title with its music, graphics and tasks
constexpr uint16_t kTitleAgain = 0x0D63;     // the same without the fade (after the banner)
constexpr uint16_t kPassword = 0x165C;
constexpr uint16_t kBattleMenu = 0x1D6E;
constexpr uint16_t kNewGame = 0x02B0;
constexpr uint16_t kBattle = 0x02C4;         // into a battle with the settings the menu has
constexpr uint16_t kStageStart = 0x26E9;     // the next stage
constexpr uint16_t kStageRestart = 0x26FC;   // the same stage or battle again
constexpr uint16_t kStoryMap = 0x2D5F;        // the map of the worlds, a new game
constexpr uint16_t kChampion = 0x5213;
constexpr uint16_t kLottery = 0x5B0E;
constexpr uint16_t kArenaChange = 0x6295;    // the preview of an arena changes
constexpr uint16_t kBattleRules = 0x2286;    // the rules of the battle menu (the arena select goes back to it)

}  // namespace scene::to
