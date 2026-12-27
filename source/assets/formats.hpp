// The plainer files: numbers, colours, text, maps.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "files.hpp"

namespace assets {

std::string to_csv(const std::vector<uint32_t> &numbers, uint32_t width, const char *format);
// At least `least` of them, from 0 to `most`.
bool from_csv(const Bytes &file, size_t least, uint32_t most, std::vector<uint32_t> &out, std::string &why);
std::vector<uint32_t> words_of(const Bytes &b);
Bytes bytes_of(const std::vector<uint32_t> &words);

// Colours as JASC palettes, which many picture editors read.
std::string to_pal(const Bytes &colours);
bool from_pal(const Bytes &file, size_t bytes, Bytes &out, std::string &why);

bool text_to_bytes(const Bytes &file, Bytes &out, std::string &why);
std::string bytes_to_text(const Bytes &b);

// A stage's map: its size, then runs of pieces.
constexpr uint32_t kLastPiece = 0x3FF;
std::vector<uint32_t> pieces_of(const Bytes &runs);
Bytes runs_of(const std::vector<uint32_t> &pieces, uint16_t size);

}  // namespace assets
