#include "tile_runs.hpp"

#include "state.hpp"
#include "data.hpp"

namespace tile_runs {
namespace {

constexpr int kRowWords = 16, kRowBytes = 2 * kRowWords;

// `rows` rows from the data.
void expand(data::Reader from, uint16_t marker, int rows, uint16_t *to) {
    for (; rows; rows--) {
        uint16_t word = from.word();
        const bool run = word == marker;
        if (run) word = from.word();
        *to++ = word;
        for (int n = 1; n < kRowWords; n++) *to++ = run ? word : from.word();
    }
}

}  // namespace

void expand_rows(uint32_t block, uint16_t *to, int rows) {
    data::Reader from(block);
    const uint16_t marker = from.word();
    expand(from, marker, rows, to);
}

void expand_background(uint32_t block, uint16_t offset) { expand_rows(block, g_state->graphics.tiles + offset / 2, kBackgroundBlock / kRowBytes); }

uint16_t expand_objects(uint32_t block, uint16_t offset) {
    data::Reader from(block);
    const uint16_t marker = from.word();
    const uint16_t rows = uint16_t(from.word() * 32);     // (it counts the rows in 32s: a KB each)
    expand(from, marker, rows, g_state->graphics.tiles + offset / 2);
    return uint16_t(rows * kRowBytes);
}

}  // namespace tile_runs
