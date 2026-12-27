// Values that several modules need and no single one owns.
#pragma once
#include <cstdint>

inline constexpr uint16_t kListEnd = 0xFFFF;          // closes the lists of objects, cells and places
inline constexpr uint16_t kAnimationOver = 0x0FFF;    // Object::Timer: the animation has ended
inline constexpr uint16_t kPlayers = 4;               // the first four object records
inline constexpr uint16_t kFirstNonPlayer = 0x8400;   // the record behind them
