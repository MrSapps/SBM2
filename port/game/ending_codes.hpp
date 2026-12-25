// The ending (CC:37B5-41D4) is a chain of tasks, each leaving the code of the next one in its record. The codes
// that one part of the ending hands on to another are here.
//
//   ending_pictures.cpp  the story's last picture (CC:37CB-38E2), the photo and the epilogue (CC:400C-41D4)
//   ending_wheel.cpp     the wheel that turns and zooms in (CC:38E3-3B1E)
//   ending_credits.cpp   the credits typed on a zooming plane (CC:3B1F-3E79)
//   ending_cast.cpp      the shower of sprites over the credits (CC:3E7A-400B)
#pragma once
#include <cstdint>

namespace ending {

namespace code {
constexpr uint16_t kWheel = 0x38E3, kCredits = 0x3B1F, kCast = 0x3E7A, kPhoto = 0x400C;
constexpr uint16_t kPicture = 0x307D;     // the story picture's task (the map's: story_map.cpp)
}  // namespace code

// The tile set the wheel and the credits unpack (nibbles).
constexpr uint32_t kTiles = 0xC7D906;
// Mode 7 settings the plane is drawn with ($7F4010).
constexpr uint16_t kPlaneSettings = 0xC0;
// The sprite sizes of the ending's pictures and of its credits ($2101).
constexpr uint8_t kBigObjects = 0x63, kSmallObjects = 0x03;

}  // namespace ending
