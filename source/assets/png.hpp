// Indexed PNG pictures: the colour numbers are what counts, the palette is for the eye.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "files.hpp"

namespace assets {

struct Picture {
    int width = 0, height = 0;
    std::vector<uint8_t> pixels;          // colour numbers, a byte each
    std::vector<uint32_t> palette;        // 0xRRGGBB, at most 256
};

Bytes to_png(const Picture &picture);
// False with `why` for anything but a plain indexed PNG (1, 2, 4 or 8 bits, not interlaced).
bool from_png(const Bytes &file, Picture &out, std::string &why);

}  // namespace assets
