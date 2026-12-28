// Edits asset files the way a person would and looks at what the game would load:
// assets_test FOLDER [pictures|sounds|grow], a folder just extracted (it is changed and put back). The two halves can run
// at once, on a folder each. With `grow` it stays changed: every table has a row more, so all data is somewhere else, and
// the game has to play as before.
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <sstream>

#include "catalogue.hpp"
#include "midi.hpp"
#include "pack.hpp"
#include "samples.hpp"
#include "sound_book.hpp"
#include "tiles.hpp"

using namespace assets;

namespace {

int failures;

void check(bool ok, const std::string &what) {
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str());
    failures += !ok;
}

struct Entry { std::string kind, file; std::vector<uint32_t> args; };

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
        l >> e.kind >> e.file;
        for (uint32_t v; l >> v;) e.args.push_back(v);
        Kind kind;
        if (kind_from(e.kind, kind)) all.push_back(e);
    }
    return all;
}

// What the game has of a file.
Bytes bytes_of(const Image &image, const std::string &file) {
    for (const Placed &p : image.files) {
        const auto from = image.data.begin() + (p.at - Layout::kBase);
        if (p.file == file) return Bytes(from, from + p.size);
    }
    return {};
}

// A block's tiles as the game unpacks them.
Bytes tiles_of(const Image &image, const Entry &e) {
    const Bytes b = bytes_of(image, e.file);
    size_t at = e.args[0];
    return unpack_rows(b, at, word_at(b, 0), e.args[1]);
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

class Tester {
public:
    explicit Tester(const std::string &folder) : folder_(folder), index_(read_index(folder)) {}

    bool run(const std::string &part) {
        std::string why;
        if (!load(folder_, before_, why)) { std::printf("%s\n", why.c_str()); return false; }
        std::vector<std::string> notes;
        if (!read_sound_files(folder_, book_, notes, why)) { std::printf("%s\n", why.c_str()); return false; }
        check(notes.empty(), "nothing is odd about the sounds");
        if (part != "sounds") {
            addresses();
            paint();
            maps();
            colours();
            tables();
            labels();
            growing();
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
            sound_mistakes();
        }
        return true;
    }

    // Puts a row at the top of every table; what they were.
    std::vector<std::pair<std::string, std::string>> grow() const {
        std::vector<std::pair<std::string, std::string>> was;
        for (const Entry &e : index_) {
            if (e.kind != "listing") continue;
            const std::string text = text_in(e.file);
            was.emplace_back(e.file, text);
            write_file(folder_ + "/" + e.file, "bytes,,1,2,3,4,5,6\n" + text);
        }
        return was;
    }

private:
    // Loads with `file` changed, then puts it back.
    bool with(const std::string &file, const Bytes &changed, Image &image, std::string &why) {
        Bytes was;
        if (!read_file(folder_ + "/" + file, was) || !write_file(folder_ + "/" + file, changed)) { why = "can't write"; return false; }
        const bool ok = load(folder_, image, why);
        return write_file(folder_ + "/" + file, was) && ok;
    }

    bool with(const std::string &file, const Bytes &changed, SoundBook &book, std::string &why) {
        Bytes was;
        notes_.clear();
        if (!read_file(folder_ + "/" + file, was) || !write_file(folder_ + "/" + file, changed)) { why = "can't write"; return false; }
        const bool ok = read_sound_files(folder_, book, notes_, why);
        return write_file(folder_ + "/" + file, was) && ok;
    }

    // Nothing but `file` has changed (tables have: they say where things are).
    bool rest_is_same(const Image &image, const std::string &file) const {
        for (const Entry &e : index_) if (e.file != file && e.kind != "listing" && bytes_of(image, e.file) != bytes_of(before_, e.file)) return false;
        return true;
    }

    // A number that is a place in the ROM: a table that something needs was left out.
    void addresses() {
        std::string found;
        for (const Entry &e : index_) {
            if (e.kind != "listing") continue;
            const std::string text = text_in(e.file);
            for (size_t at = text.find(",0x"); at != std::string::npos; at = text.find(",0x", at + 1)) {
                const std::string number = text.substr(at + 1, text.find_first_of(",\n", at + 1) - at - 1);
                const unsigned long value = std::stoul(number, nullptr, 16);
                if (value >= kRomBase && value < kRomBase + kRomSize) found += " " + number + " in " + e.file;
            }
        }
        check(found.empty(), "no table has an address of the ROM" + found);
    }

    // Every packed block in turn: all its even tiles are painted, so it needs the most room it can.
    void paint() {
        int blocks = 0, wrong = 0;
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
            blocks++;
            if (with(e.file, to_png(p), image, why) && tiles_of(image, e) == wanted && rest_is_same(image, e.file)) continue;
            if (!wrong++) std::printf("     %s %s\n", e.file.c_str(), why.c_str());
        }
        check(blocks && !wrong, std::to_string(blocks) + " painted tile blocks load as painted");
    }

    void maps() {
        for (const Entry &e : index_) {
            if (e.kind != "map_runs" || e.args[0] != 64 || e.args[1] != 64) continue;
            std::string csv, why;
            for (int i = 0; i < 64 * 64; i++) csv += std::to_string(i * 7 % 50) + (i % 64 == 63 ? "\n" : ",");
            Image image;
            bool same = with(e.file, Bytes(csv.begin(), csv.end()), image, why) && rest_is_same(image, e.file);
            const Bytes runs = bytes_of(image, e.file);
            for (size_t i = 0; same && i < 64 * 64; i++) same = word_at(runs, 2 + 2 * i) == i * 7 % 50;
            check(same, "a map with no two pieces alike side by side (" + e.file + ") " + why);
            return;
        }
        check(false, "there are maps");
    }

    void colours() {
        for (const Entry &e : index_) {
            if (e.kind != "colours") continue;
            std::string pal = "JASC-PAL\n0100\n" + std::to_string(e.args[0]) + "\n", why;
            for (uint32_t i = 0; i < e.args[0]; i++) pal += "255 128 8\n";
            Image image;
            const bool ok = with(e.file, Bytes(pal.begin(), pal.end()), image, why);
            check(ok && word_at(bytes_of(image, e.file), 0) == (31 | 16 << 5 | 1 << 10), "new colours (" + e.file + ")");
            return;
        }
    }

    // An enemy's hit points, another enemy in a stage, one there is none of, and a boss's speed.
    void tables() {
        constexpr int kHitPoints = 3;
        const std::string file = "tables/enemies.csv";
        std::string text = text_in(file), why;
        size_t cell = text.find(',', text.find("\nenemy,") + 7) + 1;
        for (int i = 0; i < kHitPoints; i++) cell = text.find(',', cell) + 1;
        const std::string was = text.substr(cell, text.find(',', cell) - cell);
        text.replace(cell, was.size(), was == "9" ? "8" : "9");
        Image image;
        const bool ok = with(file, Bytes(text.begin(), text.end()), image, why);
        int changed = 0;
        for (size_t i = 0; ok && i < before_.data.size(); i++) changed += image.data[i] != before_.data[i];
        check(ok && image.data.size() == before_.data.size() && changed == 1, "an enemy's hit points " + why);

        const auto with_kind = [&](const std::string &kind) {
            std::string stage = text_in("tables/stage_objects_and_windows.csv");
            const size_t end = stage.find('\n', stage.find("\nobject,") + 1), from = stage.rfind(',', end) + 1;
            stage.replace(from, end - from, kind);
            Image other;
            return with("tables/stage_objects_and_windows.csv", Bytes(stage.begin(), stage.end()), other, why);
        };
        check(with_kind("dasher"), "another enemy in a stage");
        const bool dragon = with_kind("dragon");
        check(!dragon, "an enemy there is none of is refused: " + why);

        const auto with_speed = [&](const std::string &speed) {
            std::string robot = text_in("tables/boss_robot.csv");
            const size_t end = robot.find('\n', robot.find("\nspeed,") + 1), from = robot.rfind(',', end) + 1;
            robot.replace(from, end - from, speed);
            Image other;
            return with("tables/boss_robot.csv", Bytes(robot.begin(), robot.end()), other, why);
        };
        check(with_speed("-1.5"), "a faster boss");
        const bool too_fast = with_speed("200");
        check(!too_fast, "a boss that is too fast is refused: " + why);

        // With another first value in the first row of a kind.
        const auto with_value = [&](const std::string &name, const std::string &kind, const std::string &value) {
            std::string table = text_in(name);
            const size_t from = table.find(',', table.find("\n" + kind + ",") + kind.size() + 2) + 1;
            table.replace(from, table.find_first_of(",\n", from) - from, value);
            Image other;
            return with(name, Bytes(table.begin(), table.end()), other, why);
        };
        check(with_value("tables/stage_item_lists.csv", "items", "heart"), "another item in a stage");
        const bool cake = with_value("tables/stage_item_lists.csv", "items", "cake");
        check(!cake, "an item there is none of is refused: " + why);
        check(with_value("tables/password_stages.csv", "stages", "3-4"), "a password that leads to another stage");
        const bool world_9 = with_value("tables/password_stages.csv", "stages", "9-1");
        check(!world_9, "a stage there is none of is refused: " + why);
        players(with_value);
    }

    // The players' and bombs' rows: another value is read, one that makes no sense is not.
    template <class WithValue>
    void players(const WithValue &with_value) {
        constexpr struct { const char *file, *kind, *good, *bad; } kCases[] = {
            {"player_speeds_and_flights", "player_speed", "1.75", "-1"},
            {"player_items_and_poses", "things", "kick", "hat"},
            {"player_items_and_poses", "diseases", "slow", "flu"},
            {"player_items_and_poses", "presses", "hold 12", "press 12"},
            {"arena_teleport_cells", "cells", "c5r7", "c64r0"},
            {"arena_pushes_and_pipe_directions", "ways", "up", "north"},
            {"computer_player", "pads", "left", "2"},
        };
        for (const auto &c : kCases) {
            const std::string file = std::string("tables/") + c.file + ".csv";
            check(with_value(file, c.kind, c.good), std::string(c.good) + " in a row of " + c.kind);
            const bool taken = with_value(file, c.kind, c.bad);
            check(!taken, std::string(c.bad) + " in a row of " + c.kind + " is refused");
        }
    }

    std::string text_in(const std::string &file) const {
        Bytes b;
        read_file(folder_ + "/" + file, b);
        return std::string(b.begin(), b.end());
    }

    // Labels that are gone, there twice, or not what they are used for.
    void labels() {
        const std::string file = "tables/maps_1.csv", text = text_in(file);
        const size_t row = text.find("\nmap,") + 5, end = text.find('\n', row);
        const auto refused = [&](const std::string &changed, const std::string &what, const std::string &reason) {
            Image image;
            std::string why;
            const bool ok = with(file, Bytes(changed.begin(), changed.end()), image, why);
            check(!ok && why.find(reason) != std::string::npos, what + " is refused: " + why);
        };
        const std::string label = text.substr(row, text.find(',', row) - row);
        refused(std::string(text).insert(row, "x"), "a label something refers to, with another name,", "there is no \"" + label + "\"");
        refused(text + "map," + label + ",0,0,0\n", "a label that is there twice", "somewhere else too");
        refused(std::string(text).replace(row, end - row, label + ",0,nothing,0"), "a reference to nothing", "line ");
        refused(std::string(text).replace(row, end - row, label + ",0,colours/text,0"), "a near reference to another group", "another group");
        refused(std::string(text).replace(row, end - row, label + ",0,0"), "a row with too few values", "line ");
    }

    // A row more at the top of every table that nothing refers to by its start: all that comes after it moves, and is found.
    void growing() {
        const std::vector<std::pair<std::string, std::string>> was = grow();
        Image image;
        std::string why;
        const bool ok = load(folder_, image, why);
        for (const auto &[file, text] : was) write_file(folder_ + "/" + file, text);
        bool same = ok && rest_is_same(image, "");
        size_t moved = 0;
        for (size_t i = 0; same && i < image.places.size(); i++) {
            const uint32_t now = image.places[i], then = before_.places[i];
            moved += now != then;
            same = file_at(image, now) == file_at(before_, then);
        }
        check(same && moved, std::to_string(moved) + " of the game's names moved when all tables got a row more " + why);
    }

    static std::string file_at(const Image &image, uint32_t at) {
        for (const Placed &p : image.files) if (at >= p.at && at < p.at + p.size) return p.file;
        return "";
    }

    void credits() {
        Image image;
        std::string why;
        const auto text = [](const std::string &s) { return Bytes(s.begin(), s.end()); };
        const std::string file = "credits.txt", many(2000, 'A');
        const Bytes other = with(file, text("NOBODY\n"), image, why) ? bytes_of(image, file) : Bytes();
        check(std::string(other.begin(), other.end()) == "NOBODY\n\xFF", "other credits " + why);
        check(with(file, text(many), image, why) && bytes_of(image, file).size() == many.size() + 1, "longer credits " + why);
    }

    // Each sample at half volume, and twice as long.
    void sounds() {
        int samples = 0, wrong = 0;
        std::string last;
        for (const auto &[name, set] : book_.samples) {
            for (size_t n = 0; n < set.entries.size(); n++) {
                const SampleSet::Entry &e = set.entries[n];
                if (e.file.empty()) continue;
                Wave w;
                w.samples = e.sample.pcm;
                for (int16_t &s : w.samples) s = int16_t(s / 2);
                w.samples.resize(2 * w.samples.size());
                SoundBook book;
                std::string why;
                const bool ok = with(e.file, to_wav(w), book, why) && book.samples[name].entries[n].sample.pcm == w.samples;
                if (!ok && !wrong++) std::printf("     %s %s\n", e.file.c_str(), why.c_str());
                samples++;
            }
        }
        check(samples && !wrong, std::to_string(samples) + " samples at half volume and twice as long");
    }

    static std::string midi_of(const std::string &tune) { return "music/" + tune + ".mid"; }

    // Every tune: a note higher, then the file as a program that keeps no marks would write it, then very long.
    void music() {
        int tunes = 0, wrong = 0;
        const auto bad = [&](const std::string &tune, const std::string &what) { if (!wrong++) std::printf("     %s: %s\n", tune.c_str(), what.c_str()); };
        for (const auto &[tune, song] : book_.tunes) {
            Bytes file;
            MidiFile midi;
            SoundBook book;
            std::string why;
            tunes++;
            if (!read_file(folder_ + "/" + midi_of(tune), file) || !from_midi(file, midi, why)) { bad(tune, why); continue; }
            const std::vector<int> was = played(song);

            MidiFile higher = midi;
            const int key = raise_a_note(higher);
            const bool ok = with(midi_of(tune), to_midi(higher), book, why);
            const std::vector<int> got = ok ? played(book.tunes[tune]) : std::vector<int>();
            int raised = 0, others = 0;
            for (size_t i = 0; i < got.size() && got.size() == was.size(); i++) if (got[i] != was[i]) (was[i] == key && got[i] == key + 1 ? raised : others)++;
            if (got.size() != was.size() || !raised || others) bad(tune, "a note higher: " + why);

            why.clear();
            if (!with(midi_of(tune), to_midi(without_marks(midi)), book, why) || played(book.tunes[tune]) != was) bad(tune, "without its marks it is another tune " + why);

            MidiFile endless = midi;
            for (MidiTrack &t : endless.tracks) scramble(t);
            why.clear();
            if (!with(midi_of(tune), to_midi(endless), book, why) || played(book.tunes[tune]).size() < was.size() + kManyNotes) bad(tune, "very long: " + why);
        }
        check(tunes && !wrong, std::to_string(tunes) + " tunes with a note changed, without their marks, and very long");
    }

    // The first tune that loops.
    std::string looping_tune() const {
        for (const auto &t : book_.tunes) if (t.second.is_to_loop) return t.first;
        return "";
    }

    // The same small tune, the ways music programs write it.
    void other_programs() {
        const std::string tune = looping_tune();
        SoundBook book;
        std::string why;
        if (tune.empty() || !with(midi_of(tune), to_midi(small_tune(true, false)), book, why)) { check(false, "a small tune loads: " + why); return; }
        check(notes_.empty(), "a tune that loops as before needs no note");
        const std::vector<int> wanted = played(book.tunes[tune]);
        const auto same = [&](const Bytes &file, const std::string &what) {
            const bool ok = with(midi_of(tune), file, book, why = "");
            check(ok && played(book.tunes[tune]) == wanted, what + " is the same tune " + why);
        };
        same(to_midi(small_tune(false, true)), "one with the loop's markers in the first track");
        same(as_format_0(small_tune(false, true)), "one with all channels in one track");
        MidiFile high = small_tune(true, false);
        for (size_t t = 1; t < high.tracks.size(); t++) for (MidiEvent &v : high.tracks[t].events) if (v.kind != MidiEvent::Meta) v.channel = uint8_t(v.channel + 11);
        same(to_midi(high), "one on the channels from 12 on");
        const bool ok = with(midi_of(tune), to_midi(small_tune(false, false)), book, why = "");
        check(ok && notes_.size() == 1, "one that no longer loops gets a note: " + (notes_.empty() ? why : notes_[0]));

        // One of a command's two numbers on its own.
        constexpr int kVibratoSpeed = 14;
        MidiFile half = small_tune(true, false);
        half.tracks[1].events.insert(half.tracks[1].events.begin(), event(0, MidiEvent::Control, 0, kVibratoSpeed, 5));
        const bool loads = with(midi_of(tune), to_midi(half), book, why = "");
        const std::vector<int> got = played(book.tunes[tune]);
        check(loads && std::count(got.begin(), got.end(), 10000 + int(Do::Vibrato)) == 1, "a controller on its own does something " + why);
    }

    void bad_tunes() {
        const std::string tune = looping_tune();
        const auto refused = [&](const std::function<void(MidiFile &)> &change, const std::string &what, const std::string &reason) {
            MidiFile f = small_tune(true, false);
            change(f);
            for (MidiTrack &t : f.tracks) sort_events(t);
            SoundBook book;
            std::string why;
            const bool ok = tune.empty() || with(midi_of(tune), to_midi(f), book, why);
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
        const std::string name = "sound/effects.txt";
        Bytes file;
        read_file(folder_ + "/" + name, file);
        const std::string text(file.begin(), file.end());
        const auto refused = [&](const std::string &changed, const std::string &what) {
            SoundBook book;
            std::string why;
            const bool ok = with(name, Bytes(changed.begin(), changed.end()), book, why);
            check(!ok && why.find(name) != std::string::npos, what + " are refused: " + why);
        };
        refused("", "no effects");
        refused(text.substr(0, text.rfind("\neffect ")), "too few effects");
        const size_t use = text.find(" instrument ", text.find("voice"));
        refused(std::string(text).insert(use + 12, "9"), "effects with an instrument that is not there");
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

    // Thousands of notes behind what the track has, no two bars alike.
    static constexpr int kManyNotes = 4000;
    static void scramble(MidiTrack &t) {
        bool has_notes = false;
        for (const MidiEvent &e : t.events) has_notes |= e.kind == MidiEvent::NoteOn;
        if (!has_notes) return;
        uint8_t channel = 0;
        for (const MidiEvent &e : t.events) if (e.kind == MidiEvent::NoteOn && e.channel != 9) channel = e.channel;
        t.events.erase(std::remove_if(t.events.begin(), t.events.end(), [](const MidiEvent &e) { return e.kind == MidiEvent::Meta && e.a == MidiEvent::Marker; }), t.events.end());
        unsigned random = 1;
        for (int i = 0; i < kManyNotes; i++, t.end += 120) {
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

    void effects() {
        const std::string name = "sound/effects.txt", head = "effect 1 priority ";
        Bytes file;
        read_file(folder_ + "/" + name, file);
        std::string text(file.begin(), file.end()), why;
        const size_t at = text.find(head);
        if (at == std::string::npos) { check(false, name + " has no " + head); return; }
        const size_t from = at + head.size();
        text.replace(from, text.find_first_not_of("0123456789", from) - from, "77");
        SoundBook book;
        const bool ok = with(name, Bytes(text.begin(), text.end()), book, why);
        check(ok && book.effects["effects"].list[1].priority == 77, "an effect's priority " + why);
    }

    // Files of the wrong kind, and tables with something else in them.
    void sound_mistakes() {
        const std::string tune = looping_tune();
        const auto refused = [&](const std::string &file, const std::string &text, const std::string &what) {
            SoundBook book;
            std::string why;
            const bool ok = with(file, Bytes(text.begin(), text.end()), book, why);
            check(!ok && why.find(file) != std::string::npos, what + " is refused: " + why);
        };
        refused("sound/samples/sample_01.wav", "", "an empty sound");
        refused(midi_of(tune), "RIFF", "a tune that is no MIDI file");
        refused("music/" + tune + ".csv", "piano,1", "an instrument table with something else in it");
        refused("sound/effects.txt", "effect 0 bang", "an effect with an unknown word");
        refused("sound/samples.csv", "0,sound/samples/sample_00.wav,-1,256", "a sample without all its numbers");
        refused("sound/music.csv", "samples,effects", "music without a tune");
        refused("sound/echo_filters.csv", "1,2,3,4,5,6,7,200", "a filter that is out of range");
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
    SoundBook book_;
    std::vector<std::string> notes_;           // of the last changed sound file
};

}  // namespace

int main(int argc, char **argv) {
    const std::string part = argc == 3 ? argv[2] : "";
    if (argc < 2 || argc > 3 || (!part.empty() && part != "pictures" && part != "sounds" && part != "grow")) {
        std::fprintf(stderr, "usage: assets_test FOLDER [pictures|sounds|grow]\n");
        return 2;
    }
    if (part == "grow") return Tester(argv[1]).grow().empty();
    if (!Tester(argv[1]).run(part)) return 1;
    std::printf("%s\n", failures ? "ASSETS: FAILED" : "ASSETS: all as it should be");
    return failures != 0;
}
