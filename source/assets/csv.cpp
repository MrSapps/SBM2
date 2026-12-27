#include "csv.hpp"

#include <algorithm>
#include <cerrno>
#include <cstdlib>

namespace assets {
namespace {

std::string trimmed(const std::string &cell) {
    constexpr char kAround[] = " \r\"";
    const size_t from = cell.find_first_not_of(kAround), to = cell.find_last_not_of(kAround);
    return from == std::string::npos ? "" : cell.substr(from, to - from + 1);
}

std::vector<std::string> split(const std::string &line) {
    std::vector<std::string> out;
    for (size_t at = 0; at <= line.size();) {
        const size_t end = std::min(line.find_first_of(",;\t", at), line.size());
        out.push_back(trimmed(line.substr(at, end - at)));
        at = end + 1;
    }
    while (!out.empty() && out.back().empty()) out.pop_back();
    return out;
}

}  // namespace

std::string text_of(const Bytes &file) {
    const bool marked = file.size() >= 3 && file[0] == 0xEF && file[1] == 0xBB && file[2] == 0xBF;
    return std::string(file.begin() + (marked ? 3 : 0), file.end());
}

bool CsvReader::next(std::vector<std::string> &cells) {
    for (std::string line; std::getline(in_, line);) {
        line_++;
        cells = split(line);
        if (!cells.empty() && cells[0][0] != '#') return true;
    }
    return false;
}

bool csv_number(const std::string &cell, long &out) {
    const size_t digits = cell.find_first_not_of("+-");
    const bool hexadecimal = digits != std::string::npos && cell.size() > digits + 1 && cell[digits] == '0' && (cell[digits + 1] | 0x20) == 'x';
    char *end;
    errno = 0;
    out = std::strtol(cell.c_str(), &end, hexadecimal ? 16 : 10);
    return !cell.empty() && !*end && !errno;
}

}  // namespace assets
