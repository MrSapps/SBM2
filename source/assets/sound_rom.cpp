// The sounds as the original has them: lists of parts for the sound chip, each a few blocks of {size, place in the
// chip's memory, bytes}, a zero and the address its program goes on from.
#include <array>
#include <cstdio>
#include <set>

#include "catalogue.hpp"
#include "effects.hpp"
#include "samples.hpp"
#include "sound_book.hpp"

namespace assets {
namespace {

constexpr uint32_t kLists = 0xC3A25B, kListBytes = 12, kListCount = 14;
constexpr uint32_t kProgram = 0xCE0000, kMainSamples = 0xCE1915, kMainEffects = 0xCEA705;
constexpr uint32_t kDirectory = 0x5800, kTuning = kDirectory + 0x100;
constexpr size_t kHeader = 4;

// What the game plays a tune for. The first two of a stage's tunes are the same in every world.
struct Tunes { uint32_t part; std::array<const char *, 4> names; };
constexpr Tunes kTunes[] = {
    {0xC3A658, {"title", "opening", "credits"}},
    {0xC3BE9C, {"story_map", "tie", "battle_menu", "continue"}},
    {0xCD8000, {"champion", "lottery"}},
    {0xCF8DD0, {"stage_start", "stage_clear", "world_1"}},
    {0xCFB28C, {"stage_start", "stage_clear", "world_2"}},
    {0xC3CFCB, {"stage_start", "stage_clear", "world_3"}},
    {0xC3E8A3, {"stage_start", "stage_clear", "world_4"}},
    {0xCD9AD2, {"stage_start", "stage_clear", "world_5"}},
    {0xCD873F, {"stage_start", "stage_clear", "intro"}},
    {0xCDBDEE, {"battle_1"}},
    {0xCDD27F, {"battle_2"}},
    {0xCDDEE0, {"battle_3"}},
    {0xCEB56B, {"mini_boss"}},
    {0xCEC3F2, {"boss"}},
};

const char *tune_name(uint32_t part, size_t n) {
    for (const Tunes &t : kTunes) if (t.part == part && n < t.names.size()) return t.names[n];
    return nullptr;
}

// The chip's memory once it has a part.
class Memory {
public:
    Memory(const Bytes &rom, uint32_t part) : bytes_(0x10000) {
        size_t at = part - kRomBase;
        for (; word_at(rom, at); at += kHeader + word_at(rom, at)) {
            const size_t size = word_at(rom, at), to = word_at(rom, at + 2);
            for (size_t i = 0; i < size && to + i < bytes_.size(); i++) bytes_[to + i] = rom[at + kHeader + i];
            if (to == kSongMemory) songs_.assign(rom.begin() + ptrdiff_t(at + kHeader), rom.begin() + ptrdiff_t(at + kHeader + size));
        }
        end_ = kRomBase + uint32_t(at + kHeader);
    }
    const uint8_t *at(uint32_t a) const { return &bytes_[a & 0xFFFF]; }
    uint16_t word(uint32_t a) const { return uint16_t(*at(a) | *at(a + 1) << 8); }
    const Bytes &bytes() const { return bytes_; }
    const Bytes &songs() const { return songs_; }
    uint32_t end() const { return end_; }              // of the part, in the ROM

private:
    Bytes bytes_, songs_;
    uint32_t end_;
};

void read_samples(const Memory &m, const std::string &name, SampleSet &out) {
    std::map<uint32_t, std::string> files;
    for (uint32_t at = kDirectory; at < kTuning && m.word(at); at += 4) {
        const uint32_t from = m.word(at), loop = m.word(at + 2);
        out.entries.emplace_back();
        if (from == 0xFFFF) continue;
        SampleSet::Entry &e = out.entries.back();
        char file[64];
        std::snprintf(file, sizeof file, "sound/%s/sample_%02zu.wav", name.c_str(), out.entries.size() - 1);
        e.file = files.emplace(from, file).first->second;      // (some have several numbers)
        const Bytes brr(m.at(from), m.at(from) + brr_size(m.bytes(), from));
        e.sample.pcm = decode_brr(brr);
        if (brr_loops(brr)) e.sample.loop_from = int((loop - from) / kBrrBlock * kBrrSamples);
        const uint8_t *tuning = m.at(kTuning + (at - kDirectory));
        e.sample.rate = uint16_t(tuning[0] << 8 | tuning[1]);
        e.sample.transpose = tuning[2];
        e.sample.detune = int8_t(tuning[3]);
    }
}

bool read_group(const Bytes &rom, uint32_t list, SoundBook &out) {
    SoundBook::Group group;
    for (size_t at = list - kRomBase;; at += 3) {
        const uint32_t part = word_at(rom, at) | uint32_t(rom[at + 2]) << 16;
        if (!part) break;
        const Memory m(rom, part);
        if (m.word(kDirectory)) {
            group.samples = part == kMainSamples ? "samples" : "samples_prizes";
            if (!out.samples.count(group.samples)) read_samples(m, group.samples, out.samples[group.samples]);
        }
        if (m.word(kEffectMemory)) {
            group.effects = part == kMainEffects ? "effects" : "effects_prizes";
            if (!out.effects.count(group.effects)) read_effects(m.bytes(), out.effects[group.effects]);
        }
        std::vector<Song> songs;
        if (!m.songs().empty() && !read_song_pack(m.songs(), songs)) return false;
        for (size_t n = 0; n < songs.size(); n++) {
            const char *name = tune_name(part, n);
            if (!name) return false;
            group.tunes.push_back(name);
            out.tunes.emplace(name, std::move(songs[n]));
        }
    }
    out.groups.push_back(std::move(group));
    return true;
}

void read_echo_filters(const Bytes &rom, std::vector<audio::EchoFilter> &out) {
    constexpr uint32_t kFilters = 0x0F93, kCount = 18;
    const Memory m(rom, kProgram);
    out.resize(kCount);
    for (uint32_t i = 0; i < kCount; i++)
        for (uint32_t k = 0; k < out[i].size(); k++) out[i][k] = int8_t(*m.at(kFilters + 8 * i + k));
}

}  // namespace

std::vector<Stretch> sound_stretches(const Bytes &rom) {
    // (the list before the first one has the sound chip's program)
    std::set<uint32_t> parts;
    for (uint32_t at = kLists - kListBytes; at < kLists + kListCount * kListBytes; at += 3) {
        const size_t i = at - kRomBase;
        if (const uint32_t part = word_at(rom, i) | uint32_t(rom[i + 2]) << 16) parts.insert(part);
    }
    std::vector<Stretch> out = {{kLists - kListBytes, kLists + kListCount * kListBytes}};
    for (uint32_t part : parts) out.push_back({part, Memory(rom, part).end()});
    return out;
}

bool sounds_from_rom(const Bytes &rom, SoundBook &out) {
    out = SoundBook();
    read_echo_filters(rom, out.echo_filters);
    for (uint32_t n = 0; n < kListCount; n++) if (!read_group(rom, kLists + n * kListBytes, out)) return false;
    return true;
}

}  // namespace assets
