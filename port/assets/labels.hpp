// What the files call the things in the ROM, and which of them anything uses.
#pragma once
#include <map>
#include <set>
#include <string>
#include <vector>

#include "catalogue.hpp"
#include "listing.hpp"

namespace assets {

// Takes out the bytes nobody knows (Kind::Raw, Row::unknown) that neither the game's code (addresses.hpp) nor any table refers to.
void drop_unused(const Bytes &rom, std::vector<Asset> &all);

class Labels : public Names {
public:
    // Of all files, by address, and all their rows.
    Labels(const Bytes &rom, const std::vector<Asset> &all);

    std::string label(uint32_t at) const override;
    std::string reference(uint32_t to) const override;
    // The game's names that are no label of a row: "NAME what it is".
    const std::vector<std::string> &names() const { return names_; }

private:
    struct Stretch { uint32_t size; std::string file; };      // file: empty for a row

    std::map<uint32_t, Stretch> things_;
    std::map<uint32_t, std::string> labels_;
    std::vector<std::string> names_;
};

}  // namespace assets
