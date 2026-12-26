// The parts the game sends to the sound chip: which files each is made of, and back.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "catalogue.hpp"
#include "song.hpp"

namespace assets {

// With the zero that ends its blocks and the program's start address.
uint32_t sound_part_size(const Bytes &rom, size_t at);
// The files of the part at the address `part`: tunes and their instruments, effects, or its plain bytes.
std::vector<Asset> sound_part_files(const Bytes &rom, uint32_t part, uint32_t size);
// What is in the file `a`, from the part's bytes.
Bytes sound_file(const Asset &a, const Bytes &part);

// A part while its files are read.
class SoundPart {
public:
    uint32_t size = 0;                // in the original

    bool take(Kind kind, const std::vector<uint32_t> &args, const std::string &name, const Bytes &file, std::string &why);
    bool assemble(Bytes &out, std::string &why) const;

private:
    std::string name_;                // a file of it, for errors
    uint32_t start_ = 0;
    std::vector<Song> songs_;
    Bytes effects_;
};

}  // namespace assets
