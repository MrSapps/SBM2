// The folder of asset files: made from the ROM once, and from then on all the game needs.
//
// <folder>/index.txt has a line a file: kind, name, and what can't be told from the file (sizes the game counts on).
// `group` starts files that are in one stretch of 64 KB (layout.hpp), `loose` those that can be anywhere; `name` says
// what the game means by a name that is no label of a table's row.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "layout.hpp"

namespace assets {

struct Image {
    Bytes data;                         // from Layout::kBase on
    std::vector<uint32_t> places;       // of the game's tables, by data::Name
    std::vector<Placed> files;
};

struct Extracted { size_t files = 0; };

// Both false with a message in `why`. Extracting checks that the files say the same as the ROM.
bool extract(const Bytes &rom, const std::string &folder, Extracted &done, std::string &why);
bool load(const std::string &folder, Image &out, std::string &why);

// The ROM without a copier's header; false if it is not the game's size and name.
bool read_rom(const std::string &path, Bytes &out, std::string &why);

}  // namespace assets
