// Edits asset files the way a person would and looks at what the game would load:
// assets_test FOLDER [pictures|sounds|move], a folder just extracted (it is changed and put back). The two halves can run
// at once, on a folder each. With `move` the folder stays changed: tunes that need more room than they had.
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <set>
#include <sstream>

#include "catalogue.hpp"
#include "midi.hpp"
#include "pack.hpp"
#include "samples.hpp"
#include "song.hpp"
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

// All a tune does, voice by voice, as numbers: silences next to each other are one, and how it is written does not count.
std::vector<int> played(const Song &song) {
    constexpr int kVoice = -1000, kCommand = 10000, kMark = 20000;
    std::vector<int> out;
    for (int voice = 0; voice < kVoices; voice++) {
        Steps steps;
        if (!play_voice(song, voice, steps)) return {};
        out.push_back(kVoice - voice);
        int silence = 0;
        const Step *last = nullptr;                // the note before, if this one goes on from it
        for (const Step &s : steps) {
            if (s.kind == Step::Rest) { silence += s.length; last = nullptr; continue; }
            const bool loop = s.kind == Step::LoopPoint || s.kind == Step::LoopBack;
            if (s.kind != Step::Note && s.kind != Step::Command && !loop) continue;
            if (silence) out.push_back(-silence);
            silence = 0;
            if (s.kind == Step::Note) {
                if (last && last->tied && last->pitch == s.pitch && last->drum == s.drum) out[out.size() - 2] += s.length, out.back() = s.tied;
                else out.insert(out.end(), {s.pitch, s.drum, s.length, s.tied});
                last = &s;
                continue;
            }
            last = nullptr;
            if (loop) out.push_back(kMark + s.kind);
            else out.insert(out.end(), {kCommand + s.op.code, s.op.args[0], s.op.args[1], s.op.args[2]});
        }
        if (silence) out.push_back(-silence);
    }
    return out;
}

std::vector<int> played(const Image &image, const Entry &song) {
    const size_t at = place_of(image, song.at) - kRomBase + 4;
    std::vector<Song> songs;
    if (!read_song_pack(Bytes(image.data.begin() + ptrdiff_t(at), image.data.begin() + ptrdiff_t(at + word_at(image.data, at - 4))), songs)) return {};
    return played(songs[song.args[0]]);
}

// ---- made up tunes ----

MidiEvent event(uint32_t tick, MidiEvent::Kind kind, uint8_t channel, int a, int b) {
    MidiEvent e;
    e.tick = tick, e.kind = kind, e.channel = channel, e.a = a, e.b = b;
    return e;
}
MidiEvent marker(uint32_t tick, const char *text) {
    MidiEvent e = event(tick, MidiEvent::Meta, 0, MidiEvent::Marker, 0);
    e.text = text;
    return e;
}
void add_note(MidiTrack &t, uint8_t channel, int key, uint32_t from, uint32_t to) {
    t.events.push_back(event(from, MidiEvent::NoteOn, channel, key, 100));
    t.events.push_back(event(to, MidiEvent::NoteOff, channel, key, 0));
}
void sort_events(MidiTrack &t) {
    std::stable_sort(t.events.begin(), t.events.end(), [](const MidiEvent &a, const MidiEvent &b) { return a.tick < b.tick; });
}

constexpr uint32_t kQuarter = 480, kLoopFrom = kQuarter, kLoopTo = 4 * kQuarter;

// A track for what belongs to all, and two voices of four quarters; the loop is in the voices or in the first track.
MidiFile small_tune(bool loop_in_voices, bool loop_in_first) {
    MidiFile f;
    f.tracks.resize(3);
    for (size_t t = 0; t < f.tracks.size(); t++) {
        MidiTrack &track = f.tracks[t];
        const uint8_t channel = uint8_t(t ? t - 1 : 0);
        track.end = kLoopTo;
        if (!t) track.events.push_back(event(0, MidiEvent::Meta, 0, MidiEvent::Tempo, 500000));
        else track.events.push_back(event(0, MidiEvent::Program, channel, 0, 0));
        const bool loop = t ? loop_in_voices : loop_in_first;
        if (loop) track.events.push_back(marker(kLoopFrom, "loopStart"));
        for (uint32_t n = 0; t && n < 4; n++) add_note(track, channel, 60 + int(3 * t + n), n * kQuarter, n * kQuarter + 240);
        if (loop) track.events.push_back(marker(kLoopTo, "loopEnd"));
        sort_events(track);
    }
    return f;
}

