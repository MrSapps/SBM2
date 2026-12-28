#include "pack.hpp"

#include <cstring>
#include <sstream>

#include "addresses.hpp"
#include "catalogue.hpp"
#include "formats.hpp"
#include "labels.hpp"
#include "layout.hpp"
#include "sound_book.hpp"
#include "tiles.hpp"

namespace assets {
namespace {

constexpr char kFirstLine[] = "sbm2 assets 6";
constexpr uint32_t kMapWidth = 64, kGridWidth = 32;

Bytes part_of(const Bytes &b, uint32_t at, size_t size) {
    const auto from = b.begin() + ptrdiff_t(at - kRomBase);
    return Bytes(from, from + ptrdiff_t(size));
}

bool is_packed(Kind kind) { return kind == Kind::PackedTiles || kind == Kind::PackedGrid; }

// ---- files from the ROM ----

Bytes text(const std::string &s) { return Bytes(s.begin(), s.end()); }

// The rows of a packed block, as the game reads them: of some, on into whatever comes next.
Bytes rows_of(const Asset &a, const Bytes &rom) {
    size_t at = a.at - kRomBase;
    const uint16_t marker = word_at(rom, at);
    at += a.args[0];
    return unpack_rows(rom, at, marker, a.args[2]);
}

Bytes file_of(const Asset &a, const Bytes &rom, const Names &names) {
    const Bytes bytes = part_of(rom, a.at, a.size);
    switch (a.kind) {
    case Kind::Raw: return bytes;
    case Kind::Tiles: return to_png(tiles_to_picture(bytes, int(a.args[0]), a.colour_rows, a.palette));
    case Kind::PackedTiles: return to_png(tiles_to_picture(rows_of(a, rom), 4, a.colour_rows, a.palette));
    case Kind::Nibbles: return to_png(nibbles_to_picture(bytes, a.palette));
    case Kind::Colours: return text(to_pal(bytes));
    case Kind::Grid8: return text(to_csv(std::vector<uint32_t>(bytes.begin(), bytes.end()), a.args[0], "%u"));
    case Kind::Grid16: return text(to_csv(words_of(bytes), a.args[0], "0x%04X"));
    case Kind::PackedGrid: return text(to_csv(words_of(rows_of(a, rom)), kGridWidth, "0x%04X"));
    case Kind::MapRuns: return text(to_csv(pieces_of(bytes), kMapWidth, "%u"));
    case Kind::Text: return text(bytes_to_text(bytes));
    case Kind::Listing: return text(rows_to_csv(rom, a.rows, names));
    }
    return {};
}

// What the index says about a file: what can't be told from the file itself, and how much the game counts on.
std::vector<uint32_t> index_args(const Asset &a, const Bytes &rom) {
    switch (a.kind) {
    case Kind::Tiles: return {a.args[0], a.size / (a.args[0] * 8)};
    case Kind::PackedTiles: case Kind::PackedGrid: return {a.args[0], a.args[2]};
    case Kind::Nibbles: return {a.size / 32};
    case Kind::Colours: return {a.size / 2};
    case Kind::Grid8: return {a.size};
    case Kind::Grid16: return {a.size / 2};
    case Kind::MapRuns: return {rom[a.at - kRomBase], rom[a.at - kRomBase + 1]};
    default: return {};
    }
}

// ---- bytes from files ----

struct Line {
    Kind kind;
    std::string file;
    std::vector<uint32_t> args;
};

// What the readers of the files count on.
bool good_args(const Line &l) {
    constexpr uint32_t kMost = 0x10000, kMostSide = 0xFF;
    for (uint32_t v : l.args) if (!v || v > kMost) return false;
    switch (l.kind) {
    case Kind::Tiles: return l.args[0] == 2 || l.args[0] == 4;
    case Kind::PackedTiles: case Kind::PackedGrid: return l.args[0] == 2 || (l.args[0] == 4 && l.args[1] % 32 == 0);
    case Kind::MapRuns: return l.args[0] <= kMostSide && l.args[1] <= kMostSide;
    default: return true;
    }
}

// Rows of sixteen words; one of the same word everywhere is a marker and that word.
Bytes packed(uint32_t header, const Bytes &rows) {
    constexpr uint16_t kUsualMarker = 0xFFFF;
    const uint16_t marker = marker_for(rows, kUsualMarker);
    Bytes out;
    put_word(out, marker);
    if (header == 4) put_word(out, uint16_t(rows.size() / kRowBytes / 32));
    const Bytes body = pack_rows(rows, marker);
    out.insert(out.end(), body.begin(), body.end());
    return out;
}

bool read_block(const Line &l, const Bytes &file, Block &out, std::string &why) {
    Picture picture;
    std::vector<uint32_t> numbers;
    Bytes rows;
    out.file = l.file;
    switch (l.kind) {
    case Kind::Raw: out.bytes = file; return true;
    case Kind::Tiles: return from_png(file, picture, why) && picture_to_tiles(picture, int(l.args[0]), l.args[1] * l.args[0] * 8, out.bytes, why);
    case Kind::Nibbles: return from_png(file, picture, why) && picture_to_nibbles(picture, l.args[0] * 32, out.bytes, why);
    case Kind::Colours: return from_pal(file, l.args[0] * 2, out.bytes, why);
    case Kind::Grid8:
        if (!from_csv(file, l.args[0], 0xFF, numbers, why)) return false;
        out.bytes.assign(numbers.begin(), numbers.end());
        return true;
    case Kind::Grid16:
        if (!from_csv(file, l.args[0], 0xFFFF, numbers, why)) return false;
        out.bytes = bytes_of(numbers);
        return true;
    case Kind::PackedTiles:
        if (!from_png(file, picture, why) || !picture_to_tiles(picture, 4, l.args[1] * kRowBytes, rows, why)) return false;
        out.bytes = packed(l.args[0], rows);
        return true;
    case Kind::PackedGrid:
        if (!from_csv(file, l.args[1] * kRowWords, 0xFFFF, numbers, why)) return false;
        numbers.resize(l.args[1] * kRowWords);
        out.bytes = packed(l.args[0], bytes_of(numbers));
        return true;
    case Kind::MapRuns:
        if (!from_csv(file, l.args[0] * l.args[1], kLastPiece, numbers, why)) return false;
        numbers.resize(l.args[0] * l.args[1]);
        out.bytes = runs_of(numbers, uint16_t(l.args[0] | l.args[1] << 8));
        return true;
    case Kind::Text: return text_to_bytes(file, out.bytes, why);
    case Kind::Listing: return rows_from_csv(file, out, why);
    }
    return false;
}

// ---- the index ----

constexpr char kGroup[] = "group", kLooseFiles[] = "loose", kName[] = "name";

class Loader {
public:
    Loader(const std::string &folder, Image &image) : folder_(folder), image_(image) {}

