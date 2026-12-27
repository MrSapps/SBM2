#include "sound_set.hpp"

#include "effects.hpp"
#include "samples.hpp"
#include "sound_parts.hpp"

namespace assets {
namespace {

constexpr size_t kHeader = 4;                          // of a block: its size and where it goes

audio::Instrument instrument(const uint8_t *b) { return {b[0], {b[1], b[2]}, uint8_t(b[3] & 0x1F)}; }

// A piece of the sound program's memory, from the blocks of a part.
class Memory {
public:
    Memory(const Bytes &rom, uint32_t part) : bytes_(0x10000) {
        for (size_t at = part - kRomBase; word_at(rom, at);) {
            const size_t size = word_at(rom, at), to = word_at(rom, at + 2);
            for (size_t i = 0; i < size && to + i < bytes_.size(); i++) bytes_[to + i] = rom[at + kHeader + i];
            if (to == kSongMemory) songs_ = Bytes(rom.begin() + ptrdiff_t(at + kHeader), rom.begin() + ptrdiff_t(at + kHeader + size));
            at += kHeader + size;
        }
    }
    const uint8_t *at(uint32_t a) const { return &bytes_[a & 0xFFFF]; }
    uint16_t word(uint32_t a) const { return uint16_t(*at(a) | *at(a + 1) << 8); }
    const Bytes &bytes() const { return bytes_; }
    const Bytes &songs() const { return songs_; }

private:
    Bytes bytes_, songs_;
};

void read_samples(const Memory &m, audio::Samples &out) {
    constexpr uint32_t kTuning = kSampleDirectory + 0x100;
    for (uint32_t at = kSampleDirectory; at < kTuning; at += 4) {
        const uint32_t from = m.word(at), loop = m.word(at + 2);
        if (!from) break;
        if (from == 0xFFFF) { out.emplace_back(); continue; }
        const size_t size = brr_size(m.bytes(), from);
        const Bytes brr(m.at(from), m.at(from) + size);
        audio::Sample s;
        s.pcm = decode_brr(brr);
        if (brr_loops(brr)) s.loop_from = int((loop - from) / kBrrBlock * kBrrSamples);
        const uint8_t *tuning = m.at(kTuning + (at - kSampleDirectory));
        s.rate = uint16_t(tuning[0] << 8 | tuning[1]);
        s.transpose = tuning[2];
        s.detune = int8_t(tuning[3]);
        out.push_back(std::move(s));
    }
}

bool read_tunes(const Memory &m, std::vector<audio::Tune> &out) {
    std::vector<Song> songs;
    if (m.songs().empty()) return true;
    if (!read_song_pack(m.songs(), songs)) return false;
    for (const Song &s : songs) {
        audio::Tune t;
        t.length_set = s.length_set;
        for (size_t i = 0; i + 4 <= s.instruments.size(); i += 4) t.instruments.push_back(instrument(&s.instruments[i]));
        for (size_t i = 0; i + 4 <= s.drums.size(); i += 4) t.drums.push_back({s.drums[i], s.drums[i + 1], s.drums[i + 2], s.drums[i + 3]});
        t.voices = s.voices;
        t.parts = s.parts;
        out.push_back(std::move(t));
    }
    return true;
}

uint32_t where(const std::vector<Move> &moved, uint32_t at) {
    for (const Move &m : moved) if (m.from == at) return m.to;
    return at;
}

// From the list of parts at `list`: samples, effects, tunes.
bool read_set(const Bytes &rom, const std::vector<Move> &moved, uint32_t list, audio::SoundSet &out) {
    for (size_t at = list - kRomBase;; at += 3) {
        const uint32_t part = word_at(rom, at) | uint32_t(rom[at + 2]) << 16;
        if (!part) return true;
        const Memory m(rom, where(moved, part));
        if (m.word(kSampleDirectory)) read_samples(m, out.samples);
        if (m.word(kEffectMemory)) read_effects(m.bytes(), out.effects);
        if (!read_tunes(m, out.tunes)) return false;
    }
}

std::vector<audio::EchoFilter> read_echo_filters(const Bytes &rom) {
    constexpr uint32_t kProgram = 0xCE0000, kFilters = 0x0F93, kCount = 18;
    const Memory m(rom, kProgram);
    std::vector<audio::EchoFilter> out(kCount);
    for (uint32_t i = 0; i < kCount; i++)
        for (uint32_t k = 0; k < 8; k++) out[i][k] = int8_t(*m.at(kFilters + 8 * i + k));
    return out;
}

}  // namespace

bool read_sounds(const Bytes &rom, const std::vector<Move> &moved, audio::Library &out) {
    constexpr uint32_t kFirstList = 0xC3A25B, kListBytes = 12, kLists = 14;
    out.echo_filters = read_echo_filters(rom);
    out.sets.resize(kLists);
    for (uint32_t n = 0; n < kLists; n++) if (!read_set(rom, moved, kFirstList + n * kListBytes, out.sets[n])) return false;
    return true;
}

}  // namespace assets
