// What a battle is played with, as the menu before it sets it: the words the battle reads, and the menu's own,
// which outlast a battle.
#pragma once
#include <cstdint>

#include "wram.hpp"

namespace battle_settings {

constexpr unsigned kPlayers = 4;

// The battle's.
constexpr uint32_t kPlayedBy = 0x7E5C4C;       // a word a player
enum PlayedBy : uint16_t { Person = 0, Computer = 1, Nobody = 2 };
constexpr uint32_t kCharacters = 0x7E5C44;     // a word a player
constexpr uint32_t kWins = 0x7E5E66;           // a word a player
constexpr uint32_t kTimeLimit = 0x7E5C54, kLevelOfComputers = 0x7E5C58;
constexpr uint32_t kBattlesToWin = 0x7E5C5A, kGoldenBomber = 0x7E5C5C;
constexpr uint32_t kChampion = 0x7E5C3C, kWinner = 0x7E5C3E, kPrize = 0x7E5C42;
constexpr uint16_t kNone = 0xFFFF;

// The menu's.
namespace menu {
constexpr uint32_t kPlayedBy = 0x7F4050;       // a word a player
constexpr uint32_t kLevelOfComputers = 0x001CA5, kBattlesToWin = 0x001CA7, kTimeLimit = 0x001CA9, kGoldenBomber = 0x001CAB;
constexpr uint32_t kChampion = 0x001CAF, kPrize = 0x001CB1;
constexpr uint32_t kPicks = 0x001CB7;          // a word a player: the character it is on
constexpr uint32_t kCharacters = 0x001CBF;     // a word a player: those of the last battle
constexpr uint32_t kMatch = 0x001CC7;
enum Match : uint16_t { Single = 1, Tag = 2 };
constexpr uint32_t kPlayerRow = 0x001CC9, kRuleRow = 0x001CCB, kArena = 0x001CCD;
}  // namespace menu

inline wram::Ref<uint16_t> of_player(uint32_t words, unsigned player) { return wram::u16(words + 2 * player); }

}  // namespace battle_settings
