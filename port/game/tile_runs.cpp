#include "tile_runs.hpp"

#include "state.hpp"
#include "data.hpp"

namespace tile_runs {
namespace {

constexpr int kRowWords = 16, kRowBytes = 2 * kRowWords;

// `rows` rows from the data.
void expand(uint32_t from, uint16_t marker, int rows, uint16_t *to) {
    for (; rows; rows--) {
        const uint16_t first = data::word(from);
        const bool run = first == marker;
        for (int n = 0; n < kRowWords; n++)
            *to++ = run ? data::word(from + 2) : data::word(from + 2 * n);
        from += run ? 4 : kRowBytes;
    }
}

}  // namespace

void expand_rows(uint32_t block, uint16_t *to, int rows) {
    expand(block + 2, data::word(block), rows, to);
}

void expand_background(uint32_t block, uint16_t offset) { expand_rows(block, g_state->graphics.tiles + offset / 2, kBackgroundBlock / kRowBytes); }

uint16_t expand_objects(uint32_t block, uint16_t offset) {
    const uint16_t rows = uint16_t(data::word(block + 2) * 32);     // (it counts the rows in 32s: a KB each)
    expand(block + 4, data::word(block), rows, g_state->graphics.tiles + offset / 2);
    return uint16_t(rows * kRowBytes);
}

}  // namespace tile_runs
