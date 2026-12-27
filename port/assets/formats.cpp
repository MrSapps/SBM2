#include "formats.hpp"

#include <algorithm>
#include <cstdio>
#include <sstream>

#include "csv.hpp"

namespace assets {
namespace {

constexpr uint32_t kLongestRun = 64, kPieceBits = 10;
constexpr uint8_t kTextEnd = 0xFF;

}  // namespace

// ---- numbers ----

std::string to_csv(const std::vector<uint32_t> &numbers, uint32_t width, const char *format) {
    std::string out;
    char b[16];
    for (size_t i = 0; i < numbers.size(); i++) {
        std::snprintf(b, sizeof b, format, unsigned(numbers[i]));
        out += b;
        out += (i + 1) % width && i + 1 != numbers.size() ? ',' : '\n';
    }
    return out;
}

bool from_csv(const Bytes &file, size_t least, uint32_t most, std::vector<uint32_t> &out, std::string &why) {
    CsvReader in(file);
    out.clear();
    for (std::vector<std::string> cells; in.next(cells);) {
        for (const std::string &cell : cells) {
            long v;
            if (cell.empty()) continue;
            if (!csv_number(cell, v) || v < 0 || v > long(most)) {
                why = "line " + std::to_string(in.line()) + ": \"" + cell + "\" is not a number from 0 to " + std::to_string(most);
                return false;
            }
            out.push_back(uint32_t(v));
        }
    }
    if (out.size() >= least) return true;
    why = "has " + std::to_string(out.size()) + " numbers, needs " + std::to_string(least);
    return false;
}

std::vector<uint32_t> words_of(const Bytes &b) {
    std::vector<uint32_t> out;
    for (size_t i = 0; i + 1 < b.size(); i += 2) out.push_back(word_at(b, i));
    return out;
}
Bytes bytes_of(const std::vector<uint32_t> &words) {
    Bytes out;
    for (uint32_t w : words) put_word(out, uint16_t(w));
    return out;
}

// ---- colours: the JASC palette files many picture editors read ----

std::string to_pal(const Bytes &colours) {
    std::string out = "JASC-PAL\n0100\n" + std::to_string(colours.size() / 2) + "\n";
    const auto wide = [](int v) { return v << 3 | v >> 2; };
    char b[32];
    for (size_t i = 0; i < colours.size(); i += 2) {
        const int c = word_at(colours, i);
        std::snprintf(b, sizeof b, "%d %d %d\n", wide(c & 31), wide(c >> 5 & 31), wide(c >> 10 & 31));
        out += b;
    }
    return out;
}

bool from_pal(const Bytes &file, size_t bytes, Bytes &out, std::string &why) {
    std::istringstream in(text_of(file));
    std::string kind, version;
    size_t count = 0;
    if (!(in >> kind >> version >> count) || kind != "JASC-PAL") { why = "not a JASC palette"; return false; }
    if (count != bytes / 2) { why = "has " + std::to_string(count) + " colours, has to have " + std::to_string(bytes / 2); return false; }
    out.clear();
    for (size_t i = 0; i < count; i++) {
        int r, g, b;
        if (!(in >> r >> g >> b) || r < 0 || g < 0 || b < 0 || r > 255 || g > 255 || b > 255) { why = "has a bad colour"; return false; }
        put_word(out, uint16_t(r >> 3 | g >> 3 << 5 | b >> 3 << 10));
    }
    return true;
}

// ---- text ----

std::string bytes_to_text(const Bytes &b) { return std::string(b.begin(), std::find(b.begin(), b.end(), kTextEnd)); }

bool text_to_bytes(const Bytes &file, Bytes &out, std::string &why) {
    out.clear();
    for (const char letter : text_of(file)) {
        const uint8_t c = uint8_t(letter);
        if (c == '\r') continue;
        if (c != '\n' && (c < ' ' || c > '~')) { why = "has a letter the game does not have"; return false; }
        out.push_back(c);
    }
    out.push_back(kTextEnd);
    return true;
}

// ---- a stage's map ----

std::vector<uint32_t> pieces_of(const Bytes &b) {
    const size_t cells = size_t(b[0]) * b[1];
    std::vector<uint32_t> out;
    for (size_t at = 2; out.size() < cells && at + 2 <= b.size(); at += 2) {
        const uint16_t word = word_at(b, at);
        for (int left = (word >> kPieceBits) + 1; left && out.size() < cells; left--) out.push_back(word & kLastPiece);
    }
    return out;
}

Bytes runs_of(const std::vector<uint32_t> &pieces, uint16_t size) {
    Bytes out;
    put_word(out, size);
    for (size_t i = 0; i < pieces.size();) {
        size_t n = 1;
        while (i + n < pieces.size() && n < kLongestRun && pieces[i + n] == pieces[i]) n++;
        put_word(out, uint16_t((n - 1) << kPieceBits | pieces[i]));
        i += n;
    }
    return out;
}

}  // namespace assets
