#include "pack.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>
#include <sstream>
#include <zlib.h>

#include "catalogue.hpp"
#include "csv.hpp"
#include "samples.hpp"
#include "sound_parts.hpp"
#include "tiles.hpp"

namespace assets {
namespace {

constexpr char kFirstLine[] = "sbm2 assets 2";
constexpr size_t kImageSize = 2 * kRomSize;
// The frame waits: lda $0036 / cmp $0036 / beq (the machine's clock looks for them; they are all that is left
// of the original's code).
constexpr uint8_t kWaitLoop[] = {0xAD, 0x36, 0x00, 0xCD, 0x36, 0x00, 0xF0, 0xFB};
constexpr uint32_t kMapWidth = 64, kLongestRun = 64, kPieceBits = 10;

uint32_t checksum(const Bytes &b) { return uint32_t(crc32(0, b.data(), uInt(b.size()))); }

Bytes part_of(const Bytes &b, uint32_t at, size_t size) {
    const auto from = b.begin() + ptrdiff_t(at - kRomBase);
    return Bytes(from, from + ptrdiff_t(size));
}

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

bool from_csv(const Bytes &file, size_t count, uint32_t most, std::vector<uint32_t> &out, std::string &why) {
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
    if (out.size() == count) return true;
    why = "has " + std::to_string(out.size()) + " numbers, has to have " + std::to_string(count);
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

constexpr uint8_t kTextEnd = 0xFF;

bool text_to_bytes(const Bytes &file, size_t size, Bytes &out, std::string &why) {
    out.clear();
    for (const char letter : text_of(file)) {
        const uint8_t c = uint8_t(letter);
        if (c == '\r') continue;
        if (c != '\n' && (c < ' ' || c > '~')) { why = "has a letter the game does not have"; return false; }
        out.push_back(c);
    }
    if (out.size() + 1 > size) { why = "is " + std::to_string(out.size() + 1 - size) + " letters too long"; return false; }
    out.resize(size, kTextEnd);
    return true;
}

// ---- a stage's map ----

std::vector<uint32_t> pieces_of(const Bytes &b, size_t at) {
    const size_t cells = size_t(b[at]) * b[at + 1];
    std::vector<uint32_t> out;
    while (out.size() < cells && at + 4 <= b.size()) {
        at += 2;
        const uint16_t word = word_at(b, at);
        for (int left = (word >> kPieceBits) + 1; left && out.size() < cells; left--) out.push_back(word & ((1 << kPieceBits) - 1));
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

// ---- files from bytes ----

Bytes text(const std::string &s) { return Bytes(s.begin(), s.end()); }

Bytes file_of(const Asset &a, const Bytes &rom) {
    const Bytes bytes = part_of(rom, a.at, a.size);
    size_t at = a.args.empty() ? 0 : a.args[0];
    switch (a.kind) {
    case Kind::Raw: return bytes;
    case Kind::Tiles: return to_png(tiles_to_picture(bytes, int(a.args[0]), a.colour_rows, a.palette));
    case Kind::PackedTiles:
        return to_png(tiles_to_picture(unpack_rows(bytes, at, word_at(bytes, 0), a.args[1]), 4, a.colour_rows, a.palette));
    case Kind::Nibbles: return to_png(nibbles_to_picture(bytes, a.palette));
    case Kind::Colours: return text(to_pal(bytes));
    case Kind::Grid8: return text(to_csv(std::vector<uint32_t>(bytes.begin(), bytes.end()), a.args[0], "%u"));
    case Kind::Grid16: return text(to_csv(words_of(bytes), a.args[0], "0x%04X"));
    case Kind::PackedGrid: return text(to_csv(words_of(unpack_rows(bytes, at, word_at(bytes, 0), a.args[1])), 32, "0x%04X"));
    case Kind::MapRuns: return text(to_csv(pieces_of(bytes, 0), kMapWidth, "%u"));
    case Kind::Sample: {
        Wave w;
        w.samples = decode_brr(bytes);
        if (brr_loops(bytes)) w.loop_from = int(a.args[0] * kBrrSamples);
        return to_wav(w);
    }
    case Kind::Instruments: case Kind::Song: case Kind::Effects: return sound_file(a, bytes);
    case Kind::Text: return Bytes(bytes.begin(), std::find(bytes.begin(), bytes.end(), kTextEnd));
    case Kind::Listing: return text(rows_to_csv(bytes, a.rows));
    case Kind::Fill: case Kind::Bytes: break;
    }
    return {};
}

// ---- bytes from files ----

struct Line {
    Kind kind;
    uint32_t at = 0, size = 0;
    std::string file;
    std::vector<uint32_t> args;
};

class Loader {
public:
    Loader(const std::string &folder, Image &image) : folder_(folder), image_(image) {
        image_.data.assign(kImageSize, 0);
        image_.moved.clear();
        image_.edited.clear();
        image_.notes.clear();
    }

    bool run(std::string &why) {
        Bytes index;
        if (!read_file(folder_ + "/index.txt", index)) { why = folder_ + " has no index.txt"; return false; }
        std::istringstream in(std::string(index.begin(), index.end()));
        std::string text;
        if (!std::getline(in, text) || text != kFirstLine) { why = "index.txt is not one of this version: extract the assets again"; return false; }
        while (std::getline(in, text)) {
            if (text.empty()) continue;
            if (!take(text, why)) return false;
        }
        for (const Block &b : larger_) if (!move(b, why)) return false;
        for (const auto &part : sounds_) {
            Bytes bytes;
            if (!part.second.assemble(bytes, why) || !put_or_move(part.first, part.second.size, bytes, why)) return false;
            image_.notes.insert(image_.notes.end(), part.second.notes().begin(), part.second.notes().end());
        }
        std::sort(image_.moved.begin(), image_.moved.end(), [](const Move &a, const Move &b) { return a.from < b.from; });
        return true;
    }

private:
    // A packed block: its rows, and how many more the game reads after it.
    struct Block { uint32_t at, size, header, tiles, reads_on; uint16_t marker; Bytes rows; };

    bool take(const std::string &text, std::string &why) {
        std::istringstream in(text);
        std::string kind;
        Line l;
        in >> kind >> std::hex >> l.at;
        if (kind == "wait") {
            if (!fits(l.at, sizeof kWaitLoop)) { why = "index.txt: " + text; return false; }
            std::copy(std::begin(kWaitLoop), std::end(kWaitLoop), at(l.at));
            return true;
        }
        if ((kind == kind_name(Kind::Fill) || kind == kind_name(Kind::Bytes))) return take_filler(kind == kind_name(Kind::Fill), l.at, in, text, why);
        uint32_t sum = 0;
        in >> std::dec >> l.size >> std::hex >> sum >> std::dec >> l.file;
        if (!in || !fits(l.at, l.size) || !kind_from(kind, l.kind)) { why = "index.txt: " + text; return false; }
        for (uint32_t v; in >> v;) l.args.push_back(v);
        if (!has_kind_args(l.kind, l.args.size()) || !good_sizes(l)) { why = "index.txt: " + text; return false; }
        Bytes file;
        if (!read_file(folder_ + "/" + l.file, file)) { why = "can't read " + folder_ + "/" + l.file; return false; }
        if (checksum(file) != sum && std::find(image_.edited.begin(), image_.edited.end(), l.file) == image_.edited.end())
            image_.edited.push_back(l.file);
        if (put(l, file, why)) return true;
        why = l.file + ": " + why;
        return false;
    }

    // `fill ADDRESS SIZE VALUE`, `bytes ADDRESS SIZE VALUES`: no file.
    bool take_filler(bool same, uint32_t to, std::istringstream &in, const std::string &text, std::string &why) {
        uint32_t size = 0;
        std::vector<uint32_t> values;
        in >> std::dec >> size;
        for (uint32_t v; in >> v;) values.push_back(v);
        if (!fits(to, size) || values.size() != (same ? 1 : size)) { why = "index.txt: " + text; return false; }
        for (uint32_t i = 0; i < size; i++) at(to)[i] = uint8_t(values[same ? 0 : i]);
        return true;
    }

    // What the readers of the files count on.
    static bool good_sizes(const Line &l) {
        constexpr uint32_t kMostTiles = 512, kLongestHeader = 4;
        switch (l.kind) {
        case Kind::Tiles: return l.args[0] == 2 || l.args[0] == 4;
        case Kind::PackedTiles: case Kind::PackedGrid:
            return l.args[0] >= 2 && l.args[0] <= kLongestHeader && l.size >= l.args[0] && l.args[1] <= l.args[2] && l.args[2] <= kMostTiles;
        case Kind::MapRuns: return l.size >= 4;
        case Kind::Colours: case Kind::Grid16: return l.size % 2 == 0;
        case Kind::Sample: return l.size % kBrrBlock == 0;
        default: return true;
        }
    }

    static bool fits(uint32_t a, size_t size) { return a >= kRomBase && a - kRomBase < kRomSize && size <= kRomSize - (a - kRomBase); }
    Bytes::iterator at(uint32_t a) { return image_.data.begin() + ptrdiff_t(a - kRomBase); }

    bool put(const Line &l, const Bytes &file, std::string &why) {
        Bytes bytes;
        Picture picture;
        std::vector<uint32_t> numbers;
        switch (l.kind) {
        case Kind::Raw: bytes = file; break;
        case Kind::Tiles:
            if (!from_png(file, picture, why) || !picture_to_tiles(picture, int(l.args[0]), l.size, bytes, why)) return false;
            break;
        case Kind::Nibbles:
            if (!from_png(file, picture, why) || !picture_to_nibbles(picture, l.size, bytes, why)) return false;
            break;
        case Kind::Colours:
            if (!from_pal(file, l.size, bytes, why)) return false;
            break;
        case Kind::Grid8:
            if (!from_csv(file, l.size, 0xFF, numbers, why)) return false;
            bytes.assign(numbers.begin(), numbers.end());
            break;
        case Kind::Grid16:
            if (!from_csv(file, l.size / 2, 0xFFFF, numbers, why)) return false;
            bytes = bytes_of(numbers);
            break;
        case Kind::PackedTiles:
            if (!from_png(file, picture, why) || !picture_to_tiles(picture, 4, l.args[1] * kRowBytes, bytes, why)) return false;
            return put_packed(l, bytes);
        case Kind::PackedGrid:
            if (!from_csv(file, l.args[1] * kRowWords, 0xFFFF, numbers, why)) return false;
            return put_packed(l, bytes_of(numbers));
        case Kind::MapRuns: return put_map(l, file, why);
        case Kind::Sample: return put_sample(l, file, why);
        case Kind::Text:
            if (!text_to_bytes(file, l.size, bytes, why)) return false;
            break;
        case Kind::Listing:
            if (!rows_from_csv(file, l.at, l.size, bytes, why)) return false;
            break;
        case Kind::Fill: case Kind::Bytes: return false;     // (have no file)
        case Kind::Instruments: case Kind::Song: case Kind::Effects: {
            SoundPart &part = sounds_[l.at];
            part.size = l.size;
            return part.take(l.kind, l.args, l.file, file, why);
        }
        }
        if (bytes.size() != l.size) {
            why = "is " + std::to_string(bytes.size()) + " bytes, has to be " + std::to_string(l.size);
            return false;
        }
        std::copy(bytes.begin(), bytes.end(), at(l.at));
        return true;
    }

    // In its place if it fits there. A block the game reads past must end exactly where it did, with the marker
    // it had; else it moves.
    bool put_packed(const Line &l, const Bytes &rows) {
        const Block b{l.at, l.size, l.args[0], l.args[2], l.args[2] - l.args[1], uint16_t(l.args[3]), rows};
        const uint16_t marker = marker_for(rows, b.marker);
        const Bytes bytes = packed(b, rows, marker);
        const bool as_it_was = bytes.size() == l.size && marker == b.marker;
        if (as_it_was || (bytes.size() <= l.size && !b.reads_on)) std::copy(bytes.begin(), bytes.end(), at(l.at));
        else larger_.push_back(b);
        return true;
    }

    // Behind the image. What the game reads after the block comes along, unpacked with the marker it was read with.
    bool move(const Block &b, std::string &why) {
        Bytes rows = b.rows;
        size_t behind = b.at - kRomBase + b.size;
        const Bytes more = unpack_rows(image_.data, behind, b.marker, b.reads_on);
        rows.insert(rows.end(), more.begin(), more.end());
        return append(b.at, packed(b, rows, marker_for(rows, b.marker)), why);
    }

    static Bytes packed(const Block &b, const Bytes &rows, uint16_t marker) {
        Bytes out;
        put_word(out, marker);
        if (b.header == 4) put_word(out, uint16_t(b.tiles / 32));
        const Bytes body = pack_rows(rows, marker);
        out.insert(out.end(), body.begin(), body.end());
        return out;
    }

    bool append(uint32_t from, const Bytes &bytes, std::string &why) {
        if (bytes.size() > kImageSize - end_) { why = "the edited files need more room than there is"; return false; }
        std::copy(bytes.begin(), bytes.end(), image_.data.begin() + ptrdiff_t(end_));
        image_.moved.push_back({from, uint32_t(kRomBase + end_)});
        end_ += bytes.size();
        return true;
    }

    // The bytes that are there already (the file before it in the index has them) stay if they mean the same.
    bool put_map(const Line &l, const Bytes &file, std::string &why) {
        const Bytes old(at(l.at), at(l.at) + ptrdiff_t(l.size));
        const size_t cells = size_t(l.args[0] & 0xFF) * (l.args[0] >> 8);
        std::vector<uint32_t> pieces;
        if (!from_csv(file, cells, (1u << kPieceBits) - 1, pieces, why)) return false;
        if (word_at(old, 0) == l.args[0] && pieces_of(old, 0) == pieces) return true;
        const Bytes runs = runs_of(pieces, uint16_t(l.args[0]));
        return put_or_move(l.at, l.size, runs, why);
    }

    bool put_or_move(uint32_t to, uint32_t room, const Bytes &bytes, std::string &why) {
        if (bytes.size() > room) return append(to, bytes, why);
        std::copy(bytes.begin(), bytes.end(), at(to));
        return true;
    }

    bool put_sample(const Line &l, const Bytes &file, std::string &why) {
        const Bytes old(at(l.at), at(l.at) + ptrdiff_t(l.size));
        Wave w;
        if (!from_wav(file, w, why)) return false;
        if (w.samples == decode_brr(old)) return true;
        const Bytes brr = encode_brr(w.samples, old, l.args[0]);
        std::copy(brr.begin(), brr.end(), at(l.at));
        return true;
    }

    std::string folder_;
    Image &image_;
    std::vector<Block> larger_;
    std::map<uint32_t, SoundPart> sounds_;     // by address, until all their files are read
    size_t end_ = kRomSize;
};

std::string index_line(const Asset &a, uint32_t sum) {
    std::string line = std::string(kind_name(a.kind));
    char b[48];
    std::snprintf(b, sizeof b, " %06X %u", unsigned(a.at), unsigned(a.size));
    line += b;
    if (!a.file.empty()) {
        std::snprintf(b, sizeof b, " %08X ", unsigned(sum));
        line += b + a.file;
    }
    for (uint32_t v : a.args) line += " " + std::to_string(v);
    return line + "\n";
}

// Bytes a file does not make again (a map packed less well than it could be): they come first, as they are.
bool makes_its_bytes(const Asset &a, const Bytes &rom) {
    if (a.kind != Kind::MapRuns) return true;
    const Bytes bytes = part_of(rom, a.at, a.size);
    return runs_of(pieces_of(bytes, 0), word_at(bytes, 0)) == bytes;
}

std::string wait_loops(const Bytes &rom) {
    std::string out;
    char b[32];
    for (auto it = rom.begin();; ++it) {
        it = std::search(it, rom.end(), std::begin(kWaitLoop), std::end(kWaitLoop));
        if (it == rom.end()) return out;
        std::snprintf(b, sizeof b, "wait %06X\n", unsigned(kRomBase + (it - rom.begin())));
        out += b;
    }
}

}  // namespace

bool extract(const Bytes &rom, const std::string &folder, Extracted &done, std::string &why) {
    std::string index = std::string(kFirstLine) + "\n" + wait_loops(rom);
    const std::vector<Asset> all = catalogue(rom);
    done = Extracted();
    const auto write = [&](const Asset &a) {
        if (a.file.empty()) { index += index_line(a, 0); return true; }
        const Bytes file = file_of(a, rom);
        if (!write_file(folder + "/" + a.file, file)) { why = "can't write " + folder + "/" + a.file; return false; }
        index += index_line(a, checksum(file));
        done.files++;
        return true;
    };
    std::set<uint32_t> counted;
    for (Asset a : all) {
        if (counted.insert(a.at).second && a.kind != Kind::Sample) done.bytes += a.size;
        if (a.kind == Kind::MapRuns) a.args = {word_at(rom, a.at - kRomBase)};
        if (!makes_its_bytes(a, rom)) {
            char name[32];
            std::snprintf(name, sizeof name, "data/%06X.bin", unsigned(a.at));
            if (!write({Kind::Raw, a.at, a.size, name, {}, {}, {}, {}})) return false;
        }
        if (!write(a)) return false;
    }
    if (!write_file(folder + "/index.txt", index)) { why = "can't write " + folder + "/index.txt"; return false; }

    Image again;
    if (!load(folder, again, why)) return false;
    for (const Asset &a : all)
        if (part_of(rom, a.at, a.size) != part_of(again.data, a.at, a.size)) { why = a.file + " does not make the same bytes again"; return false; }
    return true;
}

bool load(const std::string &folder, Image &out, std::string &why) { return Loader(folder, out).run(why); }

bool read_rom(const std::string &path, Bytes &out, std::string &why) {
    constexpr size_t kCopierHeader = 512, kNameAt = 0xFFC0;
    constexpr char kName[] = "SUPER BOMBERMAN2 ";
    if (!read_file(path, out)) { why = "can't read " + path; return false; }
    if (out.size() == kRomSize + kCopierHeader) out.erase(out.begin(), out.begin() + kCopierHeader);
    if (out.size() == kRomSize && !std::memcmp(&out[kNameAt], kName, sizeof kName - 1)) return true;
    why = path + " is not the ROM of Super Bomberman 2 (US)";
    return false;
}

}  // namespace assets
