// See tile_memory.hpp.
#include "tile_memory.hpp"

#include <algorithm>
#include <iterator>

#include "picture.hpp"
#include "tiles.hpp"
#include "cells.hpp"
#include "data.hpp"

namespace core {
namespace {

constexpr uint16_t kObjectTiles = 0x6000, kObjectTileWords = 0x2000, kStageTiles = 0x0000;
TileCopy layer3_tiles() { return {0x5000, data::at(data::Name::TileMemoryLayer3Tiles), 0x1000}; }
constexpr uint16_t kStageMap = 0x4000, kStageMapWords = 0x0FA0;
constexpr uint16_t kMapRows = 0x60, kMapRowsWords = 0x01A0;    // what a battle sends of it
constexpr uint16_t kUpperTiles = 0, kLowerTiles = 0x100, kPlayerTileWords = 0x40;     // of one player
constexpr uint16_t kStatusBar = 0x5C00, kStatusBarBytes = 0x00C0;
constexpr data::Ref kStatusBarNormal = data::Name::TileMemoryStatusBarNormal, kStatusBarBattle = data::Name::TileMemoryStatusBarBattle, kStatusBarTeam = data::Name::TileMemoryStatusBarTeam;
constexpr uint16_t kLayer3Map = 0x5800, kLayer3MapWords = 0x0800;

constexpr uint16_t kModeHoldsMap = 0x0800;             // (GameModeFlags) no map rows are sent
constexpr uint16_t kModeTeamBattle = 0x2000;

uint16_t g_at;                                         // (each writer seeks first)

uint16_t &word(uint16_t at) { return picture().words[at & (video::kWords - 1)]; }
bool map_is_held() { return g_state->mode.flags & kModeHoldsMap; }

}  // namespace

void TileMemory::copy(const TileCopy &c) {
    // (a source stays in its 64 KB segment)
    const auto byte = [&c](uint32_t i) { return data::byte((c.source & 0xFF0000) | uint16_t(c.source + i)); };
    for (uint32_t i = 0; i < c.bytes; i += 2) word(uint16_t(c.to + i / 2)) = uint16_t(byte(i) | byte(i + 1) << 8);
}

void TileMemory::copy_blanked(const TileCopy &c) {
    picture().off = true;
    copy(c);
}

void TileMemory::copy(uint16_t to, const uint16_t *from, int words) {
    for (int i = 0; i < words; i++) word(uint16_t(to + i)) = from[i];
}

void TileMemory::copy_blanked(uint16_t to, const uint16_t *from, int words) {
    picture().off = true;
    copy(to, from, words);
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

bool TileMemory::sprite_tiles_pending() { return g_state->graphics.players_tiles_changed; }

void TileMemory::send_sprite_tiles() {
    if (!sprite_tiles_pending()) return;
    copy(kObjectTiles, g_state->graphics.players_tiles, std::size(g_state->graphics.players_tiles));
    g_state->graphics.players_tiles_changed = false;
}

void TileMemory::send_map_rows() {
    if (!map_is_held()) copy(kStageMap + kMapRows, cells::maps().pictures + kMapRows, kMapRowsWords);
}

void TileMemory::send_player_tiles() {
    if (!sprite_tiles_pending()) return;
    for (uint16_t row : {kUpperTiles, kLowerTiles})
        copy(kObjectTiles + row, g_state->graphics.players_tiles + row, kPlayerTileWords);
    g_state->graphics.players_tiles_changed = false;
}

void TileMemory::send_visible_map_rows() {
    constexpr uint16_t kRowPixels = 0x01F0, kWords = 0x01E0;   // (the camera's row, in steps of 16 pixels)
    if (map_is_held()) return;
    const uint16_t row = g_state->scroll.stage_y & kRowPixels;
    copy(uint16_t(kStageMap + row * 2), cells::maps().pictures + row * 2, kWords);
}

void TileMemory::load_object_tiles() { copy_blanked(kObjectTiles, g_state->graphics.tiles, kObjectTileWords); }
void TileMemory::load_stage_tiles() { copy_blanked(kStageTiles, g_state->graphics.tiles, std::size(g_state->graphics.tiles)); }
void TileMemory::load_layer3_tiles() { copy_blanked(layer3_tiles()); }
void TileMemory::load_stage_map() { copy_blanked(kStageMap, cells::maps().pictures, kStageMapWords); }

void TileMemory::load_status_bar() {
    clear_layer3_map();
    const uint16_t mode = g_state->mode.flags;
    const uint32_t rows = !(mode & game_mode::Battle) ? kStatusBarNormal
                          : (mode & kModeTeamBattle)  ? kStatusBarTeam
                                                      : kStatusBarBattle;
    copy_blanked({kStatusBar, rows, kStatusBarBytes});
}

}  // namespace core
