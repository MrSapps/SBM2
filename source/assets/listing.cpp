#include "listing.hpp"

#include "cell.hpp"
#include "csv.hpp"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <set>

namespace assets {
namespace {

// The letters of `values`: cell.hpp. Some bytes have no cell: '_' is a word of 0, '.' a byte of 0, and '^' says again where
// the first cell of the row says it is.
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
    {"pointers0", -1, "P.", "a place"},
    {"flights", -1, "P.", "the flights over 0 to 5 cells"},
    {"flights_by_way", -1, "P.P.P.^.P.^.^.^.P.", "the flight to nowhere, to the right, left, down and up"},
    {"flight", -1, "Hww", "state bits, speed across, speed down"},
    {"picture", -1, "PH", "its piece numbers, where it goes in the picture memory"},
    {"scene_tiles", -1, "SH", "the first of its tiles in the scene's, where it goes in the picture memory"},
    {"small", -1, "PPH", "the tile of each piece, its piece numbers, where it goes in the picture memory"},
    {"hurt", -1, "BP", "up to so many hit points (0: any), its list of colours"},
    {"hurt_colours", -1, "RP", "a row of the palette, its colours", 3},
    {"kit", -1, "K", "things a player has (cell.cpp has the names), none, or end"},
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
    {"items", -1, "I", "items by name (cell.cpp has the names), end"},
    {"counts", -1, "L", "how many of each: bomb, pierce_bomb, flame, full_flame, speed, remote_bomb, skull, glove, kick, power_bomb, jelly_bomb, heart, block_pass, bomb_pass, bonus, big_bonus; end"},
    {"stages", -1, "G", "world-number"},
    {"cells", -1, "c", "cells of the stage by column and row, both from 0; end"},
    {"pads", -1, "A", "right, left, down or up"},
    {"ways", -1, "F", "right, left, down or up"},
    {"pads_by_way", -1, "_AA_A___A", "a way each for right, left, down and up"},
    {"by_way", -1, "WWW_W___W", "a number each for no way, right, left, down and up"},
    {"motion_by_way", -1, "_HH_H___H", "bits for right, left, down and up: 1 runs left, 2 runs up, 4 and 8 slows down across and down"},
    {"push_by_way", -1, "........BXB.....BXB.............BXB.............................BXB.", "for right, left, down and up: pixels a frame across, bits of the motion (1 left, 2 up), pixels a frame down"},
    {"flung_by_way", -1, "____WQWQWQWQ____WQWQ____________WQWQ", "for right, left, down and up: pixels a frame across, how much slower each frame, the same down"},
    {"player_speed", -1, "M", "pixels a frame"},
    {"ice", -1, "QQ", "pixels a frame: what the pad adds, and the rest"},
    {"speed_floor", -1, "HW", "picture, speed level"},
    {"presses", -1, "j", "hold or rest, frames; end"},
    {"diseases", -1, "d", "diseases by name (cell.cpp has the names)"},
    {"things", -1, "t", "what a player has, by name (cell.cpp has the names); end"},
    {"enemy", -1, "BBBBCD", "tile set, burst sound (0 to 2), palette, hit points (255: flames do nothing), score class (0 to 7), pixels a frame"},
    {"bomber", -1, "BBBBW", "what the mini boss in the row above has: speeds, bombs, flames, bomb kind, frames between two bombs"},
};

const Kind *kind_named(const std::string &name) {
    for (const Kind &k : kKinds) if (name == k.name) return &k;
    return nullptr;
}

constexpr char kAgain = '^';
bool has_cell(char value) { return !std::strchr("_.^", value); }
uint32_t width(char value) { return value == '_' ? 2 : value == '.' ? 1 : value == '^' ? 3 : cell_bytes(value); }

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
            if (!refers(*v) && *v != kAgain) continue;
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
                if (*v == kAgain) ++next;
                if (!has_cell(*v)) continue;
                const std::string to = refers(*v) ? names.reference(next++->to) : "";
                out += "," + (to.empty() ? show_cell(*v, n) : to);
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
        const std::string values = k->values;
        const size_t cells = size_t(std::count_if(values.begin(), values.end(), has_cell));
        if (cells ? row.size() <= 2 || (row.size() - 2) % cells : row.size() > 2) return wrong("has too many or too few values");
        for (size_t next = 2; next < row.size();) {
            for (const char value : values) {
                uint32_t n = 0;
                if (has_cell(value) || value == kAgain) {
                    const std::string &cell = row[value == kAgain ? 2 : next++];
                    if (value == kAgain || (refers(value) && std::isalpha(uint8_t(cell[0])))) out.references.push_back({uint32_t(out.bytes.size()), value == 'N', cell, in.line()});
                    else if (!parse_cell(value, cell, n)) return wrong("\"" + cell + "\" can't be there");
                }
                put(out.bytes, n, width(value));
            }
        }
        put(out.bytes, 0, k->end);
    }
    return true;
}

}  // namespace assets
