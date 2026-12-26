// Whole files, and the bytes in them.
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace assets {

using Bytes = std::vector<uint8_t>;

bool read_file(const std::string &path, Bytes &out);
// Makes the folders on the way.
bool write_file(const std::string &path, const Bytes &data);
bool write_file(const std::string &path, const std::string &text);

// An address as the files have it: 6 hexadecimal digits.
std::string address_text(uint32_t v);

inline uint16_t word_at(const Bytes &b, size_t at) { return uint16_t(b[at] | b[at + 1] << 8); }
inline void put_word(Bytes &b, uint16_t v) { b.push_back(uint8_t(v)); b.push_back(uint8_t(v >> 8)); }

}  // namespace assets
