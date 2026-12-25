// Random numbers: C0:0CDF (with the multiplications C0:0D20 / 0D02) and C0:0CAA.
#pragma once
#include <cstdint>

namespace core {

class Random {
public:
    // C0:0CAA  Once a frame: a new number for everybody (RandomWord), kept for some frames in a row of
    // 16 words behind it and in one of the players' records.
    static void next_frame();

private:
    // C0:0CDF  The next seed, and a number below `range`.
    static uint16_t below(uint8_t range);
};

}  // namespace core