// The same with all channels in one track.
Bytes as_format_0(const MidiFile &f) {
    constexpr size_t kFormat = 9;
    MidiFile one;
    one.division = f.division;
    one.tracks.resize(1);
    for (const MidiTrack &t : f.tracks) {
        one.tracks[0].events.insert(one.tracks[0].events.end(), t.events.begin(), t.events.end());
        one.tracks[0].end = std::max(one.tracks[0].end, t.end);
    }
    sort_events(one.tracks[0]);
    Bytes out = to_midi(one);
    out[kFormat] = 0;
    return out;
}

// What a program that keeps no marks would write.
MidiFile without_marks(MidiFile midi) {
    for (MidiTrack &t : midi.tracks)
        t.events.erase(std::remove_if(t.events.begin(), t.events.end(), [](const MidiEvent &v) {
            return v.kind == MidiEvent::Meta && v.a != MidiEvent::Tempo && v.a != MidiEvent::TrackName && v.text != "loopStart" && v.text != "loopEnd";
        }), t.events.end());
    return midi;
}

bool only_edit(const Image &image, const std::string &file) { return image.edited.size() == 1 && image.edited[0] == file; }

class Tester {
public:
    explicit Tester(const std::string &folder) : folder_(folder), index_(read_index(folder)) {}

    bool run(const std::string &part) {
        std::string why;
        if (!load(folder_, before_, why)) { std::printf("%s\n", why.c_str()); return false; }
        check(before_.edited.empty() && before_.moved.empty(), "a fresh folder has no edits");
        if (part != "sounds") {
            paint();
            maps();
            colours();
            tables();
            credits();
            mistakes();
            spreadsheets();
        }
        if (part != "pictures") {
            sounds();
            music();
            other_programs();
            bad_tunes();
            effects();
            bad_effects();
        }
        return true;
    }

