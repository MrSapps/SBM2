// Edits asset files the way a person would and looks at what the game would load:
// assets_test FOLDER, a folder just extracted (it is changed and put back).
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <sstream>

#include "catalogue.hpp"
#include "pack.hpp"
#include "samples.hpp"
#include "tiles.hpp"

using namespace assets;

namespace {

int failures;

void check(bool ok, const std::string &what) {
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str());
    failures += !ok;
}

struct Entry { std::string kind, file; uint32_t at = 0, size = 0; std::vector<uint32_t> args; };

std::vector<Entry> read_index(const std::string &folder) {
    Bytes b;
    std::vector<Entry> all;
    if (!read_file(folder + "/index.txt", b)) return all;
    std::istringstream in(std::string(b.begin(), b.end()));
    std::string line;
    std::getline(in, line);
    while (std::getline(in, line)) {
        std::istringstream l(line);
        Entry e;
        std::string sum;
        l >> e.kind >> std::hex >> e.at >> std::dec >> e.size >> sum >> e.file;
        for (uint32_t v; l >> v;) e.args.push_back(v);
        if (l.eof() && !e.file.empty()) all.push_back(e);
    }
    return all;
}

uint32_t place_of(const Image &image, uint32_t at) {
    for (const Move &m : image.moved) if (m.from == at) return m.to;
    return at;
}

// A block's tiles as the game unpacks them.
Bytes tiles_of(const Image &image, const Entry &e) {
    size_t at = place_of(image, e.at) - kRomBase;
    const uint16_t marker = word_at(image.data, at);
    at += e.args[0];
    return unpack_rows(image.data, at, marker, e.args[2]);
}

bool only_edit(const Image &image, const std::string &file) { return image.edited.size() == 1 && image.edited[0] == file; }

class Tester {
public:
    explicit Tester(const std::string &folder) : folder_(folder), index_(read_index(folder)) {}

    bool run() {
        std::string why;
        if (!load(folder_, before_, why)) { std::printf("%s\n", why.c_str()); return false; }
        check(before_.edited.empty() && before_.moved.empty(), "a fresh folder has no edits");
        paint();
        maps();
        colours();
        sounds();
        mistakes();
        return true;
    }

private:
    // Loads with `file` changed, then puts it back.
    bool with(const std::string &file, const Bytes &changed, Image &image, std::string &why) {
        Bytes was;
        if (!read_file(folder_ + "/" + file, was) || !write_file(folder_ + "/" + file, changed)) { why = "can't write"; return false; }
        const bool ok = load(folder_, image, why);
        return write_file(folder_ + "/" + file, was) && ok;
    }

    // Every packed block in turn: all its even tiles are painted, so it needs the most room it can.
    void paint() {
        int blocks = 0, moved = 0, wrong = 0;
        for (const Entry &e : index_) {
            if (e.kind != "packed_tiles") continue;
            Bytes file;
            Picture p;
            std::string why;
            if (!read_file(folder_ + "/" + e.file, file) || !from_png(file, p, why)) { wrong++; continue; }
            for (size_t i = 0; i < p.pixels.size(); i++) p.pixels[i] = uint8_t((p.pixels[i] & 0xF0) | ((p.pixels[i] + i % 7 + i / 128) & 0x0F));
            Bytes wanted;
            Image image;
            picture_to_tiles(p, 4, e.args[1] * kRowBytes, wanted, why);
            const Bytes old = tiles_of(before_, e);
            wanted.insert(wanted.end(), old.begin() + ptrdiff_t(wanted.size()), old.end());
            blocks++;
            if (!with(e.file, to_png(p), image, why) || !only_edit(image, e.file) || tiles_of(image, e) != wanted) {
                if (!wrong++) std::printf("     %s %s\n", e.file.c_str(), why.c_str());
                continue;
            }
            moved += !image.moved.empty();
            // Nothing else has changed.
            Bytes rest = image.data;
            rest.resize(kRomSize);
            std::copy_n(before_.data.begin() + (e.at - kRomBase), e.size, rest.begin() + (e.at - kRomBase));
            if (!std::equal(rest.begin(), rest.end(), before_.data.begin())) wrong++;
        }
        check(blocks && !wrong, std::to_string(blocks) + " painted tile blocks load as painted (" + std::to_string(moved) + " of them moved)");
    }

