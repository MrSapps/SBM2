// Where a piece of the game's data is: a number the tables of the assets use for it.
#pragma once
#include <cstdint>

struct AssetAddress {
    uint8_t low, middle, high;

    operator uint32_t() const { return low | uint32_t(middle) << 8 | uint32_t(high) << 16; }
    AssetAddress &operator=(uint32_t to) {
        low = uint8_t(to), middle = uint8_t(to >> 8), high = uint8_t(to >> 16);
        return *this;
    }
    // On to what follows (no table is longer than 64 KB, or lies across such a border).
    void skip(uint16_t bytes) {
        const uint16_t at = uint16_t((middle << 8 | low) + bytes);
        low = uint8_t(at), middle = uint8_t(at >> 8);
    }
};
