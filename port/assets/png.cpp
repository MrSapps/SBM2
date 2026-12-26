#include "png.hpp"

#include <cstdlib>
#include <cstring>
#include <zlib.h>

namespace assets {
namespace {

constexpr uint8_t kSignature[8] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
constexpr uint8_t kIndexed = 3;
constexpr int kLargestSide = 8192;

void put32(Bytes &b, uint32_t v) { for (int s = 24; s >= 0; s -= 8) b.push_back(uint8_t(v >> s)); }
uint32_t get32(const uint8_t *p) { return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3]; }

void put_chunk(Bytes &b, const char *type, const Bytes &data) {
    put32(b, uint32_t(data.size()));
    const size_t from = b.size();
    b.insert(b.end(), type, type + 4);
    b.insert(b.end(), data.begin(), data.end());
    put32(b, uint32_t(crc32(0, b.data() + from, uInt(b.size() - from))));
}

uint8_t paeth(int left, int up, int corner) {
    const int guess = left + up - corner;
    const int a = std::abs(guess - left), b = std::abs(guess - up), c = std::abs(guess - corner);
    return uint8_t(a <= b && a <= c ? left : b <= c ? up : corner);
}

// The line's filter undone; `above` is the line before it (or zeros). One byte a pixel or less.
bool unfilter(uint8_t filter, uint8_t *line, const uint8_t *above, size_t size) {
    for (size_t i = 0; i < size; i++) {
        const int left = i ? line[i - 1] : 0, up = above[i], corner = i ? above[i - 1] : 0;
        switch (filter) {
        case 0: break;
        case 1: line[i] = uint8_t(line[i] + left); break;
        case 2: line[i] = uint8_t(line[i] + up); break;
        case 3: line[i] = uint8_t(line[i] + (left + up) / 2); break;
        case 4: line[i] = uint8_t(line[i] + paeth(left, up, corner)); break;
        default: return false;
        }
    }
    return true;
}

}  // namespace

Bytes to_png(const Picture &p) {
    Bytes file(kSignature, kSignature + sizeof kSignature), head, colours, lines;
    put32(head, uint32_t(p.width));
    put32(head, uint32_t(p.height));
    for (uint8_t v : {uint8_t(8), kIndexed, uint8_t(0), uint8_t(0), uint8_t(0)}) head.push_back(v);
    for (uint32_t c : p.palette) for (int s = 16; s >= 0; s -= 8) colours.push_back(uint8_t(c >> s));
    for (int y = 0; y < p.height; y++) {
        lines.push_back(0);
        const auto line = p.pixels.begin() + ptrdiff_t(y) * p.width;
        lines.insert(lines.end(), line, line + p.width);
    }
    uLongf size = compressBound(uLong(lines.size()));
    Bytes packed(size);
    compress2(packed.data(), &size, lines.data(), uLong(lines.size()), Z_BEST_COMPRESSION);
    packed.resize(size);
    put_chunk(file, "IHDR", head);
    put_chunk(file, "PLTE", colours);
    put_chunk(file, "IDAT", packed);
    put_chunk(file, "IEND", {});
    return file;
}

bool from_png(const Bytes &file, Picture &out, std::string &why) {
    if (file.size() < 33 || std::memcmp(file.data(), kSignature, sizeof kSignature)) { why = "not a PNG file"; return false; }
    int depth = 0;
    Bytes packed;
    out = Picture();
    for (size_t at = sizeof kSignature; at + 12 <= file.size();) {
        const uint32_t size = get32(&file[at]);
        if (size > file.size() - at - 12) { why = "the file is cut off"; return false; }
        const char *type = reinterpret_cast<const char *>(&file[at + 4]);
        const uint8_t *data = &file[at + 8];
        if (!std::memcmp(type, "IHDR", 4) && size == 13) {
            const uint32_t width = get32(data), height = get32(data + 4);
            if (!width || !height || width > kLargestSide || height > kLargestSide) { why = "a size out of range"; return false; }
            out.width = int(width);
            out.height = int(height);
            depth = data[8];
            if (data[9] != kIndexed) { why = "not an indexed PNG (save it with a palette, not as RGB)"; return false; }
            if (data[12]) { why = "interlaced (save it without)"; return false; }
        } else if (!std::memcmp(type, "PLTE", 4)) {
            for (uint32_t i = 0; i + 3 <= size; i += 3)
                out.palette.push_back(uint32_t(data[i]) << 16 | uint32_t(data[i + 1]) << 8 | data[i + 2]);
        } else if (!std::memcmp(type, "IDAT", 4)) {
            packed.insert(packed.end(), data, data + size);
        }
        at += size + 12;
    }
    if (depth != 1 && depth != 2 && depth != 4 && depth != 8) { why = "no usable header"; return false; }
    const size_t line = (size_t(out.width) * size_t(depth) + 7) / 8;
    Bytes lines((line + 1) * size_t(out.height));
    uLongf size = uLongf(lines.size());
    if (uncompress(lines.data(), &size, packed.data(), uLong(packed.size())) != Z_OK || size != lines.size()) {
        why = "damaged picture data";
        return false;
    }
    Bytes above(line, 0);
    out.pixels.resize(size_t(out.width) * size_t(out.height));
    for (int y = 0; y < out.height; y++) {
        uint8_t *const from = &lines[size_t(y) * (line + 1)];
        if (!unfilter(from[0], from + 1, above.data(), line)) { why = "damaged picture data"; return false; }
        for (int x = 0; x < out.width; x++) {
            const size_t bit = size_t(x) * size_t(depth);
            out.pixels[size_t(y) * size_t(out.width) + size_t(x)] =
                uint8_t(from[1 + bit / 8] >> (8 - size_t(depth) - bit % 8) & ((1 << depth) - 1));
        }
        above.assign(from + 1, from + 1 + line);
    }
    return true;
}

}  // namespace assets
