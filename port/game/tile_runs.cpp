#include "tile_runs.hpp"

#include "dead_scratch.h"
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
    constexpr uint32_t kSize = 0x7E5D62;
    const uint16_t rows = uint16_t(wram::rom16(block + 2) * 32);     // (it counts the rows in 32s: a KB each)
    expand(block + 4, wram::rom16(block), rows, offset);
    wram::u16(kSize) = uint16_t(rows * kRowBytes);
    return wram::u16(kSize);
}

}  // namespace tile_runs

// C0:2024  The block in [$7C], the offset in $7E5BEE.
extern "C" void TileRuns_ExpandObjects(void) {
    tile_runs::expand_objects(wram::ptr24(0x7C), wram::u16(0x7E5BEE));
    dead_scratch_poison(DEAD_STAGE_SETUP);
    SetM8(0);
    Ret_RTL();
}
