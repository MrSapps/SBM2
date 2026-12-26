// Tables of the game as CSV: a row says what it is, where it is, and its values. The rows of a file follow each
// other without gaps; a file keeps its place and its size.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "files.hpp"

namespace assets {

// The words of an object's animation script.
constexpr uint16_t kScriptShow = 0x6000, kScriptGoTo = 0x4000, kScriptWait = 0x1000, kScriptStop = 0x1FFF;

struct Row {
    uint32_t at = 0, size = 0;        // the address in the ROM
    const char *kind = "bytes";       // one of listing.cpp's
    std::string note{};               // a comment above it
};

// The bytes one value (or one group of values) of the kind takes; 0 for an unknown kind.
uint32_t row_unit(const std::string &kind);

// `bytes`: those of all the rows.
std::string rows_to_csv(const Bytes &bytes, const std::vector<Row> &rows);
bool rows_from_csv(const Bytes &file, uint32_t at, uint32_t size, Bytes &out, std::string &why);

}  // namespace assets
