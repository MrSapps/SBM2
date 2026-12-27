// One bomb, and what its blast reaches.
#pragma once
#include <cstdint>

// A cell a flame burns.
struct Flame {
    static constexpr uint16_t kEnd = 0xFFFF;    // as `picture`: the flame stops before this cell

    uint16_t picture;                           // the number of the cell's picture
    uint16_t cell;
    uint16_t segment;                           // which piece of a flame is shown there

    bool is_end() const { return picture == kEnd; }
    void cut() { picture = kEnd; }
};

struct BombRecord {
    static constexpr int kSides = 4, kLongestFlame = 10;

    uint16_t state;                             // see bombs::state
    uint16_t picture;                           // the number of its cell's picture
    uint8_t fuse;                               // ticks until it goes off
    uint8_t serial;                             // counts its owner's bombs
    uint8_t owner;                              // the player's number
    uint8_t range;                              // cells a flame reaches, less one
    uint8_t timer;                              // until the next step of its animation or its blast
    uint8_t frame;                              // ... that step
    uint16_t cell;
    uint16_t attributes;                        // of its picture; the high byte of a picture's code
    uint8_t unused_E[2];
    Flame flames[kSides][kLongestFlame];        // by bombs::Side
};
