#include "layout.hpp"

#include <algorithm>
#include <cstdlib>

namespace assets {

std::string label_of_file(const std::string &file) { return file.substr(0, file.rfind('.')); }

void Layout::add(int group, Block block) { groups_[group].push_back(std::move(block)); }

bool Layout::find(const std::string &reference, uint32_t &at) const {
    const size_t plus = reference.find('+');
    const auto label = labels_.find(reference.substr(0, plus));
    if (label == labels_.end()) return false;
    at = label->second;
    if (plus == std::string::npos) return true;
    char *end;
    const long offset = std::strtol(reference.c_str() + plus + 1, &end, 10);
    at += uint32_t(offset);
    return !*end && offset > 0 && offset < long(kGroupSize);
}

bool Layout::arrange(Bytes &data, std::string &why) {
    // The loose ones (-1) last.
    std::vector<const std::vector<Block> *> order;
    for (const auto &g : groups_) if (g.first != kLoose) order.push_back(&g.second);
    if (groups_.count(kLoose)) order.push_back(&groups_.at(kLoose));

    data.clear();
    placed_.clear();
    labels_.clear();
    std::vector<uint32_t> places;
    for (const auto *group : order) {
        data.resize((data.size() + kGroupSize - 1) / kGroupSize * kGroupSize);
        const size_t start = data.size();
        for (const Block &b : *group) {
            const uint32_t at = kBase + uint32_t(data.size());
            places.push_back(at);
            placed_.push_back({b.file, at, uint32_t(b.bytes.size())});
            data.insert(data.end(), b.bytes.begin(), b.bytes.end());
            labels_.emplace(label_of_file(b.file), at);
            for (const Label &l : b.labels) {
                if (labels_.emplace(l.name, at + l.offset).second) continue;
                why = b.file + ": the label \"" + l.name + "\" is somewhere else too";
                return false;
            }
        }
        const bool loose = groups_.count(kLoose) && group == &groups_.at(kLoose);
        if (loose || data.size() - start <= kGroupSize) continue;
        why = "the files from " + group->front().file + " to " + group->back().file + " are one group: they have " +
              std::to_string(data.size() - start - kGroupSize) + " bytes more than the 64 KB they can take together";
        return false;
    }
    size_t n = 0;
    for (const auto *group : order)
        for (const Block &b : *group) if (!resolve(b, places[n++], data, why)) return false;
    return true;
}

bool Layout::resolve(const Block &block, uint32_t at, Bytes &data, std::string &why) const {
    for (const Reference &r : block.references) {
        uint32_t to;
        const std::string where = block.file + ": line " + std::to_string(r.line) + ": ";
        if (!find(r.to, to)) { why = where + "there is no \"" + r.to + "\""; return false; }
        if (r.is_near && (to ^ at) >> 16) { why = where + "\"" + r.to + "\" is in another group of files"; return false; }
        for (uint32_t i = 0; i < (r.is_near ? 2u : 3u); i++) data[at - kBase + r.offset + i] = uint8_t(to >> 8 * i);
    }
    return true;
}

}  // namespace assets
