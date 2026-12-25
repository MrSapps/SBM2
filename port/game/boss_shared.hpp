// What several bosses share: the colours, tile blocks and scene maps their setups load, the records' common fields.
#pragma once
#include <cstdint>

#include "wram.hpp"

namespace bombs { class Bomb; }
namespace player { class Player; }

namespace boss_shared {

inline constexpr uint8_t kBank = 0xCC;   // the boss code and its tables
inline constexpr uint32_t rom(uint16_t address) { return uint32_t(kBank) << 16 | address; }
inline constexpr uint16_t kIntroFlickerAbove = 0xC0;  // the intro flickers while this many frames are left
inline constexpr uint16_t kFlickerX = 0x100;          // x bit toggled by the flicker (on / off screen)
inline constexpr uint16_t kOffScreenX = 0x180;
inline constexpr uint16_t kFlameSenseList = 0xA31E;   // 5x5 grid of sense points
inline constexpr uint16_t kExplosionChild = 0xA90B;   // the object that plays the death blast
inline constexpr uint16_t kExplosionCallbackField = 0x30;
inline constexpr uint16_t kBossController = 0x1000;   // the boss controller record (the sparks cluster round it)
inline constexpr uint16_t kBossFrameCount = 0x1C7A;   // BossEngineTick counts frames here
inline constexpr uint16_t kPaletteWords = 16;
inline constexpr uint16_t kSplitCallbackField = 0x30, kSplitTimerField = 0x3A, kSplitFrames = 0x40;
inline constexpr uint16_t kObjectX = 0x10, kObjectY = 0x18;   // position of an Object
inline constexpr uint32_t kScriptCursor = 0x79;
void add_score(uint16_t hundreds);   // C:96AF
// The setup of the fight (C:97F0). Colours go to $7E:to (sixteen of them), the picture of the
// parts is a map of 8 x 16 tiles looked up in a table of words and written to the scene buffer,
// the tile blocks are uploaded to video memory.
struct Colours { uint32_t from; uint16_t to; };
inline constexpr uint32_t kSceneMap = 0xC77F32, kSceneMapWords = 0xC77FB2, kSceneBuffer = 0x7F1080;
inline constexpr uint16_t kSceneRows = 8, kSceneColumns = 16, kSceneRowStride = 0x40, kSceneRecord = 6;
struct TileBlock { uint32_t from; uint16_t video; };
void request(const TileBlock &block);   // for the upload that follows (C:E3E1, over the next frames)
inline constexpr uint16_t kSunFirstPosition[2] = {0x0180, 0x0040};
// C:E3D0  Sixteen colours.
void copy_colours(uint32_t to, uint32_t from);
void expand_scene_map(uint32_t map, uint32_t words, uint32_t buffer);
inline constexpr uint16_t kBlastFrames = 0x140;
inline constexpr uint8_t kLandedBombRange = 9;
inline constexpr uint16_t kLandedBombKind = 0x02;      // what the player's last bomb kind becomes (+$42)
inline constexpr uint16_t kBombMemoryTop = 0x4800;     // where a search of all 40 bomb slots ends
// C:B1FB  A bomb of the player is put on the cell, about to go off. When all the slots are taken
// the bomb is the (nonexistent) one past the last, and what the callers do to it goes there.
bombs::Bomb put_down_bomb(player::Player owner, uint16_t cell, uint16_t gfx);
// What the boss bombs do once it is down: it counts as placed and its blast is worked out like a
// placed bomb's.
void set_off_put_down_bomb(player::Player owner, bombs::Bomb bomb);
inline constexpr uint16_t kChaseTurnFrames = 0x10, kHeadingSpeeds = 0xE12F;

}  // namespace boss_shared
