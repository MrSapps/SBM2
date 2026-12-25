#include "tile_runs.hpp"

#include "wram.hpp"

namespace tile_runs {
namespace {

constexpr int kRowWords = 16, kRowBytes = 2 * kRowWords;

// `rows` rows from the ROM.
void expand(uint32_t from, uint16_t marker, int rows, uint16_t offset) {
    for (; rows; rows--) {
        const uint16_t first = wram::rom16(from);
        const bool run = first == marker;
        for (int n = 0; n < kRowWords; n++, offset += 2)
            wram::u16(kWorkArea + offset) = run ? wram::rom16(from + 2) : wram::rom16(from + 2 * n);
        from += run ? 4 : kRowBytes;
    }
}

}  // namespace

void expand_background(uint32_t block, uint16_t offset) {
    expand(block + 2, wram::rom16(block), kBackgroundBlock / kRowBytes, offset);
}

uint16_t expand_objects(uint32_t block, uint16_t offset) {
    const uint16_t rows = uint16_t(wram::rom16(block + 2) * 32);     // (it counts the rows in 32s: a KB each)
    expand(block + 4, wram::rom16(block), rows, offset);
    return uint16_t(rows * kRowBytes);
}

}  // namespace tile_runs
