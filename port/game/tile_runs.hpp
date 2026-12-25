// Graphics as the ROM keeps them: a marker word, then rows of 16 words, each either "marker, value" (the
// value 16 times) or the 16 words. They are expanded into the work area the uploads read ($7F6000).
//
// Replaces C0:F2A0, C0:2024.
#pragma once
#include <cstdint>

namespace tile_runs {

constexpr uint32_t kWorkArea = 0x7F6000;

// `rows` rows of the block (after its marker) to `to` in WRAM.
void expand_rows(uint32_t block, uint32_t to, int rows);
// C0:F2A0  A block of background tiles, $2000 bytes, to `offset` in the work area.
constexpr uint16_t kBackgroundBlock = 0x2000;
void expand_background(uint32_t block, uint16_t offset);
// C0:2024  A block of object tiles, with the number of its rows. Returns its size in bytes.
uint16_t expand_objects(uint32_t block, uint16_t offset);

}  // namespace tile_runs
