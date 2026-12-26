// What is where in the ROM: follows the tables the game itself uses, so every tile block, map, set of colours
// and sample is found, whether or not a playthrough shows it. What nothing here knows and is not code comes out
// as plain bytes, so nothing is missing.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "files.hpp"

namespace assets {

enum class Kind {
    Raw,            // bytes
    Tiles,          // args: bit planes
    PackedTiles,    // args: header bytes, tiles in the block, tiles the game reads (the rest is what
                    // follows it), the marker of an even tile
    Nibbles,        // two pixels a byte
    Colours,        // rows of sixteen
    Grid8, Grid16,  // args: numbers in a row
    PackedGrid,     // words, packed like tiles; args as there
    MapRuns,        // a stage's map: a size, then runs of pieces (the index has the size too)
    Sample,         // args: the block it loops to
};

struct Asset {
    Kind kind;
    uint32_t at;                              // the address in the ROM
    uint32_t size;
    std::string file;
    std::vector<uint32_t> args;
    // For a picture: its colours, and a palette row for each tile (pictures are read by colour number only).
    std::vector<uint32_t> palette;
    std::vector<uint8_t> colour_rows;
};

constexpr uint32_t kRomBase = 0xC00000, kRomSize = 0x100000;

const char *kind_name(Kind kind);

// `rom`: the 1 MB image without a copier's header. In the order of the addresses; what is laid over something
// else (samples over their bank) comes behind it.
std::vector<Asset> catalogue(const Bytes &rom);

}  // namespace assets
