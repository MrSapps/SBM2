// The sounds as files, and back.
#include <cstdlib>

#include "csv.hpp"
#include "effects.hpp"
#include "samples.hpp"
#include "sound_book.hpp"

namespace assets {
namespace {

constexpr char kGroups[] = "sound/music.csv", kFilters[] = "sound/echo_filters.csv";

Bytes bytes_of(const std::string &s) { return Bytes(s.begin(), s.end()); }
std::string number(int v) { return std::to_string(v); }

std::string groups_to_csv(const SoundBook &book) {
    std::string out = "# What is loaded together, by the numbers of sound::Music (source/game/sound.hpp): samples, effects, tunes from 0\n";
    for (const SoundBook::Group &g : book.groups) {
        out += g.samples + "," + g.effects;
        for (const std::string &tune : g.tunes) out += "," + tune;
        out += "\n";
    }
    return out;
}

std::string samples_to_csv(const SampleSet &set) {
    std::string out = "# number; file, - for none; the sample it goes on from at its end, -1: it ends there;\n"
                      "# pitch, 256 for a wave of 16 samples a period, 0: always as it is; semitones added; 1/256 semitones added\n";
    int n = 0;
    for (const SampleSet::Entry &e : set.entries) {
        const audio::Sample &s = e.sample;
        out += number(n++) + "," + (e.file.empty() ? "-" : e.file + "," + number(s.loop_from) + "," + number(s.rate) + "," + number(s.transpose) + "," + number(s.detune)) + "\n";
    }
    return out;
}

std::string filters_to_csv(const std::vector<audio::EchoFilter> &filters) {
    std::string out = "# The filters of the echo, by number: eight values from -128 to 127\n";
    for (const audio::EchoFilter &f : filters)
        for (size_t k = 0; k < f.size(); k++) out += number(f[k]) + (k + 1 < f.size() ? "," : "\n");
    return out;
}

class Reader {
public:
    Reader(const std::string &folder, SoundBook &book, std::vector<std::string> &notes, std::string &why)
        : folder_(folder), book_(book), notes_(notes), why_(why) {}

    bool run() {
        if (!filters() || !groups()) return false;
        for (const SoundBook::Group &g : book_.groups) {
            if (!book_.samples.count(g.samples) && !samples(g.samples)) return false;
            if (!book_.effects.count(g.effects) && !effects(g.effects)) return false;
            for (const std::string &t : g.tunes) if (!book_.tunes.count(t) && !tune(t)) return false;
        }
        return true;
    }

private:
    bool read(const std::string &file) {
        file_ = file;
        return read_file(folder_ + "/" + file, bytes_) || fail("can't be read");
    }
    bool fail(const std::string &what) { why_ = file_ + ": " + what; return false; }
    bool fail_in(const CsvReader &in, const std::string &what) { return fail("line " + number(in.line()) + ": " + what); }

    bool filters() {
        if (!read(kFilters)) return false;
        CsvReader in(bytes_);
        for (std::vector<std::string> cells; in.next(cells);) {
            audio::EchoFilter f;
            if (cells.size() != f.size()) return fail_in(in, "has to have eight values");
            for (size_t k = 0; k < f.size(); k++) {
                long v;
                if (!csv_number(cells[k], v) || v < -128 || v > 127) return fail_in(in, "\"" + cells[k] + "\" is not from -128 to 127");
                f[k] = int8_t(v);
            }
            book_.echo_filters.push_back(f);
        }
        return true;
    }

    bool groups() {
        if (!read(kGroups)) return false;
        CsvReader in(bytes_);
        for (std::vector<std::string> cells; in.next(cells);) {
            if (cells.size() < 3) return fail_in(in, "needs samples, effects and a tune");
            book_.groups.push_back({cells[0], cells[1], std::vector<std::string>(cells.begin() + 2, cells.end())});
        }
        return true;
    }

    bool samples(const std::string &name) {
        if (!read("sound/" + name + ".csv")) return false;
        SampleSet &set = book_.samples[name];
        CsvReader in(bytes_);
        for (std::vector<std::string> cells; in.next(cells);) {
            long n;
            if (!csv_number(cells[0], n) || n != long(set.entries.size())) return fail_in(in, "is to be number " + number(int(set.entries.size())));
            set.entries.emplace_back();
            if (cells.size() == 2 && cells[1] == "-") continue;
            if (!sample(cells, set.entries.back())) return fail_in(in, "is not right");
        }
        for (SampleSet::Entry &e : set.entries) if (!e.file.empty() && !wave(e)) return false;
        return true;
    }

