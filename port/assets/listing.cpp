#include "listing.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>
#include <sstream>

namespace assets {
namespace {

// A value: B, X a byte (decimal, hexadecimal), b a signed one; W, H, w words likewise; N a word that is an address
// in the bank the row is in; P a 24-bit address; T the ticks of a wait.
struct Kind {
    const char *name;
    int opcode;                       // a word before the values that the name stands for; -1: none
    const char *values;               // may come several times in a row
    const char *columns;
};
constexpr uint16_t kWait = 0x1000, kLongestWait = 0x0FFE;
constexpr Kind kKinds[] = {
    {"bytes", -1, "B", nullptr},
    {"words", -1, "W", nullptr},
    {"signed", -1, "w", nullptr},
    {"hex", -1, "H", nullptr},
    {"near", -1, "N", "addresses in the same bank"},
    {"pointers", -1, "P", "addresses"},
    {"pointers0", -1, "PB", "address, 0"},
    {"show", 0x6000, "N", "the picture"},
    {"wait", -1, "T", "frames"},
    {"goto", 0x4000, "P", "the step that is next"},
    {"stop", 0x1FFF, "", ""},
    {"count", -1, "B", "how many follow"},
    {"piece", -1, "bbXXX", "x, y, attributes, flags, tile"},
    {"sprite", -1, "bbXX", "x, y, tile, attributes"},
    {"frame", -1, "PB", "its sprites, frames"},
    {"look", -1, "PWB", "its map or script, frames, 0"},
    {"object", -1, "WWW", "x, y, kind"},
    {"enemy", -1, "BBBBBBBB", "tile set, -, palette, hit points, third property (2), speed in pixels, and in 256ths"},
};

const Kind *kind_named(const std::string &name) {
    for (const Kind &k : kKinds) if (name == k.name) return &k;
    return nullptr;
}

uint32_t width(char value) { return std::strchr("BXb", value) ? 1 : value == 'P' ? 3 : 2; }

std::string format(const char *how, unsigned v) {
    char b[16];
    std::snprintf(b, sizeof b, how, v);
    return b;
}

std::string show(char value, uint32_t v, uint32_t at) {
    switch (value) {
    case 'b': return std::to_string(int8_t(v));
    case 'w': return std::to_string(int16_t(v));
    case 'X': return format("0x%02X", v);
    case 'H': return format("0x%04X", v);
    case 'N': return format("%06X", (at & 0xFF0000) | v);
    case 'P': return format("%06X", v);
    case 'T': return std::to_string(v - kWait);
    default: return std::to_string(v);
    }
}

bool parse(char value, const std::string &text, uint32_t at, uint32_t &out) {
    const bool address = value == 'N' || value == 'P';
    char *end;
    const long v = std::strtol(text.c_str(), &end, address ? 16 : 0);
    if (text.empty() || *end) return false;
    out = uint32_t(v);
    switch (value) {
    case 'b': return v >= -128 && v <= 127;
    case 'w': return v >= -32768 && v <= 32767;
    case 'N': return v >= 0 && (uint32_t(v) & 0xFF0000) == (at & 0xFF0000) && v <= 0xFFFFFF;
    case 'P': return v >= 0 && v <= 0xFFFFFF;
    case 'T': out += kWait; return v >= 0 && v <= kLongestWait;
    default: return v >= 0 && v < (width(value) == 1 ? 0x100 : 0x10000);
    }
}

void put(Bytes &out, uint32_t v, uint32_t bytes) {
    for (; bytes; bytes--, v >>= 8) out.push_back(uint8_t(v));
}

std::vector<std::string> cells(const std::string &line) {
    std::vector<std::string> out;
    std::string cell;
    std::istringstream in(line);
    while (std::getline(in, cell, ',')) {
        const size_t from = cell.find_first_not_of(" \t\r\""), to = cell.find_last_not_of(" \t\r\"");
        out.push_back(from == std::string::npos ? "" : cell.substr(from, to - from + 1));
    }
    while (!out.empty() && out.back().empty()) out.pop_back();     // (a spreadsheet makes all rows as long)
    return out;
}

}  // namespace

uint32_t row_unit(const std::string &kind) {
    const Kind *k = kind_named(kind);
    if (!k) return 0;
    uint32_t n = k->opcode >= 0 ? 2 : 0;
    for (const char *v = k->values; *v; v++) n += width(*v);
    return n;
}

std::string rows_to_csv(const Bytes &bytes, const std::vector<Row> &rows) {
    std::string out;
    std::set<std::string> said;
    for (const Row &r : rows) {
        const Kind *k = kind_named(r.kind);
        if (k->columns && *k->columns && said.insert(k->name).second) out += std::string("# ") + k->name + ": " + k->columns + "\n";
    }
    size_t at = 0;
    for (const Row &r : rows) {
        const Kind &k = *kind_named(r.kind);
        if (!r.note.empty()) out += "# " + r.note + "\n";
        out += std::string(k.name) + "," + format("%06X", r.at);
        const size_t end = at + r.size;
        if (k.opcode >= 0) at += 2;
        while (at < end) {
            for (const char *v = k.values; *v; v++) {
                uint32_t n = 0;
                for (uint32_t i = 0; i < width(*v); i++) n |= uint32_t(bytes[at++]) << 8 * i;
                out += "," + show(*v, n, r.at);
            }
        }
        out += "\n";
    }
    return out;
}

bool rows_from_csv(const Bytes &file, uint32_t at, uint32_t size, Bytes &out, std::string &why) {
    std::istringstream in(std::string(file.begin(), file.end()));
    std::string line;
    out.clear();
    for (int n = 1; std::getline(in, line); n++) {
        const std::vector<std::string> row = cells(line);
        if (row.empty() || row[0].empty() || row[0][0] == '#') continue;
        const auto wrong = [&](const std::string &what) { why = "line " + std::to_string(n) + ": " + what; return false; };
        const Kind *k = kind_named(row[0]);
        if (!k) return wrong("there is no kind \"" + row[0] + "\"");
        const uint32_t here = at + uint32_t(out.size());
        if (row.size() < 2 || std::strtoul(row[1].c_str(), nullptr, 16) != here)
            return wrong("is to be at " + format("%06X", here) + ": rows can't move, or have more or fewer values");
        if (k->opcode >= 0) put(out, uint32_t(k->opcode), 2);
        const size_t values = std::strlen(k->values);
        if (values ? row.size() == 2 || (row.size() - 2) % values : row.size() != 2) return wrong("has too many or too few values");
        for (size_t i = 2; i < row.size(); i++) {
            const char value = k->values[(i - 2) % values];
            uint32_t v;
            if (!parse(value, row[i], here, v)) return wrong("\"" + row[i] + "\" can't be there");
            put(out, v, width(value));
        }
    }
    if (out.size() == size) return true;
    why = "makes " + std::to_string(out.size()) + " bytes, has to make " + std::to_string(size);
    return false;
}

}  // namespace assets