    void maps() {
        for (const Entry &e : index_) {
            if (e.kind != "map_runs") continue;
            std::string csv, why;
            for (int i = 0; i < 64 * 64; i++) csv += std::to_string(i * 7 % 50) + (i % 64 == 63 ? "\n" : ",");
            Image image;
            const bool ok = with(e.file, Bytes(csv.begin(), csv.end()), image, why) && only_edit(image, e.file);
            size_t at = place_of(image, e.at) - kRomBase + 2;
            bool same = ok;
            for (int i = 0; same && i < 64 * 64; i++, at += 2) same = word_at(image.data, at) == i * 7 % 50;
            check(same && !image.moved.empty(), "a map with no two pieces alike side by side (" + e.file + ")");
            return;
        }
    }

    void colours() {
        for (const Entry &e : index_) {
            if (e.kind != "colours") continue;
            std::string pal = "JASC-PAL\n0100\n" + std::to_string(e.size / 2) + "\n", why;
            for (uint32_t i = 0; i < e.size / 2; i++) pal += "255 128 8\n";
            Image image;
            const bool ok = with(e.file, Bytes(pal.begin(), pal.end()), image, why);
            check(ok && word_at(image.data, e.at - kRomBase) == (31 | 16 << 5 | 1 << 10), "new colours (" + e.file + ")");
            return;
        }
    }

    // A sample made quieter: what is played has to be near what was asked for.
    void sounds() {
        int samples = 0;
        double worst = 0;
        for (const Entry &e : index_) {
            if (e.kind != "sample" || e.size < 40 * kBrrBlock) continue;
            Bytes file;
            Wave w;
            std::string why;
            if (!read_file(folder_ + "/" + e.file, file) || !from_wav(file, w, why)) continue;
            for (int16_t &s : w.samples) s = int16_t(s / 2);
            Image image;
            if (!with(e.file, to_wav(w), image, why) || !only_edit(image, e.file)) { check(false, e.file + " " + why); continue; }
            const auto from = image.data.begin() + (e.at - kRomBase);
            const std::vector<int16_t> got = decode_brr(Bytes(from, from + e.size));
            double error = 0, power = 1;
            for (size_t i = 0; i < got.size(); i++) {
                error += double(got[i] - w.samples[i]) * (got[i] - w.samples[i]);
                power += double(w.samples[i]) * w.samples[i];
            }
            worst = std::max(worst, error / power);
            samples++;
        }
        check(samples && worst < 0.01, std::to_string(samples) + " samples at half volume (largest error " + std::to_string(100 * worst) + "% of the power)");
    }

    void mistakes() {
        const auto refused = [&](const char *kind, const std::string &text, const std::string &what) {
            for (const Entry &e : index_) {
                if (e.kind != kind) continue;
                Image image;
                std::string why;
                const bool ok = with(e.file, Bytes(text.begin(), text.end()), image, why);
                check(!ok && why.find(e.file) != std::string::npos, what + ": " + why);
                return;
            }
        };
        refused("packed_tiles", "GIF89a", "a picture that is no PNG is refused");
        refused("colours", "JASC-PAL\n0100\n3\n0 0 0\n0 0 0\n0 0 0\n", "too few colours are refused");
        refused("map_runs", "1,2,3", "a map of the wrong size is refused");
        refused("grid8", "1,2,300", "a number out of range is refused");
        refused("sample", "", "an empty sound is refused");
        refused("raw", "x", "bytes of another length are refused");
        for (const Entry &e : index_) {
            if (e.kind != "packed_tiles") continue;
            Picture small;
            small.width = small.height = 8;
            small.pixels.assign(64, 0);
            small.palette.assign(16, 0);
            Image image;
            std::string why;
            const bool ok = with(e.file, to_png(small), image, why);
            check(!ok, "a picture of another size is refused: " + why);
            return;
        }
    }

    std::string folder_;
    std::vector<Entry> index_;
    Image before_;
};

}  // namespace

int main(int argc, char **argv) {
    if (argc != 2) { std::fprintf(stderr, "usage: assets_test FOLDER\n"); return 2; }
    if (!Tester(argv[1]).run()) return 1;
    std::printf("%s\n", failures ? "ASSETS: FAILED" : "ASSETS: all as it should be");
    return failures != 0;
}
