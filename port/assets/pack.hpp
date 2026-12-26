// The folder of asset files: made from the ROM once, and from then on all the game needs.
//
// <folder>/index.txt has a line a file: kind, address, size, the file's checksum, its name, and what the kind needs. The game's code
// still names its data by the original's addresses, so loading puts each file back at its address in an image
// of the ROM's size. What no longer fits there (a tile block with fewer empty tiles) goes behind the image, and
// `moved` tells the loaders in port/game (moved_data.hpp).
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "files.hpp"

namespace assets {

struct Move { uint32_t from, to; };

struct Image {
    Bytes data;                         // two megabytes, at $C00000
    std::vector<Move> moved;            // by `from`
    std::vector<std::string> edited;    // the files that are not as they were extracted
    std::vector<std::string> notes;     // what is odd about them, though they load
};

struct Extracted { size_t files = 0, bytes = 0; };

// Both false with a message in `why`. Extracting checks that the files make the same bytes again.
bool extract(const Bytes &rom, const std::string &folder, Extracted &done, std::string &why);
bool load(const std::string &folder, Image &out, std::string &why);

// The ROM without a copier's header; false if it is not the game's size and name.
bool read_rom(const std::string &path, Bytes &out, std::string &why);

}  // namespace assets
