// See tile_memory.hpp.
#include "tile_memory.hpp"

#include <algorithm>

#include "picture.hpp"
#include "tiles.hpp"
#include "wram.hpp"

namespace core {
namespace {

constexpr TileCopy kObjectTiles = {0x6000, 0x7F6000, 0x4000};
constexpr TileCopy kStageTiles = {0x0000, 0x7F6000, 0x8000};
constexpr TileCopy kLayer3Tiles = {0x5000, 0xC90000, 0x1000};
constexpr TileCopy kStageMap = {0x4000, 0x7FA000, 0x1F40};
constexpr TileCopy kMapRows = {0x4060, 0x7FA0C0, 0x0340};
constexpr TileCopy kSpriteTiles = {0x6000, 0x7E7800, 0x0400};
constexpr TileCopy kPlayerTilesUpper = {0x6000, 0x7E7800, 0x0080};
constexpr TileCopy kPlayerTilesLower = {0x6100, 0x7E7A00, 0x0080};
constexpr uint16_t kStatusBar = 0x5C00, kStatusBarBytes = 0x00C0;
constexpr uint32_t kStatusBarNormal = 0xC33C99, kStatusBarBattle = 0xC33D59, kStatusBarTeam = 0xC33E19;
constexpr uint16_t kLayer3Map = 0x5800, kLayer3MapWords = 0x0800;

constexpr uint32_t kSpriteTilesDirty = 0xBB;           // the sprites' tiles were rebuilt
constexpr uint16_t kModeHoldsMap = 0x0800;             // (GameModeFlags) no map rows are sent
constexpr uint16_t kModeTeamBattle = 0x2000;

uint16_t g_at;                                         // (each writer seeks first)

uint16_t &word(uint16_t at) { return picture().words[at & (video::kWords - 1)]; }
bool map_is_held() { return wram::u16(wram::addr::GameModeFlags) & kModeHoldsMap; }

}  // namespace

void TileMemory::copy(const TileCopy &c) {
    // (a source stays in its bank)
    const auto byte = [&c](uint32_t i) { return PeekLong8((c.source & 0xFF0000) | uint16_t(c.source + i)); };
    for (uint32_t i = 0; i < c.bytes; i += 2) word(uint16_t(c.to + i / 2)) = uint16_t(byte(i) | byte(i + 1) << 8);
}

void TileMemory::copy_blanked(const TileCopy &c) {
    picture().off = true;
    copy(c);
}

void TileMemory::seek(uint16_t at) { g_at = at; }
void TileMemory::put(uint16_t value) { word(g_at++) = value; }
void TileMemory::put_low(uint8_t low) {
    uint16_t &w = word(g_at++);
    w = uint16_t((w & 0xFF00) | low);
}

void TileMemory::clear_all() {
    constexpr uint16_t kCleared = 0x7F80;              // (the last 128 are nobody's)
    std::fill(picture().words, picture().words + kCleared, uint16_t(0));
}

void TileMemory::clear_low_bytes(uint16_t at, uint16_t count) {
    seek(at);
    for (uint16_t i = 0; i < count; i++) put_low(0);
}

void TileMemory::clear_layer3_map() {
    seek(kLayer3Map);
    for (uint16_t i = 0; i < kLayer3MapWords; i++) put(0);
}

bool TileMemory::sprite_tiles_pending() { return wram::u8(kSpriteTilesDirty) != 0; }

void TileMemory::send_sprite_tiles() {
    if (!sprite_tiles_pending()) return;
    copy(kSpriteTiles);
    wram::u8(kSpriteTilesDirty) = 0;
}

void TileMemory::send_map_rows() {
    if (!map_is_held()) copy(kMapRows);
}

void TileMemory::send_player_tiles() {
    if (!sprite_tiles_pending()) return;
    copy(kPlayerTilesUpper);
    copy(kPlayerTilesLower);
    wram::u8(kSpriteTilesDirty) = 0;
}

void TileMemory::send_visible_map_rows() {
    constexpr uint16_t kRowPixels = 0x01F0, kBytes = 0x03C0;   // (the camera's row, in steps of 16 pixels)
    if (map_is_held()) return;
    const uint16_t row = wram::u16(wram::addr::StageOriginY) & kRowPixels;
    copy({uint16_t(kStageMap.to + row * 2), kStageMap.source + row * 4u, kBytes});
}

void TileMemory::load_object_tiles() { copy_blanked(kObjectTiles); }
void TileMemory::load_stage_tiles() { copy_blanked(kStageTiles); }
void TileMemory::load_layer3_tiles() { copy_blanked(kLayer3Tiles); }
void TileMemory::load_stage_map() { copy_blanked(kStageMap); }

void TileMemory::load_status_bar() {
    clear_layer3_map();
    const uint16_t mode = wram::u16(wram::addr::GameModeFlags);
    const uint32_t rows = !(mode & game_mode::Battle) ? kStatusBarNormal
                          : (mode & kModeTeamBattle)  ? kStatusBarTeam
                                                      : kStatusBarBattle;
    copy_blanked({kStatusBar, rows, kStatusBarBytes});
}

}  // namespace core
