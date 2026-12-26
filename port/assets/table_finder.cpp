#include <algorithm>
#include <cstdio>
#include <cstring>

#include "catalogue.hpp"
#include "tables.hpp"

namespace assets {
namespace {

constexpr uint32_t kObjectBank = 0xC20000;
constexpr uint32_t kFrameLists = 0xC201A5;             // the players' animations; 4 bytes each
constexpr int kFrameListCount = 10;
constexpr uint32_t kObjectRoutines = 0xC5D9D0;         // by kind: a list of routines and animation lists
constexpr int kObjectKinds = 59;
constexpr uint32_t kMostRoutines = 16;                 // (a kind without a list would go on for ever)
constexpr uint32_t kStageIntros = 0xC1D056;            // by stage
constexpr int kStages = 0x57;
// Animation lists the code names itself: appearing things and the last blocks' dust, embers and riders, gates.
constexpr uint32_t kNamedLists[] = {0xC22C80, 0xC286B6, 0xC29124};
constexpr uint16_t kListEnd = 0xFFFF;
constexpr uint32_t kPieceBytes = 5, kSpriteBytes = 4, kFrameBytes = 4, kMostPieces = 64;

struct Stretch { uint32_t from, to; };
constexpr Stretch kSceneSprites[] = {{0xC6EAA0, 0xC6F311}, {0xC77222, 0xC77335}, {0xC7751B, 0xC77F32}, {0xC7F906, 0xC80000},
                                     {0xCAC5D2, 0xCAD2F3}, {0xCADA6B, 0xCADB83}, {0xCAE1FF, 0xCAE2F4}};

bool points(const char *kind) { return !std::strncmp(kind, "pointers", 8); }

}  // namespace

TableFinder::TableFinder(const Bytes &rom) : rom_(rom) {
    objects();
    stages();
    for (const Stretch &s : kSceneSprites) scenes(s.from, s.to);
}

uint8_t TableFinder::u8(uint32_t a) const { return a >= kRomBase && a - kRomBase < rom_.size() ? rom_[a - kRomBase] : uint8_t(0); }

void TableFinder::add(Row row) { if (!taken(row.at, row.size)) rows_.emplace(row.at, std::move(row)); }

bool TableFinder::taken(uint32_t at, uint32_t size) const {
    const auto next = rows_.lower_bound(at);
    if (next != rows_.end() && next->first < at + size) return true;
    return next != rows_.begin() && std::prev(next)->first + std::prev(next)->second.size > at;
}

// ---- objects ----

void TableFinder::objects() {
    for (int n = 0; n < kFrameListCount; n++) script_list(u24(kFrameLists + 4 * uint32_t(n)), "a player's animations, list " + std::to_string(n));
    for (int kind = 1; kind < kObjectKinds; kind++) {
        const uint32_t list = u24(kObjectRoutines + 3 * uint32_t(kind));
        if (list < kRomBase || list >= kRomBase + kRomSize) continue;
        for (uint32_t n = 0; n < kMostRoutines && u16(list + 3 * n) != kListEnd; n++)
            script_list(u24(list + 3 * n), "animations of the objects of kind " + std::to_string(kind));
    }
    for (int stage = 0; stage < kStages; stage++) script_list(u24(kStageIntros + 3 * uint32_t(stage)), "animations before a stage");
    for (uint32_t list : kNamedLists) script_list(list, "animations");
}

// Addresses in the bank, one a script; the first script starts where they end.
void TableFinder::script_list(uint32_t at, const std::string &note) {
    if ((at & 0xFF0000) != kObjectBank || rows_.count(at)) return;
    const uint32_t bytes = (kObjectBank | u16(at)) - at, count = bytes / 2;
    if (bytes % 2 || !count || count > kMostPieces) return;
    add({at, bytes, "near", note});
    for (uint32_t n = 0; n < count; n++) script(kObjectBank | u16(at + 2 * n));
}

void TableFinder::script(uint32_t at) {
    constexpr uint16_t kShow = 0x6000, kStop = 0x1FFF, kGoTo = 0x4000;
    while (!rows_.count(at)) {
        const uint16_t step = u16(at);
        if (step == kStop) { add({at, 2, "stop"}); return; }
        if (step == kShow) { add({at, 4, "show"}); picture(kObjectBank | u16(at + 2)); at += 4; }
        else if (step >> 12 == 1) { add({at, 2, "wait"}); at += 2; }
        else if (step == kGoTo) { add({at, 5, "goto"}); at = u24(at + 2); }
        else return;                  // (a few scripts end in a wait nobody sits out)
    }
}

void TableFinder::picture(uint32_t at) {
    const uint32_t pieces = u8(at);
    if (pieces > kMostPieces || rows_.count(at)) return;
    add({at, 1, "count"});
    for (uint32_t n = 0; n < pieces; n++) add({at + 1 + n * kPieceBytes, kPieceBytes, "piece"});
}

// ---- stages ----

// What stands in a stage, and the part of it that is shown.
void TableFinder::stages() {
    constexpr uint32_t kObjects = 0xC5DB84, kWindows = 0xC5DE21, kObjectBytes = 6, kWindowBytes = 16;
    constexpr int kMostObjects = 64;
    for (int stage = 0; stage < kStages; stage++) {
        const std::string name = std::to_string(stage >> 4) + "-" + std::to_string((stage & 15) + 1);
        const uint32_t window = u24(kWindows + 3 * uint32_t(stage));
        if (window >= kRomBase && !rows_.count(window)) add({window, kWindowBytes, "words", "the part of " + name + " that is shown"});
        uint32_t at = u24(kObjects + 3 * uint32_t(stage));
        if (at < kRomBase || at >= kRomBase + kRomSize || rows_.count(at)) continue;
        std::string note = "what stands in " + name;
        for (int n = 0; n < kMostObjects && u16(at) != kListEnd; n++, at += kObjectBytes) {
            add({at, kObjectBytes, "object", note});
            note.clear();
        }
        add({at, 2, "hex", note});
    }
}

// ---- scenes ----

bool TableFinder::sprites(uint32_t at, uint32_t from, uint32_t to) const {
    return at >= from && at < to && u8(at) <= 128 && at + 1 + u8(at) * kSpriteBytes <= to;
}

bool TableFinder::scene_script(uint32_t at, uint32_t, uint32_t to) const {
    const uint32_t frames = u8(at);
    if (!frames || frames > 80 || at + 1 + frames * kFrameBytes > to) return false;
    for (uint32_t n = 0; n < frames; n++) {
        const uint32_t frame = at + 1 + n * kFrameBytes, list = u24(frame);
        const bool in_a_stretch = std::any_of(std::begin(kSceneSprites), std::end(kSceneSprites), [&](const Stretch &s) { return sprites(list, s.from, s.to); });
        if (!in_a_stretch || !u8(frame + 3)) return false;
    }
    return true;
}

// Nothing lists the scripts, but nothing else looks like one either.
void TableFinder::scenes(uint32_t from, uint32_t to) {
    for (uint32_t at = from; at < to; at++) {
        if (taken(at, 1) || !scene_script(at, from, to)) continue;
        const uint32_t frames = u8(at);
        if (taken(at, 1 + frames * kFrameBytes)) continue;
        add({at, 1, "count", "a script"});
        for (uint32_t n = 0; n < frames; n++) {
            const uint32_t frame = at + 1 + n * kFrameBytes, list = u24(frame);
            add({frame, kFrameBytes, "frame"});
            if (taken(list, 1 + u8(list) * kSpriteBytes)) continue;
            add({list, 1, "count"});
            for (uint32_t s = 0; s < u8(list); s++) add({list + 1 + s * kSpriteBytes, kSpriteBytes, "sprite"});
        }
    }
}

// ---- the tables ----

// The things that tables of addresses point to start rows of their own: more addresses, or words.
void TableFinder::follow(std::map<uint32_t, Start> &starts, uint32_t from, uint32_t to) const {
    constexpr uint32_t kMostWords = 512;
    std::vector<uint32_t> todo;
    for (const auto &s : starts) if (points(s.second.kind)) todo.push_back(s.first);
    while (!todo.empty()) {
        const uint32_t table = todo.back();
        todo.pop_back();
        const Start start = starts.at(table);
        const uint32_t entry = row_unit(start.kind);
        uint32_t end = start.size ? table + start.size : to;
        for (uint32_t at = table; at + entry <= end; at += entry) {
            const uint32_t target = u24(at);
            if (at != table && starts.count(at)) break;
            if (target < from || target >= to) continue;
            if (target > table) end = std::min(end, target);
            if (starts.count(target) || taken(target, 1)) continue;
            const uint32_t next = u24(target);
            char note[32];
            std::snprintf(note, sizeof note, "(from %06X)", unsigned(at));
            const bool more = next >= from && next < to && !u8(target + 3);
            starts[target] = more ? Start{"pointers0", start.in_row, 0, note}
                                  : Start{std::string(start.kind) == "pointers" && next >= kRomBase && next < kRomBase + kRomSize ? "pointers" : "words", 8, kMostWords, note};
            if (more) todo.push_back(target);
        }
    }
}

void TableFinder::split(std::vector<Row> &out, uint32_t at, uint32_t to, const Start &start) const {
    const uint32_t row = row_unit(start.kind) * uint32_t(start.in_row), unit = row_unit(start.kind);
    std::string note = start.note;
    while (at < to) {
        const uint32_t left = to - at, size = left >= unit ? std::min(row, left / unit * unit) : left;
        out.push_back({at, size, left >= unit ? start.kind : "bytes", note});
        note.clear();
        at += size;
    }
}

std::vector<Row> TableFinder::rows(uint32_t from, uint32_t to) const {
    std::map<uint32_t, Start> starts;
    for (const Table &t : kTables)
        if (t.at >= from && t.at < to && !taken(t.at, 1))
            starts[t.at] = {t.kind, t.in_row, t.size, std::string(t.what) + (*t.where ? std::string(" (") + t.where + ".cpp)" : "")};
    follow(starts, from, to);

    std::vector<Row> out;
    auto known = rows_.lower_bound(from);
    for (auto s = starts.begin(); s != starts.end() || known != rows_.end();) {
        if (known != rows_.end() && known->first >= to) known = rows_.end();
        const bool table = s != starts.end() && (known == rows_.end() || s->first < known->first);
        if (!table) {
            if (known == rows_.end()) break;
            if (known->first + known->second.size <= to) out.push_back(known->second);
            ++known;
            continue;
        }
        uint32_t end = s->second.size ? std::min(to, s->first + s->second.size) : to;
        const auto next = std::next(s);
        if (next != starts.end()) end = std::min(end, next->first);
        if (known != rows_.end()) end = std::min(end, known->first);
        split(out, s->first, end, s->second);
        s = next;
    }
    return out;
}

}  // namespace assets