    static bool sample(const std::vector<std::string> &cells, SampleSet::Entry &e) {
        long loop, rate, transpose, detune;
        if (cells.size() != 6 || !csv_number(cells[2], loop) || !csv_number(cells[3], rate) || !csv_number(cells[4], transpose) || !csv_number(cells[5], detune)) return false;
        if (loop < -1 || rate < 0 || rate > 0xFFFF || transpose < 0 || transpose > 0xFF || detune < -128 || detune > 127) return false;
        e.file = cells[1];
        e.sample.loop_from = int(loop);
        e.sample.rate = uint16_t(rate);
        e.sample.transpose = uint8_t(transpose);
        e.sample.detune = int8_t(detune);
        return true;
    }

    bool wave(SampleSet::Entry &e) {
        std::string what;
        Wave w;
        if (!read(e.file)) return false;
        if (!from_wav(bytes_, w, what)) return fail(what);
        if (w.samples.empty() || e.sample.loop_from >= int(w.samples.size())) return fail("is shorter than where it loops");
        e.sample.pcm = std::move(w.samples);
        return true;
    }

    bool effects(const std::string &name) {
        std::string what;
        return read("sound/" + name + ".txt") && (effects_from_text(bytes_, book_.effects[name], what) || fail(what));
    }

    bool tune(const std::string &name) {
        std::string what;
        Song &song = book_.tunes[name];
        if (!read("music/" + name + ".csv")) return false;
        if (!instruments_from_csv(bytes_, song, what)) return fail(what);
        if (!read("music/" + name + ".mid")) return false;
        if (!song_from_midi(bytes_, song, what)) return fail(what);
        if (song.is_to_loop && !song.loops()) notes_.push_back(file_ + " has no loopStart and loopEnd any more: it plays once");
        return true;
    }

    const std::string &folder_;
    SoundBook &book_;
    std::vector<std::string> &notes_;
    std::string &why_, file_;
    Bytes bytes_;
};

audio::Tune tune_of(const Song &s) {
    audio::Tune t;
    t.length_set = s.length_set;
    for (size_t i = 0; i + 4 <= s.instruments.size(); i += 4) {
        const uint8_t *b = &s.instruments[i];
        t.instruments.push_back({b[0], {b[1], b[2]}, uint8_t(b[3] & 0x1F)});
    }
    for (size_t i = 0; i + 4 <= s.drums.size(); i += 4) t.drums.push_back({s.drums[i], s.drums[i + 1], s.drums[i + 2], s.drums[i + 3]});
    t.voices = s.voices;
    t.parts = s.parts;
    return t;
}

}  // namespace

bool sound_files(const SoundBook &book, Files &out) {
    out[kGroups] = bytes_of(groups_to_csv(book));
    out[kFilters] = bytes_of(filters_to_csv(book.echo_filters));
    for (const auto &[name, set] : book.samples) {
        out["sound/" + name + ".csv"] = bytes_of(samples_to_csv(set));
        for (const SampleSet::Entry &e : set.entries) if (!e.file.empty()) out[e.file] = to_wav({32000, e.sample.pcm});
    }
    for (const auto &[name, effects] : book.effects) out["sound/" + name + ".txt"] = bytes_of(effects_to_text(effects, name == "effects"));
    for (const auto &[name, song] : book.tunes) {
        out["music/" + name + ".csv"] = bytes_of(instruments_to_csv(song));
        if (!song_to_midi(song, out["music/" + name + ".mid"])) return false;
    }
    return true;
}

bool read_sound_files(const std::string &folder, SoundBook &out, std::vector<std::string> &notes, std::string &why) {
    out = SoundBook();
    return Reader(folder, out, notes, why).run();
}

void fill_library(const SoundBook &book, audio::Library &out) {
    out.echo_filters = book.echo_filters;
    out.sets.clear();
    for (const SoundBook::Group &g : book.groups) {
        audio::SoundSet set;
        for (const SampleSet::Entry &e : book.samples.at(g.samples).entries) set.samples.push_back(e.sample);
        set.effects = book.effects.at(g.effects);
        for (const std::string &tune : g.tunes) set.tunes.push_back(tune_of(book.tunes.at(tune)));
        out.sets.push_back(std::move(set));
    }
}

}  // namespace assets
