#include "cell.hpp"

#include "csv.hpp"
#include "listing.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace assets {
namespace {

constexpr int kEdgeBase = 4096;
constexpr long kLongestWait = kScriptStop - kScriptWait - 1;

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

// Values that are said by a name, by the letter of the value.
constexpr struct { char value; uint16_t number; const char *name; } kNamed[] = {
    {'A', 0x100, "right"}, {'A', 0x200, "left"}, {'A', 0x400, "down"}, {'A', 0x800, "up"},      // (of the pad)
    {'F', 2, "right"}, {'F', 4, "left"}, {'F', 8, "down"}, {'F', 16, "up"},                     // (thrown::Direction)
    {'d', 1, "bombs_fall_out"}, {'d', 2, "mild"}, {'d', 3, "no_bombs"}, {'d', 4, "fast"}, {'d', 5, "slow"}, {'d', 6, "one_small_bomb"},
    {'t', 0, "speed"}, {'t', 4, "bomb"}, {'t', 8, "flame"}, {'t', 12, "full_flame"}, {'t', 16, "glove"}, {'t', 20, "kick"},
    {'t', 24, "pierce_bomb"}, {'t', 28, "remote_bomb"}, {'t', 32, "power_bomb"}, {'t', 36, "jelly_bomb"}, {'t', 40, "bomb_pass"},
    {'t', 44, "block_pass"}, {'t', kListEnd, kEnd},
};
constexpr uint32_t kRowCells = 64, kCellRows = 64;     // of a stage; two bytes a cell
constexpr uint32_t kPressed = 0x8000;
constexpr const char *kHold = "hold ", *kRest = "rest ";

// Where the original had them.
constexpr uint32_t kPaletteRows = 0x7E2420, kPaletteRowBytes = 32, kSceneTiles = 0x7F2000, kTileBytes = 32;

std::string format(const char *how, unsigned v) {
    char b[16];
    std::snprintf(b, sizeof b, how, v);
    return b;
}

// So many `parts`ths, all of their digits.
std::string decimal(uint32_t v, uint32_t parts = 256) {
    std::string out = std::to_string(v / parts);
    v %= parts;
    if (v) out += '.';
    for (; v; v = v * 10 % parts) out += char('0' + v * 10 / parts);
    return out;
}

// The nearest one.
bool parse_parts(const std::string &text, long &out, int parts = 256) {
    char *end;
    const double v = std::strtod(text.c_str(), &end);
    if (text.empty() || *end || !(v > -1000 && v < 1000)) return false;
    out = std::lround(v * parts);
    return true;
}

// The first byte is the whole part.
bool parse_decimal(const std::string &text, uint32_t &out) {
    long parts;
    if (!parse_parts(text, parts) || parts < 0 || parts > 0xFFFF) return false;
    out = uint32_t(parts / 256 | parts % 256 << 8);
    return true;
}

bool parse_speed(const std::string &text, uint32_t &out) {
    long parts;
    if (!parse_parts(text, parts) || parts < -0x8000 || parts > 0x7FFF) return false;
    out = uint32_t(parts);
    return true;
}

// "3-1": the world in the high digit, the number from 0 in the low one.
bool parse_stage(const std::string &text, uint32_t &out) {
    if (text.size() != 3 || text[1] != '-' || text[0] < '1' || text[0] > '5' || text[2] < '1' || text[2] > '8') return false;
    out = uint32_t((text[0] - '0') << 4 | (text[2] - '1'));
    return true;
}

// Pixels and 65536ths, in the first and the second word; or the second alone.
bool parse_fine(const std::string &text, bool whole, uint32_t &out) {
    constexpr int kParts = 0x10000;
    long parts;
    if (!parse_parts(text, parts, kParts) || parts < 0 || (!whole && parts >= kParts)) return false;
    out = whole ? uint32_t(parts / kParts | parts % kParts << 16) : uint32_t(parts);
    return true;
}

// "c4r6": column 4, row 6.
bool parse_place(const std::string &text, uint32_t &out) {
    const size_t r = text.find('r');
    long column, row;
    if (text[0] != 'c' || r == std::string::npos || !csv_number(text.substr(1, r - 1), column) || !csv_number(text.substr(r + 1), row)) return false;
    out = uint32_t(row * kRowCells + column) * 2;
    return column >= 0 && column < long(kRowCells) && row >= 0 && row < long(kCellRows);
}

// "hold 3", "rest 6".
bool parse_press(const std::string &text, uint32_t &out) {
    const bool hold = !text.compare(0, 5, kHold);
    long frames;
    if ((!hold && text.compare(0, 5, kRest)) || !csv_number(text.substr(5), frames) || frames < 1 || frames >= long(kPressed)) return false;
    out = uint32_t(frames) | (hold ? kPressed : 0);
    return true;
}

}  // namespace

bool refers(char value) { return value == 'N' || value == 'P'; }

uint32_t cell_bytes(char value) { return std::strchr("BXbKd", value) ? 1 : std::strchr("PRS", value) ? 3 : value == 'M' ? 4 : 2; }

std::string show_cell(char value, uint32_t v) {
    for (const auto &n : kNamed) if (n.value == value && n.number == v) return n.name;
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
    case 'M': return decimal((v & 0xFFFF) * 0x10000 + (v >> 16), 0x10000);
    case 'Q': return decimal(v, 0x10000);
    case 'c': return v == kListEnd ? kEnd : "c" + std::to_string(v / 2 % kRowCells) + "r" + std::to_string(v / 2 / kRowCells);
    case 'j': return v == kListEnd ? kEnd : (v & kPressed ? kHold : kRest) + std::to_string(v & ~kPressed);
    case 'O': return std::to_string(int(v) - kEdgeBase);
    case 'R': return std::to_string((v - kPaletteRows) / kPaletteRowBytes);
    case 'S': return std::to_string((v - kSceneTiles) / kTileBytes);
    default: return std::to_string(v);
    }
}

bool parse_cell(char value, const std::string &text, uint32_t &out) {
    for (const auto &n : kNamed) if (n.value == value && text == n.name) { out = n.number; return true; }
    if (std::strchr("AFdt", value)) return false;
    if (value == 'K' || value == 'k')
        for (const auto &k : kKit) if (text == k.name) { out = k.number; return true; }
    if (value == 'E')
        for (int kind = 0; kind < kObjectKindCount; kind++) if (text == kObjectKinds[kind]) { out = uint32_t(kind); return true; }
    if (std::strchr("ILcj", value) && text == kEnd) { out = kListEnd; return true; }
    if (value == 'I')
        for (uint32_t item = 0; item < kItemCount; item++) if (text == kItems[item]) { out = item; return true; }
    if (value == 'G') return parse_stage(text, out);
    if (value == 'D') return parse_decimal(text, out);
    if (value == 'V') return parse_speed(text, out);
    if (value == 'M' || value == 'Q') return parse_fine(text, value == 'M', out);
    if (value == 'c') return parse_place(text, out);
    if (value == 'j') return parse_press(text, out);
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
    default: return v >= 0 && v < (cell_bytes(value) == 1 ? 0x100 : 0x10000);
    }
}

}  // namespace assets
