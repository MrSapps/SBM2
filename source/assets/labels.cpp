#include "labels.hpp"

#include <algorithm>

#include "addresses.hpp"

namespace assets {
namespace {

std::set<uint32_t> named_places() {
    std::set<uint32_t> out;
    for (size_t i = 0; i < kAddressCount; i++) out.insert(kAddresses[i].at);
    return out;
}

// All that the rows refer to, and the names.
std::set<uint32_t> used_places(const Bytes &rom, const std::vector<Asset> &all) {
    std::set<uint32_t> out = named_places();
    for (const Asset &a : all)
        for (const Row &row : a.rows)
            for (const RowReference &r : row_references(rom, row)) out.insert(r.to);
    return out;
}

bool any_in(const std::set<uint32_t> &places, uint32_t at, uint32_t size) {
    const auto first = places.lower_bound(at);
    return first != places.end() && *first < at + size;
}

bool drop_rows(const std::set<uint32_t> &used, std::vector<Row> &rows) {
    const size_t before = rows.size();
    rows.erase(std::remove_if(rows.begin(), rows.end(), [&](const Row &r) { return r.unknown && !any_in(used, r.at, r.size); }), rows.end());
    return rows.size() != before;
}

}  // namespace

void drop_unused(const Bytes &rom, std::vector<Asset> &all) {
    for (bool again = true; again;) {
        const std::set<uint32_t> used = used_places(rom, all);
        again = false;
        for (Asset &a : all) if (a.kind == Kind::Listing) again |= drop_rows(used, a.rows);
        const size_t before = all.size();
        all.erase(std::remove_if(all.begin(), all.end(), [&](const Asset &a) {
            return a.kind == Kind::Listing ? a.rows.empty() : a.kind == Kind::Raw && !any_in(used, a.at, a.size);
        }), all.end());
        again |= all.size() != before;
    }
}

Labels::Labels(const Bytes &rom, const std::vector<Asset> &all) {
    for (const Asset &a : all) {
        if (a.kind != Kind::Listing) { things_[a.at] = {a.size, a.file}; continue; }
        for (const Row &row : a.rows) things_[row.at] = {row.size, ""};
    }
    // The names first: a row has one label.
    const auto thing_at = [&](uint32_t at) {
        auto t = things_.upper_bound(at);
        if (t == things_.begin()) return things_.end();
        --t;
        return at < t->first + t->second.size ? t : things_.end();
    };
    std::vector<std::pair<std::string, uint32_t>> others;
    for (size_t i = 0; i < kAddressCount; i++) {
        const std::string name = name_text(kAddresses[i].name);
        const auto t = things_.find(kAddresses[i].at);
        if (t != things_.end() && t->second.file.empty() && labels_.emplace(t->first, name).second) continue;
        others.push_back({name, kAddresses[i].at});
    }
    std::set<uint32_t> labelled;
    for (uint32_t to : used_places(rom, all)) {
        const auto t = thing_at(to);
        if (t != things_.end() && t->second.file.empty()) labelled.insert(t->first);
    }
    for (const Asset &a : all) {
        const std::string stem = label_of_file(a.file).substr(a.file.rfind('/') + 1);
        int n = 0;
        for (const Row &row : a.rows)
            if (labelled.count(row.at)) labels_.emplace(row.at, row.label.empty() ? stem + "_" + std::to_string(++n) : row.label);
    }
    for (const auto &[name, at] : others) names_.push_back(name + " " + reference(at));
}

std::string Labels::label(uint32_t at) const {
    const auto l = labels_.find(at);
    return l == labels_.end() ? "" : l->second;
}

std::string Labels::reference(uint32_t to) const {
    auto t = things_.upper_bound(to);
    if (t == things_.begin()) return "";
    --t;
    if (to >= t->first + t->second.size) return "";
    const std::string base = t->second.file.empty() ? label(t->first) : label_of_file(t->second.file);
    return base.empty() || to == t->first ? base : base + "+" + std::to_string(to - t->first);
}

}  // namespace assets
