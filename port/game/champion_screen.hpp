// The champion screen (CC:5213-5A60): the codes its tasks run, which the screen starts and the crowd and the
// confetti (champion_crowd.cpp) are made of.
#pragma once
#include <cstdint>

namespace champion {

namespace code {
constexpr uint16_t kPlay = 0x537E, kShow = 0x53CC, kLeave = 0x5420;
constexpr uint16_t kCheer = 0x56AC, kBomberRuns[] = {0x5727, 0x5762, 0x579B, 0x57D4};
constexpr uint16_t kBomberSingle = 0x5890, kBomberTeam = 0x593A;
constexpr uint16_t kConfetti = 0x5957, kConfettiFall = 0x59F1;
}  // namespace code

}  // namespace champion
