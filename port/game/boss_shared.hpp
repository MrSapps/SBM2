// What several bosses share: the colours, tile blocks and scene maps their setups load, the records' common fields.
#pragma once
#include <cstdint>

#include "wram.hpp"
#include "data.hpp"

namespace bombs { class Bomb; }
namespace player { class Player; }

namespace boss_shared {

inline constexpr uint16_t kIntroFlickerAbove = 0xC0;  // the intro flickers while this many frames are left
inline constexpr uint16_t kFlickerX = 0x100;          // x bit toggled by the flicker (on / off screen)
inline constexpr uint16_t kOffScreenX = 0x180;
inline constexpr data::Ref kFlameSenseList = data::Name::BossFlameSenseList;   // 5x5 grid of sense points
inline constexpr uint16_t kBossController = 0;   // the place of the boss itself (or what controls it)
inline constexpr uint16_t kSplitFrames = 0x40;
void add_score(uint16_t hundreds);   // C:96AF
// The setup of the fight (C:97F0). Colours go to $7E:to (sixteen of them), the picture of the
// parts is a map of 8 x 16 tiles looked up in a table of words and written to the scene buffer,
// the tile blocks are uploaded to video memory.
struct Colours { data::Ref from; int row; };
inline constexpr data::Ref kSceneMap = data::Name::BossSharedSceneMap, kSceneMapWords = data::Name::BossSharedSceneMapWords;
inline constexpr uint16_t kSceneRows = 8, kSceneColumns = 16, kSceneRowStride = 32, kSceneRecord = 6;
struct TileBlock { data::Ref from; uint16_t video; };   // for BossEngine::upload_tiles
inline constexpr uint16_t kSunFirstPosition[2] = {0x0180, 0x0040};
void expand_scene_map(uint32_t map, uint32_t words);
inline constexpr uint16_t kBlastFrames = 0x140;
inline constexpr uint8_t kLandedBombRange = 9;
inline constexpr uint16_t kLandedBombKind = 0x02;
// A bomb is put on the cell, about to go off. (It passes for one of the first player's, but does not count as placed.) When all the slots are taken
// the bomb is the (nonexistent) one past the last, and what the callers do to it goes there.
bombs::Bomb put_down_bomb(uint16_t cell, uint16_t gfx);
// What the boss bombs do once it is down: its blast is worked out like a placed bomb's.
void set_off_put_down_bomb(bombs::Bomb bomb);
inline constexpr data::Ref kHeadingSpeeds = data::Name::BossHeadingSpeeds;
inline constexpr uint16_t kChaseTurnFrames = 0x10;

}  // namespace boss_shared