    bool run(std::string &why) {
        Bytes index;
        if (!read_file(folder_ + "/index.txt", index)) { why = folder_ + " has no index.txt"; return false; }
        std::istringstream in(std::string(index.begin(), index.end()));
        std::string line;
        if (!std::getline(in, line) || line != kFirstLine) { why = "index.txt is not one of this version: extract the assets again"; return false; }
        while (std::getline(in, line)) if (!line.empty() && !take(line, why)) return false;
        return layout_.arrange(image_.data, why) && find_names(why);
    }

private:
    bool take(const std::string &line, std::string &why) {
        std::istringstream in(line);
        std::string word;
        in >> word;
        const auto bad = [&] { why = "index.txt: " + line; return false; };
        if (word == kGroup) { group_++; return true; }
        if (word == kLooseFiles) { group_ = Layout::kLoose; return true; }
        if (word == kName) {
            std::string name, what;
            if (!(in >> name >> what)) return bad();
            names_[name] = what;
            return true;
        }
        Line l;
        if (!kind_from(word, l.kind) || !(in >> l.file)) return bad();
        for (uint32_t v; in >> v;) l.args.push_back(v);
        if (!in.eof() || !has_kind_args(l.kind, l.args.size()) || !good_args(l)) return bad();
        Bytes file;
        if (!read_file(folder_ + "/" + l.file, file)) { why = "can't read " + folder_ + "/" + l.file; return false; }
        Block block;
        if (!read_block(l, file, block, why)) { why = l.file + ": " + why; return false; }
        layout_.add(group_, std::move(block));
        return true;
    }

    // The game's names are labels of rows, or the index says what they are.
    bool find_names(std::string &why) {
        image_.places.resize(data::kNames);
        for (size_t n = 0; n < data::kNames; n++) {
            const std::string name = name_text(data::Name(n));
            const auto other = names_.find(name);
            if (layout_.find(other == names_.end() ? name : other->second, image_.places[n])) continue;
            why = "there is no " + name + ": a row of a table has to have this label";
            return false;
        }
        image_.files = layout_.placed();
        return true;
    }

