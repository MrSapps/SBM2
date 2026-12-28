// Tables of the game as CSV: a row says what it is, its label if something refers to it, and its values.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "layout.hpp"

namespace assets {

// The words of an object's animation script.
constexpr uint16_t kScriptShow = 0x6000, kScriptGoTo = 0x4000, kScriptWait = 0x1000, kScriptStop = 0x1FFF;

struct Row {
    uint32_t at = 0, size = 0;        // the address in the ROM
    const char *kind = "bytes";       // one of listing.cpp's
    std::string note{};               // a comment above it
    bool unknown = false;             // nobody knows what it is: left out, unless something refers to it
    std::string label{};              // if something refers to it; empty: the file's name and a number
};

// The enemies and things of a stage, by kind.
constexpr int kObjectKindCount = 47;
extern const char *const kObjectKinds[kObjectKindCount];      // (tables.cpp)

// The bytes one value (or one group of values) of the kind takes; 0 for an unknown kind.
uint32_t row_unit(const std::string &kind);
// ... and those that end the row.
uint32_t row_end(const std::string &kind);

// The places a row refers to: where in the row, in how many bytes (2: in the row's own 64 KB), and the address.
struct RowReference { uint32_t offset, bytes, to; };
std::vector<RowReference> row_references(const Bytes &rom, const Row &row);

// What the original's addresses are called in the files.
class Names {
public:
    virtual ~Names() = default;
    virtual std::string label(uint32_t at) const = 0;             // of a row that starts there; empty: it has none
    virtual std::string reference(uint32_t to) const = 0;         // empty: there is nothing
};

std::string rows_to_csv(const Bytes &rom, const std::vector<Row> &rows, const Names &names);
bool rows_from_csv(const Bytes &file, Block &out, std::string &why);

}  // namespace assets
