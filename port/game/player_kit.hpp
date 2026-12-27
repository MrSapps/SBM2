// What a player has: what it has collected, and what comes of that at the moment (a disease may change it).
// Enemies that place bombs have some of it too.
#pragma once
#include <cstdint>

struct PlayerKit {
    // How many of each it has collected.
    uint8_t speeds, bombs, flames;
    uint8_t flames_kept;                        // the flames, while full ones cover them
    uint8_t pierce_bombs, remote_bombs, power_bombs, jelly_bombs, skulls;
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
    uint8_t &numbered(uint8_t number) {
        switch (number) {
        case 0xE0: return speeds;
        case 0xE1: return bombs;
        case 0xE2: return flames;
        case 0xE5: return pierce_bombs;
        case 0xE6: return remote_bombs;
        case 0xE7: return power_bombs;
        case 0xE8: return jelly_bombs;
        case 0xEF: return hearts;
        case 0xF0: return level;
        case 0xF1: return bombs_left;
        case 0xF4: return full_flames;
        case 0xFA: return bomb_pass;
        case 0xFB: return block_pass;
        case 0xFE: return gloves;
        case 0xFF: return kicks;
        default: return nothing;
        }
    }
    uint8_t nothing;                            // (a table named something else)
};
