// What the people at the pads hold down.
#pragma once
#include <cstdint>

namespace core {

enum Button : uint16_t {
    kR = 0x0010, kL = 0x0020, kX = 0x0040, kA = 0x0080, kRight = 0x0100, kLeft = 0x0200, kDown = 0x0400, kUp = 0x0800,
    kStart = 0x1000, kSelect = 0x2000, kY = 0x4000, kB = 0x8000
};

struct Input {
    static constexpr int kPads = 5;
    uint16_t held[kPads] = {};                         // Buttons
    bool plugged[kPads] = {true};                      // (a pad that is not has nobody to play with it)

    Input(uint16_t first_pad = 0) : held{first_pad} {}
};

}  // namespace core
