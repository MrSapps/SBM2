// What a player has: what it has collected, and what comes of that at the moment (a disease may change it).
// Enemies that place bombs have some of it too.
#pragma once
#include <cstdint>

struct PlayerKit {
    // How many of each it has collected.
    uint8_t speeds, bombs, flames, unused_3;
    uint8_t flames_kept;                        // the flames, while full ones cover them
    uint8_t pierce_bombs, remote_bombs, power_bombs, jelly_bombs, skulls;
    uint8_t unused_A[4];
    uint8_t jump_pause;                         // of a computer player
    uint8_t hearts;                             // 0x80 and up: endless

    // What it can do.
    uint8_t level;                              // of its speed
    uint8_t bombs_left;
    uint8_t range;
    uint8_t bomb_kind;                          // of the bombs it places
    uint8_t full_flames;
    uint8_t disease;
    uint16_t serial;                            // counts its bombs
    uint8_t placed;                             // bombs that are out
    uint8_t press_count;                        // of the disease that drops bombs: the step of its rhythm
    uint8_t bomb_pass, block_pass;
    uint16_t disease_clock;
    uint8_t gloves, kicks;

    using Count = uint8_t PlayerKit::*;
    // By the number the tables of prizes and of things that turn up again use.
    static constexpr uint8_t kFirst = 0xE0;
    uint8_t &numbered(uint8_t number) { return reinterpret_cast<uint8_t *>(this)[number - kFirst]; }
};
