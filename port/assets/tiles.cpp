#include "tiles.hpp"

#include <set>
#include <string>

namespace assets {
namespace {

constexpr int kWidth = kTilesAcross * kTileSide;

bool right_size(const Picture &p, size_t pixels, std::string &why) {
    const int height = int((pixels + kWidth * kTileSide - 1) / (kWidth * kTileSide)) * kTileSide;
    if (p.width == kWidth && p.height == height) return true;
    why = "is " + std::to_string(p.width) + " x " + std::to_string(p.height) + ", has to be " + std::to_string(kWidth) + " x " +
          std::to_string(height);
    return false;
}

size_t pixel_at(size_t tile, int x, int y) {
    return (tile / kTilesAcross * kTileSide + size_t(y)) * kWidth + tile % kTilesAcross * kTileSide + size_t(x);
}

Picture blank(size_t tiles, const std::vector<uint32_t> &palette) {
    Picture p;
    p.width = kWidth;
    p.height = int((tiles + kTilesAcross - 1) / kTilesAcross) * kTileSide;
    p.pixels.assign(size_t(p.width) * size_t(p.height), 0);
    p.palette = palette;
    return p;
}

// Where a line's bits of a plane are: planes 0 and 1 side by side for eight lines, then 2 and 3.
size_t plane_byte(int plane, int line) { return size_t(plane / 2 * 16 + line * 2 + plane % 2); }

bool is_even(const Bytes &rows, size_t row) {
    for (size_t n = 1; n < kRowWords; n++)
        if (word_at(rows, row + 2 * n) != word_at(rows, row)) return false;
    return true;
}

}  // namespace

Picture tiles_to_picture(const Bytes &tiles, int planes, const std::vector<uint8_t> &colour_rows, const std::vector<uint32_t> &palette) {
    const size_t tile_bytes = size_t(planes) * 8, count = tiles.size() / tile_bytes;
    Picture p = blank(count, palette);
    for (size_t t = 0; t < count; t++) {
        const int row = t < colour_rows.size() ? colour_rows[t] : 0;
        for (int y = 0; y < kTileSide; y++)
            for (int x = 0; x < kTileSide; x++) {
                int colour = 0;
                for (int plane = 0; plane < planes; plane++)
                    colour |= (tiles[t * tile_bytes + plane_byte(plane, y)] >> (7 - x) & 1) << plane;
                p.pixels[pixel_at(t, x, y)] = uint8_t(colour | row << planes);
            }
    }
    return p;
}

bool picture_to_tiles(const Picture &p, int planes, size_t bytes, Bytes &out, std::string &why) {
    const size_t tile_bytes = size_t(planes) * 8, count = bytes / tile_bytes;
    if (!right_size(p, count * kTileSide * kTileSide, why)) return false;
    out.assign(bytes, 0);
    for (size_t t = 0; t < count; t++)
        for (int y = 0; y < kTileSide; y++)
            for (int x = 0; x < kTileSide; x++)
                for (int plane = 0; plane < planes; plane++)
                    if (p.pixels[pixel_at(t, x, y)] >> plane & 1)
                        out[t * tile_bytes + plane_byte(plane, y)] |= uint8_t(0x80 >> x);
    return true;
}

Picture nibbles_to_picture(const Bytes &data, const std::vector<uint32_t> &palette) {
    constexpr size_t kTileBytes = 32;
    Picture p = blank(data.size() / kTileBytes, palette);
    for (size_t i = 0; i < data.size() * 2; i++) {
        const uint8_t v = data[i / 2];
        p.pixels[pixel_at(i / 64, int(i % 8), int(i / 8 % 8))] = i % 2 ? v & 0x0F : v >> 4;
    }
    return p;
}

bool picture_to_nibbles(const Picture &p, size_t bytes, Bytes &out, std::string &why) {
    if (!right_size(p, bytes * 2, why)) return false;
    out.assign(bytes, 0);
    for (size_t i = 0; i < bytes * 2; i++) {
        const uint8_t v = p.pixels[pixel_at(i / 64, int(i % 8), int(i / 8 % 8))] & 0x0F;
        out[i / 2] |= uint8_t(i % 2 ? v : v << 4);
    }
    return true;
}

Bytes unpack_rows(const Bytes &from, size_t &at, uint16_t marker, size_t rows) {
    Bytes out;
    out.reserve(rows * kRowBytes);
    for (; rows && at + 4 <= from.size(); rows--) {
        if (word_at(from, at) == marker) {
            for (size_t n = 0; n < kRowWords; n++) put_word(out, word_at(from, at + 2));
            at += 4;
        } else {
            if (at + kRowBytes > from.size()) break;
            out.insert(out.end(), from.begin() + ptrdiff_t(at), from.begin() + ptrdiff_t(at + kRowBytes));
            at += kRowBytes;
        }
    }
    return out;
}

Bytes pack_rows(const Bytes &rows, uint16_t marker) {
    Bytes out;
    for (size_t row = 0; row < rows.size(); row += kRowBytes) {
        if (is_even(rows, row)) {
            put_word(out, marker);
            put_word(out, word_at(rows, row));
        } else {
            out.insert(out.end(), rows.begin() + ptrdiff_t(row), rows.begin() + ptrdiff_t(row + kRowBytes));
        }
    }
    return out;
}

uint16_t marker_for(const Bytes &rows, uint16_t wanted) {
    std::set<uint16_t> taken;
    for (size_t row = 0; row < rows.size(); row += kRowBytes)
        if (!is_even(rows, row)) taken.insert(word_at(rows, row));
    while (taken.count(wanted)) wanted++;
    return wanted;
}

}  // namespace assets
