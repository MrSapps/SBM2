#include <algorithm>
#include <cstring>

#include "catalogue.hpp"
#include "tables.hpp"

namespace assets {
namespace {

constexpr uint32_t kObjectBank = 0xC20000;
constexpr uint32_t kFrameLists = 0xC201A5;             // the players' animations; 4 bytes each
constexpr int kFrameListCount = 10;
constexpr uint32_t kObjectRows = 0xC2DAC6, kObjectAnimations = 0xC5D9D0;       // by kind: its row, its list of animations
constexpr uint32_t kMostAnimations = 16;               // (a kind without a list would go on for ever)
constexpr uint32_t kEnemyBytes = 8, kBomberBytes = 6;
constexpr int kFirstBomber = 36, kLastBomber = 40;     // the mini bosses
constexpr uint32_t kStageIntros = 0xC1D056;            // by stage
constexpr int kIntros = 0x57;
// Animation lists the code names itself: appearing things and the last blocks' dust, embers and riders, gates.
constexpr uint32_t kNamedLists[] = {0xC22C80, 0xC286B6, 0xC29124};
constexpr uint16_t kListEnd = 0xFFFF;
constexpr uint32_t kPlaceBytes = 4;                    // an address and a 0
constexpr uint32_t kPieceBytes = 5, kSpriteBytes = 4, kFrameBytes = 4, kMostPieces = 64;

struct Stretch { uint32_t from, to; };
constexpr Stretch kSceneSprites[] = {{0xC6EAA0, 0xC6F311}, {0xC77222, 0xC77335}, {0xC7751B, 0xC77F32}, {0xC7F906, 0xC80000},
                                     {0xCAC5D2, 0xCAD2F3}, {0xCADA6B, 0xCADB83}, {0xCAE1FF, 0xCAE2F4}};

bool is_kind(const char *kind, const char *name) { return !std::strcmp(kind, name); }
bool flights(const char *kind) { return is_kind(kind, "flights") || is_kind(kind, "flights_by_way"); }
bool points(const char *kind) { return is_kind(kind, "pointers") || is_kind(kind, "pointers0") || flights(kind); }
bool in_rom(uint32_t a) { return a >= kRomBase && a < kRomBase + kRomSize; }

}  // namespace

TableFinder::TableFinder(const Bytes &rom) : rom_(rom) {
    objects();
    stages();
    for (const Stretch &s : kSceneSprites) scenes(s.from, s.to);
}

uint8_t TableFinder::u8(uint32_t a) const { return a >= kRomBase && a - kRomBase < rom_.size() ? rom_[a - kRomBase] : uint8_t(0); }

bool TableFinder::add(Row row) { return !taken(row.at, row.size) && rows_.emplace(row.at, std::move(row)).second; }

bool TableFinder::taken(uint32_t at, uint32_t size) const {
    const auto next = rows_.lower_bound(at);
    if (next != rows_.end() && next->first < at + size) return true;
    return next != rows_.begin() && std::prev(next)->first + std::prev(next)->second.size > at;
}

// ---- objects ----

void TableFinder::objects() {
    for (int n = 0; n < kFrameListCount; n++) script_list(u24(kFrameLists + 4 * uint32_t(n)), "a player's animations, list " + std::to_string(n));
    for (int kind = 0; kind < kObjectKindCount; kind++) object_kind(kind);
    for (int stage = 0; stage < kIntros; stage++) script_list(u24(kStageIntros + 3 * uint32_t(stage)), "animations before a stage");
    for (uint32_t list : kNamedLists) script_list(list, "animations");
}

// What an enemy or thing of a kind is like. (Some kinds share a row.)
void TableFinder::object_kind(int kind) {
    const std::string name = kObjectKinds[kind];
    const uint32_t row = u24(kObjectRows + 3 * uint32_t(kind)), list = u24(kObjectAnimations + 3 * uint32_t(kind));
    if (in_rom(row) && add({row, kEnemyBytes, "enemy", "kind " + std::to_string(kind), false, name}) && kind >= kFirstBomber && kind <= kLastBomber)
        add({row + kEnemyBytes, kBomberBytes, "bomber"});
    if (!in_rom(list)) return;
    uint32_t n = 0;
    for (; n < kMostAnimations && u16(list + 3 * n) != kListEnd; n++) script_list(u24(list + 3 * n), "animations: " + name);
    add({list, 3 * (n + 1), "pointers", "", false, name + "_animations"});
}

// Addresses in the bank, one a script. The first script behind them starts where they end.
void TableFinder::script_list(uint32_t at, const std::string &note) {
    if ((at & 0xFF0000) != kObjectBank || rows_.count(at)) return;
    uint32_t end = at + 2 * kMostPieces + 1;
    for (uint32_t entry = at; entry < end; entry += 2)
        if (const uint32_t script = kObjectBank | u16(entry); script > at) end = std::min(end, script);
    const uint32_t bytes = end - at, count = bytes / 2;
    if (bytes % 2 || !count) return;
    add({at, bytes, "near", note});
    for (uint32_t n = 0; n < count; n++) script(kObjectBank | u16(at + 2 * n));
}

// Up to its end, or to a step that is known. (A few end in a wait nobody sits out.)
void TableFinder::script(uint32_t at) {
    for (;;) {
        const uint16_t step = u16(at);
        if (step == kScriptStop) { add({at, 2, "stop"}); return; }
        if (step == kScriptShow) {
            if (!add({at, 4, "show"})) return;
            picture(kObjectBank | u16(at + 2));
            at += 4;
        } else if (step == kScriptGoTo) {
            if (!add({at, 5, "goto"})) return;
            at = u24(at + 2);
        } else {
            if (step >> 12 != kScriptWait >> 12 || !add({at, 2, "wait"})) return;
            at += 2;
        }
    }
}

void TableFinder::picture(uint32_t at) {
    const uint32_t pieces = u8(at);
    if (pieces > kMostPieces || rows_.count(at)) return;
    add({at, 1, "count"});
    for (uint32_t n = 0; n < pieces; n++) add({at + 1 + n * kPieceBytes, kPieceBytes, "piece"});
}

// ---- stages ----

// What stands in a stage, the part of it that is shown, and what its blocks hide.
void TableFinder::stages() {
    constexpr uint32_t kObjects = 0xC5DB84, kWindows = 0xC5DE21, kItems = 0xC5D5DA, kObjectBytes = 6, kWindowBytes = 16;
    constexpr int kMostObjects = 64, kWorlds = 5, kLevels = 8;     // (the first row of both is the arenas', which use the stages')
    for (int n = 0; n < kWorlds * kLevels; n++) {
        const int world = n / kLevels + 1, level = n % kLevels;
        const uint32_t stage = uint32_t(world << 4 | level);
        const std::string name = std::to_string(world) + "-" + std::to_string(level + 1);
        const uint32_t window = u24(kWindows + 3 * stage);
        if (in_rom(window)) add({window, kWindowBytes, "window", "the part of " + name + " that is shown"});
        if (const uint32_t items = u24(kItems + 3 * stage); in_rom(items)) {
            uint32_t end = items;
            while (u16(end) != kListEnd) end += 2;
            add({items, end + 2 - items, "items", "what the blocks of " + name + " hide"});
        }
        uint32_t at = u24(kObjects + 3 * stage);
        if (!in_rom(at) || rows_.count(at)) continue;
        std::string note = "what stands in " + name;
        for (int i = 0; i < kMostObjects && u16(at) != kListEnd; i++, at += kObjectBytes) {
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

// Three words a step, up to a word that ends it.
uint32_t TableFinder::path_size(uint32_t at, uint32_t last) const {
    constexpr uint32_t kStepBytes = 6;
    uint32_t end = at;
    while (end + 2 < last && u16(end) != kListEnd) end += kStepBytes;
    return std::min(end + 2, last) - at;
}

// What a table of addresses points to: more addresses, a path or words.
TableFinder::Start TableFinder::pointed_at(const Start &from, uint32_t at, uint32_t first, uint32_t last) const {
    constexpr uint32_t kMostWords = 512;
    const uint32_t next = u24(at);
    if (next >= first && next < last && !u8(at + 3)) return {flights(from.kind) ? "flights_by_way" : "pointers0", from.in_row, 0, ""};
    if (flights(from.kind)) return {"flight", 1, path_size(at, last), ""};
    return {is_kind(from.kind, "pointers") && in_rom(next) ? "pointers" : "words", 8, kMostWords, ""};
}

// The things that tables of addresses point to start rows of their own.
void TableFinder::follow(std::map<uint32_t, Start> &starts, uint32_t from, uint32_t to) const {
    std::vector<uint32_t> todo;
    for (const auto &s : starts) if (points(s.second.kind)) todo.push_back(s.first);
    while (!todo.empty()) {
        const uint32_t table = todo.back();
        todo.pop_back();
        const Start start = starts.at(table);
        const uint32_t entry = is_kind(start.kind, "flights_by_way") ? kPlaceBytes : row_unit(start.kind);
        uint32_t end = start.size ? table + start.size : to;
        for (uint32_t at = table; at + entry <= end; at += entry) {
            const uint32_t target = u24(at);
            if (at != table && starts.count(at)) break;
            if (target < from || target >= to) continue;
            if (target > table) end = std::min(end, target);
            if (starts.count(target) || taken(target, 1)) continue;
            Start found = pointed_at(start, target, from, to);
            if (points(found.kind)) todo.push_back(target);
            starts[target] = std::move(found);
        }
    }
}

void TableFinder::split(std::vector<Row> &out, uint32_t at, uint32_t to, const Start &start) const {
    const uint32_t unit = row_unit(start.kind), row = unit * uint32_t(start.in_row) + row_end(start.kind);
    std::string note = start.note;
    while (at < to) {
        const uint32_t left = to - at, size = left >= row ? row : left >= unit ? left / unit * unit : left;
        out.push_back({at, size, left >= unit ? start.kind : left % 2 ? "bytes" : "hex", note});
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
