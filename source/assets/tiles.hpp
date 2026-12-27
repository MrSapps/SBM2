// The game's tile formats: 8 by 8 pixels, 2 or 4 bit planes; and the packing of tile blocks, where a tile
// whose sixteen words are all the same is stored as a marker and that word.
#pragma once
#include <cstdint>
#include <vector>

#include "files.hpp"
#include "png.hpp"

namespace assets {

constexpr int kTileSide = 8, kTilesAcross = 16;
constexpr size_t kRowWords = 16, kRowBytes = 2 * kRowWords;

// Tiles sixteen in a row. `colour_rows`: a palette row (of 16 colours, or of 4 for two planes) for each tile,
// added to the pixels so that the picture shows the colours the game does; reading takes it off again.
Picture tiles_to_picture(const Bytes &tiles, int planes, const std::vector<uint8_t> &colour_rows, const std::vector<uint32_t> &palette);
bool picture_to_tiles(const Picture &picture, int planes, size_t bytes, Bytes &out, std::string &why);

// Two pixels a byte, the left one in the high half (the tiles of the turning pictures).
Picture nibbles_to_picture(const Bytes &data, const std::vector<uint32_t> &palette);
bool picture_to_nibbles(const Picture &picture, size_t bytes, Bytes &out, std::string &why);

// Rows of sixteen words, `rows` of them at `at` in `from` (after the block's header). `at` ends behind them.
Bytes unpack_rows(const Bytes &from, size_t &at, uint16_t marker, size_t rows);
Bytes pack_rows(const Bytes &rows, uint16_t marker);
// Not the first word of any row that has to be stored in full; `wanted` if it will do.
uint16_t marker_for(const Bytes &rows, uint16_t wanted);

}  // namespace assets
