// Graphics as the ROM keeps them: a marker word, then rows of 16 words, each either "marker, value" (the
// value 16 times) or the 16 words. They are expanded into GraphicsState::tiles.
//
// Replaces C0:F2A0, C0:2024.
#pragma once
#include <cstdint>

namespace tile_runs {

// `rows` rows of the block, after its marker.
void expand_rows(uint32_t block, uint16_t *to, int rows);
// C0:F2A0  A block of background tiles, 8 KB, to `offset` (in bytes) of the tiles.
constexpr uint16_t kBackgroundBlock = 0x2000;
void expand_background(uint32_t block, uint16_t offset);
// C0:2024  A block of object tiles, with the number of its rows. Returns its size in bytes.
uint16_t expand_objects(uint32_t block, uint16_t offset);

}  // namespace tile_runs
