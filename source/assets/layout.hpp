// Where the data goes in memory, and what refers to what.
//
// Files name things: a row of a table has a label, a whole file is its path without the ending ("gfx/players"). A
// reference is `label` or `label+12` (bytes). Files of a group are laid out one after another, in one stretch of 64 KB,
// because some tables of the game refer to others in 16 bits; the loose ones come after all groups. So a
// file may grow or shrink, and what refers to things in it still finds them.
#pragma once
#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "files.hpp"

namespace assets {

struct Label { std::string name; uint32_t offset; };
struct Reference {
    uint32_t offset;                  // where its 2 or 3 bytes are
    bool is_near;                     // 2 bytes: to a place in the same group
    std::string to;
    int line;                         // of the file, for errors
};

// What a file becomes. Offsets are from its start.
struct Block {
    std::string file;
    Bytes bytes;
    std::vector<Label> labels{};
    std::vector<Reference> references{};
};

struct Placed { std::string file; uint32_t at, size; };

class Layout {
public:
    static constexpr uint32_t kBase = 0xC00000, kGroupSize = 0x10000;
    static constexpr int kLoose = -1;

    void add(int group, Block block);
    // Everything in its place, references filled in. `data` starts at kBase.
    bool arrange(Bytes &data, std::string &why);

    const std::vector<Placed> &placed() const { return placed_; }
    // Where `label` or `label+12` is.
    bool find(const std::string &reference, uint32_t &at) const;

private:
    bool resolve(const Block &block, uint32_t at, Bytes &data, std::string &why) const;

    std::map<int, std::vector<Block>> groups_;
    std::map<std::string, uint32_t> labels_;
    std::vector<Placed> placed_;
};

// The path without the ending: the label of a whole file.
std::string label_of_file(const std::string &file);

}  // namespace assets
