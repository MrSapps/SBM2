// Random numbers: the generator and its products.
#pragma once
#include <cstdint>

namespace core {

class Random {
public:
    // Once a frame: a new number for everybody, kept for some frames in a row of 16 and in one of the players' records.
    static void next_frame();

private:
    // The next seed, and a number below `range`.
    static uint16_t below(uint8_t range);
};

}  // namespace core