    const std::string &folder_;
    Image &image_;
    Layout layout_;
    int group_ = 0;
    std::map<std::string, std::string> names_;
};

std::string index_line(const Asset &a, const Bytes &rom) {
    std::string line = std::string(kind_name(a.kind)) + " " + a.file;
    for (uint32_t v : index_args(a, rom)) line += " " + std::to_string(v);
    return line + "\n";
}

std::string index_of(const std::vector<Asset> &all, const Labels &labels, const Bytes &rom) {
    std::string out = std::string(kFirstLine) + "\n", loose = std::string(kLooseFiles) + "\n";
    uint32_t bank = 0;
    for (const Asset &a : all) {
        if (is_packed(a.kind)) { loose += index_line(a, rom); continue; }
        if (a.at >> 16 != bank) out += std::string(kGroup) + "\n";
        bank = a.at >> 16;
        out += index_line(a, rom);
    }
    out += loose;
    for (const std::string &name : labels.names()) out += std::string(kName) + " " + name + "\n";
    return out;
}

// ---- extracting ----

// Loads what was written and compares it with the ROM.
class Verifier {
public:
    Verifier(const Bytes &rom, const std::vector<Asset> &all, const Image &image) : rom_(rom), all_(all), image_(image) {
        for (const Asset &a : all) assets_[a.file] = &a;
        for (const Placed &p : image.files) {
            const Asset &a = *assets_.at(p.file);
            if (a.kind != Kind::Listing) { now_[a.at] = {p.at, a.size}; continue; }
            uint32_t at = p.at;
            for (const Row &row : a.rows) { now_[row.at] = {at, row.size}; at += row.size; }
        }
    }

    bool run(std::string &why) const {
        for (const Placed &p : image_.files) if (!same(*assets_.at(p.file), p)) { why = p.file + " does not say the same as the ROM"; return false; }
        for (size_t i = 0; i < kAddressCount; i++)
            if (moved(kAddresses[i].at) != image_.places[size_t(kAddresses[i].name)]) { why = std::string(name_text(kAddresses[i].name)) + " is not where it should be"; return false; }
        return image_.files.size() == all_.size();
    }

private:
    struct Now { uint32_t at, size; };

    uint32_t moved(uint32_t at) const {
        auto n = now_.upper_bound(at);
        if (n == now_.begin()) return at;
        --n;
        return at < n->first + n->second.size ? n->second.at + (at - n->first) : at;
    }

    bool same(const Asset &a, const Placed &p) const {
        const Bytes was = part_of(rom_, a.at, a.size), is = part_of(image_.data, p.at, p.size);
        if (is_packed(a.kind)) {
            size_t at = a.args[0];
            return unpack_rows(is, at, word_at(is, 0), a.args[2]) == rows_of(a, rom_) && (a.args[0] == 2 || word_at(is, 2) == word_at(was, 2));
        }
        if (a.kind == Kind::MapRuns) return word_at(was, 0) == word_at(is, 0) && pieces_of(was) == pieces_of(is);
        if (a.kind == Kind::Text) return bytes_to_text(was) == bytes_to_text(is);
        return a.kind == Kind::Listing ? same_rows(a, is) : was == is;
    }

    bool same_rows(const Asset &a, const Bytes &is) const {
        size_t at = 0;
        for (const Row &row : a.rows) {
            Bytes was = part_of(rom_, row.at, row.size);
            for (const RowReference &r : row_references(rom_, row))
                for (uint32_t i = 0; i < r.bytes; i++) was[r.offset + i] = uint8_t(moved(r.to) >> 8 * i);
            if (at + row.size > is.size() || !std::equal(was.begin(), was.end(), is.begin() + ptrdiff_t(at))) return false;
            at += row.size;
        }
        return at == is.size();
    }

    const Bytes &rom_;
    const std::vector<Asset> &all_;
    const Image &image_;
    std::map<std::string, const Asset *> assets_;
    std::map<uint32_t, Now> now_;
};

// Written, read again and written once more: the files have to be the same.
bool extract_sounds(const Bytes &rom, const std::string &folder, Extracted &done, std::string &why) {
    SoundBook book, again;
    Files files, second;
    std::vector<std::string> notes;
    if (!sounds_from_rom(rom, book) || !sound_files(book, files)) { why = "the music can't be read"; return false; }
    for (const auto &[name, bytes] : files) if (!write_file(folder + "/" + name, bytes)) { why = "can't write " + folder + "/" + name; return false; }
    if (!read_sound_files(folder, again, notes, why)) return false;
    if (!sound_files(again, second) || second != files) { why = "the sound files do not say the same when they are read"; return false; }
    done.files += files.size();
    return true;
}

}  // namespace

bool extract(const Bytes &rom, const std::string &folder, Extracted &done, std::string &why) {
    const std::vector<Asset> all = catalogue(rom);
    const Labels labels(rom, all);
    done = Extracted();
    for (const Asset &a : all) {
        if (!write_file(folder + "/" + a.file, file_of(a, rom, labels))) { why = "can't write " + folder + "/" + a.file; return false; }
        done.files++;
    }
    if (!write_file(folder + "/index.txt", index_of(all, labels, rom))) { why = "can't write " + folder + "/index.txt"; return false; }
    Image again;
    return extract_sounds(rom, folder, done, why) && load(folder, again, why) && Verifier(rom, all, again).run(why);
}

bool load(const std::string &folder, Image &out, std::string &why) {
    out = Image();
    return Loader(folder, out).run(why);
}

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
