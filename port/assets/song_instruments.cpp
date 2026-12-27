// The table next to a tune's MIDI file: its instruments and drums, and how long a quarter note is.
#include <algorithm>

#include "csv.hpp"
#include "song.hpp"

namespace assets {
namespace {

constexpr size_t kEntryBytes = 4, kMostBytes = 252;

// "drum, 3, 1, 20, 100, 10": the next one of its table.
bool add_entry(const std::vector<std::string> &cells, Bytes &table) {
    if (cells.size() != kEntryBytes + 2 || table.size() >= kMostBytes) return false;
    long v;
    if (!csv_number(cells[1], v) || v != long(table.size() / kEntryBytes)) return false;
    for (size_t i = 2; i < cells.size(); i++) {
        if (!csv_number(cells[i], v) || v < 0 || v > 255) return false;
        table.push_back(uint8_t(v));
    }
    return true;
}

bool set_quarter(const std::vector<std::string> &cells, Song &song) {
    long v;
    if (cells.size() != 2 || !csv_number(cells[1], v)) return false;
    for (int set = 0; set < 3; set++) if (48 >> set == v) song.length_set = set;
    return song.length_set >= 0;
}

bool set_loops(const std::vector<std::string> &cells, Song &song) {
    long v;
    if (cells.size() != 2 || !csv_number(cells[1], v) || v < 0 || v > 1) return false;
    song.is_to_loop = v;
    return true;
}

}  // namespace

std::string instruments_to_csv(const Song &song) {
    std::string out = "# quarter: the driver's ticks in a quarter note (48, 24 or 12)\nquarter," + std::to_string(song.quarter()) +
                      "\n# loops: 1 if the tune is to start again at its end\nloops," + (song.loops() ? "1" : "0") + "\n";
    const auto table = [&](const char *name, const Bytes &b) {
        for (size_t i = 0; i + 3 < b.size(); i += 4) {
            out += name + std::string(",") + std::to_string(i / 4);
            for (size_t n = 0; n < 4; n++) out += "," + std::to_string(b[i + n]);
            out += "\n";
        }
    };
    out += "# instrument, its number (the MIDI program), sample, attack and decay, sustain, release\n";
    table("instrument", song.instruments);
    out += "# drum, its number (the MIDI key less 36), instrument, note, volume, pan\n";
    table("drum", song.drums);
    return out;
}

bool instruments_from_csv(const Bytes &file, Song &song, std::string &why) {
    CsvReader in(file);
    song.instruments.clear();
    song.drums.clear();
    song.length_set = -1;
    for (std::vector<std::string> cells; in.next(cells);) {
        const std::string &what = cells[0];
        if (what == "quarter" ? set_quarter(cells, song) : what == "loops" ? set_loops(cells, song) : what == "drum" ? add_entry(cells, song.drums) : what == "instrument" && add_entry(cells, song.instruments)) continue;
        why = "line " + std::to_string(in.line()) + " (" + what + ") is not right";
        return false;
    }
    if (song.length_set >= 0) return true;
    why = "has no quarter of 48, 24 or 12";
    return false;
}

}  // namespace assets