    // Leaves the tunes without their marks where they still fit: they need more room, so the packs move.
    bool move_tunes() {
        std::set<std::string> done;
        Image image;
        for (const Entry &e : index_) {
            if (e.kind != "song" || !done.insert(e.file).second) continue;
            Bytes was;
            MidiFile midi;
            std::string why;
            if (!read_file(folder_ + "/" + e.file, was) || !from_midi(was, midi, why) || !write_file(folder_ + "/" + e.file, to_midi(without_marks(midi)))) return false;
            if (!load(folder_, image, why) && !write_file(folder_ + "/" + e.file, was)) return false;
        }
        std::string why;
        if (!load(folder_, image, why)) return false;
        std::printf("%zu tunes edited, %zu packs moved\n", image.edited.size(), image.moved.size());
        return !image.moved.empty();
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

    // The hit points of an enemy.
    void tables() {
        constexpr uint32_t kHitPoints = 3;
        for (const Entry &e : index_) {
            Bytes file;
            if (e.kind != "listing" || !read_file(folder_ + "/" + e.file, file)) continue;
            std::string text(file.begin(), file.end()), why;
            const size_t row = text.find("\nenemy,");
            if (row == std::string::npos) continue;
            const uint32_t at = uint32_t(std::strtoul(text.c_str() + row + 7, nullptr, 16));
            size_t cell = row + 7;
            for (uint32_t i = 0; i <= kHitPoints; i++) cell = text.find(',', cell) + 1;
            text.replace(cell, text.find(',', cell) - cell, "9");
            Image image;
            const bool ok = with(e.file, Bytes(text.begin(), text.end()), image, why) && only_edit(image, e.file);
            int changed = 0;
            for (uint32_t i = 0; i < kRomSize; i++) changed += image.data[i] != before_.data[i];
            check(ok && changed == 1 && image.data[at - kRomBase + kHitPoints] == 9, "an enemy's hit points (" + e.file + ") " + why);

            text.insert(row + 1, "enemy,");                        // (the row's address is no longer where it should be)
            const bool refused = !with(e.file, Bytes(text.begin(), text.end()), image, why) && why.find("line ") != std::string::npos;
            check(refused, "a shifted row is refused: " + why);
            return;
        }
        check(false, "there are enemies");
    }

    void credits() {
        for (const Entry &e : index_) {
            if (e.kind != "text") continue;
            Image image;
            std::string why;
            const auto text = [](const std::string &s) { return Bytes(s.begin(), s.end()); };
            const bool ok = with(e.file, text("NOBODY\n"), image, why);
            const auto from = image.data.begin() + (e.at - kRomBase);
            check(ok && std::string(from, from + 7) == "NOBODY\n" && from[7] == 0xFF, "other credits " + why);
            const bool refused = !with(e.file, text(std::string(e.size, 'A')), image, why);
            check(refused, "too long credits are refused: " + why);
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

    // Every tune: a note higher, then the file as a program that keeps no marks would write it, then far too long.
    void music() {
        int tunes = 0, wrong = 0, plain = 0, too_long = 0;
        std::set<std::string> done;
        for (const Entry &e : index_) {
            if (e.kind != "song" || !done.insert(e.file).second) continue;
            Bytes file;
            MidiFile midi;
            std::string why;
            if (!read_file(folder_ + "/" + e.file, file) || !from_midi(file, midi, why)) { wrong++; continue; }
            const std::vector<int> was = played(before_, e);
            tunes++;

            MidiFile higher = midi;
            const int key = raise_a_note(higher);
            Image image;
            std::vector<int> wanted = was;
            const bool ok = with(e.file, to_midi(higher), image, why) && only_edit(image, e.file);
            const std::vector<int> got = ok ? played(image, e) : std::vector<int>();
            for (const Entry &other : index_)              // (some tunes are in several packs)
                if (ok && other.kind == "song" && other.file == e.file && played(image, other) != got && !wrong++) std::printf("     %s: not the same in every pack\n", e.file.c_str());
            int changed = 0;
            for (size_t i = 0; i < got.size() && got.size() == was.size(); i++) changed += got[i] != was[i] && was[i] == key && got[i] == key + 1;
            for (size_t i = 0; i < got.size() && got.size() == was.size(); i++) if (got[i] != was[i]) changed--;
            if (!ok || got.size() != was.size() || changed != 0 || got == was) {
                if (!wrong++) std::printf("     %s: a note higher: %s\n", e.file.c_str(), why.c_str());
            }

            const MidiFile bare = without_marks(midi);
            why.clear();
            if (with(e.file, to_midi(bare), image, why)) {
                plain++;
                if (played(image, e) != was && !wrong++) std::printf("     %s: without its marks it is another tune\n", e.file.c_str());
            } else if (why.find("memory") == std::string::npos && !wrong++) {
                std::printf("     %s without its marks: %s\n", e.file.c_str(), why.c_str());
            }

            MidiFile endless = midi;
            for (MidiTrack &t : endless.tracks) scramble(t);
            why.clear();
            if (!with(e.file, to_midi(endless), image, why) && why.find("memory") != std::string::npos) too_long++;
            else if (!wrong++) std::printf("     %s: far too long: %s\n", e.file.c_str(), why.c_str());
        }
        check(tunes && !wrong && plain > tunes / 2 && too_long == tunes, std::to_string(tunes) + " tunes with a note changed; " + std::to_string(plain) + " fit without their marks; " +
                                   std::to_string(too_long) + " far too long ones are refused");
    }

    // The first tune that loops.
    const Entry *looping_tune() const {
        for (const Entry &e : index_) if (e.kind == "song" && e.args[2]) return &e;
        return nullptr;
    }

    // The same small tune, the ways music programs write it.
    void other_programs() {
        const Entry *const e = looping_tune();
        Image image;
        std::string why;
        if (!e || !with(e->file, to_midi(small_tune(true, false)), image, why)) { check(false, "a small tune loads: " + why); return; }
        check(image.notes.empty(), "a tune that loops as before needs no note");
        const std::vector<int> wanted = played(image, *e);
        const auto same = [&](const Bytes &file, const std::string &what) {
            const bool ok = with(e->file, file, image, why = "");
            check(ok && played(image, *e) == wanted, what + " is the same tune " + why);
        };
        same(to_midi(small_tune(false, true)), "one with the loop's markers in the first track");
        same(as_format_0(small_tune(false, true)), "one with all channels in one track");
        MidiFile high = small_tune(true, false);
        for (size_t t = 1; t < high.tracks.size(); t++) for (MidiEvent &v : high.tracks[t].events) if (v.kind != MidiEvent::Meta) v.channel = uint8_t(v.channel + 11);
        same(to_midi(high), "one on the channels from 12 on");
        const bool ok = with(e->file, to_midi(small_tune(false, false)), image, why = "");
        check(ok && image.notes.size() == 1, "one that no longer loops gets a note: " + (image.notes.empty() ? why : image.notes[0]));

        // One of a command's two numbers on its own.
        constexpr int kVibratoSpeed = 14;
        MidiFile half = small_tune(true, false);
        half.tracks[1].events.insert(half.tracks[1].events.begin(), event(0, MidiEvent::Control, 0, kVibratoSpeed, 5));
        const bool loads = with(e->file, to_midi(half), image, why = "");
        const std::vector<int> got = played(image, *e);
        check(loads && std::count(got.begin(), got.end(), 10000 + int(Do::Vibrato)) == 1, "a controller on its own does something " + why);
    }

    void bad_tunes() {
        const Entry *const e = looping_tune();
        const auto refused = [&](const std::function<void(MidiFile &)> &change, const std::string &what, const std::string &reason) {
            MidiFile f = small_tune(true, false);
            change(f);
            for (MidiTrack &t : f.tracks) sort_events(t);
            Image image;
            std::string why;
            const bool ok = !e || with(e->file, to_midi(f), image, why);
            check(!ok && why.find(reason) != std::string::npos, what + " is refused: " + why);
        };
        refused([](MidiFile &f) { add_note(f.tracks[1], 0, 72, 0, 240); }, "a chord", "two notes at once");
        refused([](MidiFile &f) { add_note(f.tracks[1], 0, 72, 100, 200); }, "a note under a longer one", "two notes at once");
        refused([](MidiFile &f) { f.tracks[1].events[0].a = 120; }, "an instrument that is not there", "instrument 120");
        refused([](MidiFile &f) { add_note(f.tracks[1], 9, 127, 300, 400); }, "a drum that is not there", "drum 91");
        refused([](MidiFile &f) { f.tracks[1].end = 0x0FFFFFFF; }, "an endless rest", "too long");
        refused([](MidiFile &f) { for (int n = 0; n < 8; n++) f.tracks.push_back(f.tracks[1]); }, "a tune with ten voices", "more than 8 tracks");
    }

    void bad_effects() {
        for (const Entry &e : index_) {
            if (e.kind != "effects") continue;
            Bytes file;
            read_file(folder_ + "/" + e.file, file);
            const std::string text(file.begin(), file.end());
            const auto refused = [&](const std::string &changed, const std::string &what) {
                Image image;
                std::string why;
                const bool ok = with(e.file, Bytes(changed.begin(), changed.end()), image, why);
                check(!ok && why.find(e.file) != std::string::npos, what + " are refused: " + why);
            };
            refused("", "no effects");
            refused(text.substr(0, text.rfind("\neffect ")), "too few effects");
            const size_t use = text.find(" instrument ", text.find("voice"));
            refused(std::string(text).insert(use + 12, "9"), "effects with an instrument that is not there");
        }
    }

    // What a spreadsheet does to a table when it saves it.
    void spreadsheets() {
        for (const Entry &e : index_) {
            Bytes file;
            if (e.kind != "listing" || !read_file(folder_ + "/" + e.file, file)) continue;
            std::string text(file.begin(), file.end());
            std::replace(text.begin(), text.end(), ',', ';');
            for (size_t at = 0; (at = text.find('\n', at)) != std::string::npos; at += 5) text.replace(at, 1, ";;;\r\n");
            text = "\xEF\xBB\xBF" + text;
            Image image;
            std::string why;
            const bool ok = with(e.file, Bytes(text.begin(), text.end()), image, why);
            check(ok && image.data == before_.data, "a table with a mark in front, semicolons and empty cells (" + e.file + ") " + why);
            return;
        }
    }

    // The first note of the first voice that has one; the key it had.
    static int raise_a_note(MidiFile &midi) {
        for (MidiTrack &t : midi.tracks) {
            for (size_t i = 0; i < t.events.size(); i++) {
                if (t.events[i].kind != MidiEvent::NoteOn || t.events[i].channel == 9) continue;
                const int key = t.events[i].a;
                t.events[i].a++;
                for (size_t k = i + 1; k < t.events.size(); k++)
                    if (t.events[k].kind == MidiEvent::NoteOff && t.events[k].a == key) { t.events[k].a++; break; }
                return key;
            }
        }
        return -1;
    }

    // Four thousand notes behind what the track has, no two bars alike.
    static void scramble(MidiTrack &t) {
        bool has_notes = false;
        for (const MidiEvent &e : t.events) has_notes |= e.kind == MidiEvent::NoteOn;
        if (!has_notes) return;
        uint8_t channel = 0;
        for (const MidiEvent &e : t.events) if (e.kind == MidiEvent::NoteOn && e.channel != 9) channel = e.channel;
        t.events.erase(std::remove_if(t.events.begin(), t.events.end(), [](const MidiEvent &e) { return e.kind == MidiEvent::Meta && e.a == MidiEvent::Marker; }), t.events.end());
        unsigned random = 1;
        for (int i = 0; i < 4000; i++, t.end += 120) {
            random = random * 1103515245u + 12345u;
            MidiEvent on;
            on.tick = t.end;
            on.kind = MidiEvent::NoteOn;
            on.channel = channel;
            on.a = 48 + int(random >> 16) % 24;
            on.b = 100;
            MidiEvent off = on;
            off.tick += 120;
            off.kind = MidiEvent::NoteOff;
            t.events.push_back(on);
            t.events.push_back(off);
        }
    }

    // The priority of the first effect, in the text and in what the chip gets.
    void effects() {
        for (const Entry &e : index_) {
            if (e.kind != "effects") continue;
            Bytes file;
            read_file(folder_ + "/" + e.file, file);
            std::string text(file.begin(), file.end()), why;
            const std::string head = "effect 1 priority ";
            const size_t at = text.find(head);
            if (at == std::string::npos) { check(false, e.file + " has no " + head); return; }
            const size_t from = at + head.size(), to = text.find_first_not_of("0123456789", from);
            text.replace(from, to - from, "77");
            Image image;
            const bool ok = with(e.file, Bytes(text.begin(), text.end()), image, why) && only_edit(image, e.file);
            int changed = 0;
            for (uint32_t i = 0; i < e.size; i++) changed += image.data[e.at - kRomBase + i] != before_.data[e.at - kRomBase + i];
            check(ok && changed == 1, "an effect's priority (" + e.file + ") " + why);
        }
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
        refused("song", "RIFF", "a tune that is no MIDI file is refused");
        refused("instruments", "piano,1", "an instrument table with something else in it is refused");
        refused("effects", "effect 0 bang", "an effect with an unknown word is refused");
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
    const std::string part = argc == 3 ? argv[2] : "";
    if (argc < 2 || argc > 3 || (!part.empty() && part != "pictures" && part != "sounds" && part != "move")) {
        std::fprintf(stderr, "usage: assets_test FOLDER [pictures|sounds|move]\n");
        return 2;
    }
    if (part == "move") return Tester(argv[1]).move_tunes() ? 0 : 1;
    if (!Tester(argv[1]).run(part)) return 1;
    std::printf("%s\n", failures ? "ASSETS: FAILED" : "ASSETS: all as it should be");
    return failures != 0;
}
