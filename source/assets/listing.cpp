#include "listing.hpp"

#include "csv.hpp"

#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>

namespace assets {
namespace {

// A value: B, X a byte (decimal, hexadecimal), b a signed one; W, H, w words likewise; N a reference to something
// in the same group of files, in 16 bits; P one to anything, or a number, in 24 bits; T the ticks of a wait; K a thing
// a player has, by name (k: in 16 bits); E a kind of enemy, by name; C twice the number; D whole and 256ths, as a decimal; V a
// speed in 256ths, signed, likewise; I an item, by name, or the end of a list; L a number or the end of a list; G a stage; O a distance with 4096 added; R a row of the palette and S a tile of the scene's, both kept as the
// original's places for them.
struct Kind {
    const char *name;
    int opcode;                       // a word before the values that the name stands for; -1: none
    const char *values;               // may come several times in a row
    const char *columns;
    uint32_t end = 0;                 // bytes of 0 after the last value
};
constexpr Kind kKinds[] = {
    {"bytes", -1, "B", nullptr},
    {"words", -1, "W", nullptr},
    {"signed", -1, "w", nullptr},
    {"hex", -1, "H", nullptr},
    {"near", -1, "N", "places in the same group of files"},
    {"pointers", -1, "P", "places"},
    {"pointers0", -1, "PB", "a place, 0"},
    {"paths", -1, "PB", "a path, or a list of paths, 0"},
    {"flight", -1, "Hww", "state bits, speed across, speed down"},
    {"picture", -1, "PH", "its piece numbers, where it goes in the picture memory"},
    {"scene_tiles", -1, "SH", "the first of its tiles in the scene's, where it goes in the picture memory"},
    {"small", -1, "PPH", "the tile of each piece, its piece numbers, where it goes in the picture memory"},
    {"hurt", -1, "BP", "up to so many hit points (0: any), its list of colours"},
    {"hurt_colours", -1, "RP", "a row of the palette, its colours", 3},
    {"kit", -1, "K", "things a player has (listing.cpp has the names), none, or end"},
    {"prize", -1, "kk", "what a player gets, twice"},
    {"map", -1, "NNN", "a map: its runs of pieces, the tile of each piece, the type of each piece"},
    {"show", kScriptShow, "N", "the picture"},
    {"wait", -1, "T", "frames"},
    {"goto", kScriptGoTo, "P", "the step that is next"},
    {"stop", kScriptStop, "", ""},
    {"count", -1, "B", "how many follow"},
    {"piece", -1, "bbXXX", "x, y, attributes, flags, tile"},
    {"sprite", -1, "bbXX", "x, y, tile, attributes"},
    {"frame", -1, "PB", "its sprites, frames"},
    {"look", -1, "PWB", "its map or script, frames, 0"},
    {"box", -1, "OOOO", "its left, right, top and bottom edge, in pixels from the place of what it belongs to"},
    {"point", -1, "ww", "x, y in pixels"},
    {"speed", -1, "VV", "pixels a frame, to the right and down"},
    {"area", -1, "wwww", "how wide, how far to the left it starts, how high, how far above it starts, in pixels"},
    {"object", -1, "WWE", "x, y, kind"},
    {"window", -1, "wwwwwwww", "the player's first cell: x, y; where the view starts: x, y; the part of the stage that is shown: left, top, width, height; all in pixels"},
    {"items", -1, "I", "items by name (listing.cpp has the names), end"},
    {"counts", -1, "L", "how many of each: bomb, pierce_bomb, flame, full_flame, speed, remote_bomb, skull, glove, kick, power_bomb, jelly_bomb, heart, block_pass, bomb_pass, bonus, big_bonus; end"},
    {"stages", -1, "G", "world-number"},
    {"enemy", -1, "BBBBCD", "tile set, burst sound (0 to 2), palette, hit points (255: flames do nothing), score class (0 to 7), pixels a frame"},
    {"bomber", -1, "BBBBW", "what the mini boss in the row above has: speeds, bombs, flames, bomb kind, frames between two bombs"},
};

const Kind *kind_named(const std::string &name) {
    for (const Kind &k : kKinds) if (name == k.name) return &k;
    return nullptr;
}

constexpr int kEdgeBase = 4096;
constexpr long kLongestWait = kScriptStop - kScriptWait - 1;

uint32_t width(char value) { return std::strchr("BXbK", value) ? 1 : std::strchr("PRS", value) ? 3 : 2; }

// What a player has (PlayerKit::numbered).
constexpr struct { uint8_t number; const char *name; } kKit[] = {
    {0xE0, "speeds"}, {0xE1, "bombs"}, {0xE2, "flames"}, {0xE5, "pierce_bombs"}, {0xE6, "remote_bombs"},
    {0xE7, "power_bombs"}, {0xE8, "jelly_bombs"}, {0xEF, "hearts"}, {0xF0, "level"}, {0xF1, "bombs_left"},
    {0xF4, "full_flames"}, {0xFA, "bomb_pass"}, {0xFB, "block_pass"}, {0xFE, "gloves"}, {0xFF, "kicks"},
    {0, "none"}, {0x80, "end"},
};

// The items by number, as their pictures show them (item_picture in source/game/tiles.hpp).
constexpr const char *kItems[] = {
    "bomb", "pierce_bomb", "flame", "full_flame", "speed", "remote_bomb", "skull", "glove", "kick", "power_bomb", "jelly_bomb",
    "heart", "block_pass", "bomb_pass", "bonus", "big_bonus",
};
constexpr uint32_t kItemCount = sizeof kItems / sizeof *kItems, kListEnd = 0xFFFF;
constexpr const char *kEnd = "end";

// Where the original had them.
constexpr uint32_t kPaletteRows = 0x7E2420, kPaletteRowBytes = 32, kSceneTiles = 0x7F2000, kTileBytes = 32;

std::string format(const char *how, unsigned v) {
    char b[16];
    std::snprintf(b, sizeof b, how, v);
    return b;
}

// 256ths, all of their digits.
std::string decimal(uint32_t v) {
    std::string out = std::to_string(v / 256);
    v %= 256;
    if (v) out += '.';
    for (; v; v = v * 10 % 256) out += char('0' + v * 10 / 256);
    return out;
}

// The nearest 256th.
bool parse_256ths(const std::string &text, long &out) {
    char *end;
    const double v = std::strtod(text.c_str(), &end);
    if (text.empty() || *end || !(v > -1000 && v < 1000)) return false;
    out = std::lround(v * 256);
    return true;
}

// The first byte is the whole part.
bool parse_decimal(const std::string &text, uint32_t &out) {
    long parts;
    if (!parse_256ths(text, parts) || parts < 0 || parts > 0xFFFF) return false;
    out = uint32_t(parts / 256 | parts % 256 << 8);
    return true;
}

bool parse_speed(const std::string &text, uint32_t &out) {
    long parts;
    if (!parse_256ths(text, parts) || parts < -0x8000 || parts > 0x7FFF) return false;
    out = uint32_t(parts);
    return true;
}

// "3-1": the world in the high digit, the number from 0 in the low one.
bool parse_stage(const std::string &text, uint32_t &out) {
    if (text.size() != 3 || text[1] != '-' || text[0] < '1' || text[0] > '5' || text[2] < '1' || text[2] > '8') return false;
    out = uint32_t((text[0] - '0') << 4 | (text[2] - '1'));
    return true;
}

bool refers(char value) { return value == 'N' || value == 'P'; }

std::string show(char value, uint32_t v) {
    switch (value) {
    case 'b': return std::to_string(int8_t(v));
    case 'w': return std::to_string(int16_t(v));
    case 'X': return format("0x%02X", v);
    case 'H': return format("0x%04X", v);
    case 'N': case 'P': return v < 0x100000 ? std::to_string(v) : format("0x%06X", v);
    case 'T': return std::to_string(v - kScriptWait);
    case 'K': case 'k':
        for (const auto &k : kKit) if (k.number == v) return k.name;
        return std::to_string(v);
    case 'E': return v < uint32_t(kObjectKindCount) ? kObjectKinds[v] : std::to_string(v);
    case 'I': return v == kListEnd ? kEnd : v < kItemCount ? kItems[v] : std::to_string(v);
    case 'L': return v == kListEnd ? kEnd : std::to_string(v);
    case 'G': return std::to_string(v >> 4) + "-" + std::to_string((v & 15) + 1);
    case 'C': return std::to_string(v / 2);
    case 'D': return decimal((v & 0xFF) * 256 + (v >> 8));
    case 'V': return int16_t(v) < 0 ? "-" + decimal(uint32_t(-int16_t(v))) : decimal(v);
    case 'O': return std::to_string(int(v) - kEdgeBase);
    case 'R': return std::to_string((v - kPaletteRows) / kPaletteRowBytes);
    case 'S': return std::to_string((v - kSceneTiles) / kTileBytes);
    default: return std::to_string(v);
    }
}

bool parse(char value, const std::string &text, uint32_t &out) {
    if (value == 'K' || value == 'k')
        for (const auto &k : kKit) if (text == k.name) { out = k.number; return true; }
    if (value == 'E')
        for (int kind = 0; kind < kObjectKindCount; kind++) if (text == kObjectKinds[kind]) { out = uint32_t(kind); return true; }
    if ((value == 'I' || value == 'L') && text == kEnd) { out = kListEnd; return true; }
    if (value == 'I')
        for (uint32_t item = 0; item < kItemCount; item++) if (text == kItems[item]) { out = item; return true; }
    if (value == 'G') return parse_stage(text, out);
    if (value == 'D') return parse_decimal(text, out);
    if (value == 'V') return parse_speed(text, out);
    long v;
    if (!csv_number(text, v)) return false;
    out = uint32_t(v);
    switch (value) {
    case 'b': return v >= -128 && v <= 127;
    case 'w': return v >= -32768 && v <= 32767;
    case 'P': return v >= 0 && v <= 0xFFFFFF;
    case 'E': return v >= 0 && v < kObjectKindCount;
    case 'I': return v >= 0 && v < long(kItemCount);
    case 'O': out += kEdgeBase; return v >= -kEdgeBase && v < kEdgeBase;
    case 'C': out *= 2; return v >= 0 && v < 8;
    case 'T': out += kScriptWait; return v >= 0 && v <= kLongestWait;
    case 'R': out = kPaletteRows + out * kPaletteRowBytes; return v >= 0 && v < 15;
    case 'S': out = kSceneTiles + out * kTileBytes; return v >= 0 && v < 256;
    default: return v >= 0 && v < (width(value) == 1 ? 0x100 : 0x10000);
    }
}

void put(Bytes &out, uint32_t v, uint32_t bytes) {
    for (; bytes; bytes--, v >>= 8) out.push_back(uint8_t(v));
}

}  // namespace

uint32_t row_unit(const std::string &kind) {
    const Kind *k = kind_named(kind);
    if (!k) return 0;
    uint32_t n = k->opcode >= 0 ? 2 : 0;
    for (const char *v = k->values; *v; v++) n += width(*v);
    return n;
}

uint32_t row_end(const std::string &kind) { return kind_named(kind)->end; }

std::vector<RowReference> row_references(const Bytes &rom, const Row &row) {
    std::vector<RowReference> out;
    const Kind &k = *kind_named(row.kind);
    uint32_t at = k.opcode >= 0 ? 2 : 0;
    while (*k.values && at + k.end < row.size) {
        for (const char *v = k.values; *v; at += width(*v++)) {
            if (!refers(*v)) continue;
            uint32_t to = 0;
            for (uint32_t i = 0; i < width(*v); i++) to |= uint32_t(rom[row.at - Layout::kBase + at + i]) << 8 * i;
            out.push_back({at, width(*v), width(*v) == 2 ? (row.at & 0xFF0000) | to : to});
        }
    }
    return out;
}

std::string rows_to_csv(const Bytes &rom, const std::vector<Row> &rows, const Names &names) {
    std::string out;
    std::set<std::string> said;
    for (const Row &r : rows) {
        const Kind *k = kind_named(r.kind);
        if (k->columns && *k->columns && said.insert(k->name).second) out += std::string("# ") + k->name + ": " + k->columns + "\n";
    }
    for (const Row &r : rows) {
        const Kind &k = *kind_named(r.kind);
        const std::vector<RowReference> references = row_references(rom, r);
        auto next = references.begin();
        if (!r.note.empty()) out += "# " + r.note + "\n";
        out += std::string(k.name) + "," + names.label(r.at);
        uint32_t at = k.opcode >= 0 ? 2 : 0;
        while (at + k.end < r.size) {
            for (const char *v = k.values; *v; at += width(*v++)) {
                uint32_t n = 0;
                for (uint32_t i = 0; i < width(*v); i++) n |= uint32_t(rom[r.at - Layout::kBase + at + i]) << 8 * i;
                const std::string to = refers(*v) ? names.reference(next++->to) : "";
                out += "," + (to.empty() ? show(*v, n) : to);
            }
        }
        out += "\n";
    }
    return out;
}

bool rows_from_csv(const Bytes &file, Block &out, std::string &why) {
    CsvReader in(file);
    for (std::vector<std::string> row; in.next(row);) {
        const auto wrong = [&](const std::string &what) { why = "line " + std::to_string(in.line()) + ": " + what; return false; };
        const Kind *k = kind_named(row[0]);
        if (!k) return wrong("there is no kind \"" + row[0] + "\"");
        if (row.size() > 1 && !row[1].empty()) {
            if (row[1].find('+') != std::string::npos || std::isdigit(uint8_t(row[1][0]))) return wrong("\"" + row[1] + "\" can't be a label");
            out.labels.push_back({row[1], uint32_t(out.bytes.size())});
        }
        if (k->opcode >= 0) put(out.bytes, uint32_t(k->opcode), 2);
        const size_t values = std::strlen(k->values);
        if (values ? row.size() <= 2 || (row.size() - 2) % values : row.size() > 2) return wrong("has too many or too few values");
        for (size_t i = 2; i < row.size(); i++) {
            const char value = k->values[(i - 2) % values];
            uint32_t v = 0;
            if (refers(value) && std::isalpha(uint8_t(row[i][0]))) out.references.push_back({uint32_t(out.bytes.size()), value == 'N', row[i], in.line()});
            else if (!parse(value, row[i], v)) return wrong("\"" + row[i] + "\" can't be there");
            put(out.bytes, v, width(value));
        }
        put(out.bytes, 0, k->end);
    }
    return true;
}

}  // namespace assets
