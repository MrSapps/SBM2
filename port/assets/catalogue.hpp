// What is where in the ROM: follows the tables the game itself uses, so every tile block, map, set of colours
// and sample is found, whether or not a playthrough shows it. The rest is tables (tables.hpp). What nothing here
// knows and is not code comes out as plain bytes, so nothing is missing.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "files.hpp"
#include "listing.hpp"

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
    // What the sound chip gets at once: blocks of {size, address there, bytes}, a zero, the program's start.
    Instruments,    // a tune's, and its length set; args: which tune of the part. Comes before the tune
    Song,           // args: which tune of the part, the program's start, if it loops
    Effects,        // args: the program's start, how many there are
    Text,           // lines; the byte $FF ends them
    Listing,        // tables, by rows (listing.hpp)
    // These have no file, the index says it all:
    Fill,           // args: the byte that is everywhere
    Bytes,          // args: the bytes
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
    std::vector<Row> rows{};                  // of a Listing
};

constexpr uint32_t kRomBase = 0xC00000, kRomSize = 0x100000;

const char *kind_name(Kind kind);
// If a line of the index with so many args is one of the kind.
bool has_kind_args(Kind kind, size_t count);
bool kind_from(const std::string &name, Kind &out);

// `rom`: the 1 MB image without a copier's header. In the order of the addresses; what is laid over something
// else (samples over their bank) comes behind it.
std::vector<Asset> catalogue(const Bytes &rom);

}  // namespace assets
