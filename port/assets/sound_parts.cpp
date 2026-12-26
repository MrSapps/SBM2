#include "sound_parts.hpp"

#include <array>

#include "effects.hpp"

namespace assets {
namespace {

constexpr uint32_t kHeader = 4, kMainEffects = 0xCEA705;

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

const Tunes *tunes_of(uint32_t part) {
    for (const Tunes &t : kTunes) if (t.part == part) return &t;
    return nullptr;
}

// The first block of the part, if there is no other and it goes to `to`.
Bytes only_block(const Bytes &part, uint32_t to) {
    const size_t n = word_at(part, 0);
    if (word_at(part, 2) != to || n + kHeader + 4 != part.size()) return {};
    return Bytes(part.begin() + kHeader, part.begin() + ptrdiff_t(kHeader + n));
}

}  // namespace

uint32_t sound_part_size(const Bytes &rom, size_t at) {
    size_t end = at;
    while (end + kHeader <= rom.size() && word_at(rom, end)) end += kHeader + word_at(rom, end);
    return end + kHeader <= rom.size() ? uint32_t(end + kHeader - at) : 0;
}

std::string sound_part_name(const Bytes &rom, uint32_t part) {
    constexpr uint16_t kProgram = 0x0800;
    constexpr uint32_t kChampionSamples = 0xCF0000;
    const uint16_t to = word_at(rom, part - kRomBase + 2);
    if (to == kProgram) return "driver";
    if (to == kSampleDirectory) return part == kChampionSamples ? "samples_champion" : "samples";
    return "part_" + address_text(part);
}

std::vector<Asset> sound_part_files(const Bytes &rom, uint32_t part, uint32_t size) {
    const auto from = rom.begin() + ptrdiff_t(part - kRomBase);
    const Bytes bytes(from, from + ptrdiff_t(size));
    const uint32_t start = word_at(bytes, size - 2);
    std::vector<Asset> out;

    std::vector<Song> songs;
    const Tunes *tunes = tunes_of(part);
    Bytes block = only_block(bytes, kSongMemory);
    if (tunes && !block.empty() && read_song_pack(block, songs) && write_song_pack(songs) == block) {
        for (uint32_t n = 0; n < songs.size(); n++) {
            const std::string name = std::string("music/") + (n < tunes->names.size() && tunes->names[n] ? tunes->names[n] : address_text(part) + "_" + std::to_string(n));
            out.push_back({Kind::Instruments, part, size, name + ".csv", {n}, {}, {}});
            out.push_back({Kind::Song, part, size, name + ".mid", {n, start, songs[n].loops()}, {}, {}});
        }
        return out;
    }

    std::string text;
    block = only_block(bytes, kEffectMemory);
    if (!block.empty() && effects_to_text(block, part == kMainEffects, text))
        return {{Kind::Effects, part, size, part == kMainEffects ? "sound/effects.txt" : "sound/effects_champion.txt", {start, uint32_t(effect_count(block))}, {}, {}}};
    return {{Kind::Raw, part, size, "sound/" + sound_part_name(rom, part) + ".bin", {}, {}, {}}};
}

Bytes sound_file(const Asset &a, const Bytes &part) {
    Bytes out;
    std::string text;
    if (a.kind == Kind::Effects) {
        effects_to_text(only_block(part, kEffectMemory), a.at == kMainEffects, text);
        return Bytes(text.begin(), text.end());
    }
    std::vector<Song> songs;
    if (!read_song_pack(only_block(part, kSongMemory), songs) || a.args[0] >= songs.size()) return out;
    if (a.kind == Kind::Song) {
        song_to_midi(songs[a.args[0]], out);
        return out;
    }
    text = instruments_to_csv(songs[a.args[0]]);
    return Bytes(text.begin(), text.end());
}

bool SoundPart::take(Kind kind, const std::vector<uint32_t> &args, const std::string &name, const Bytes &file, std::string &why) {
    name_ = name;
    if (kind == Kind::Effects) {
        start_ = args[0];
        return effects_from_text(file, args[1], effects_, why);
    }
    constexpr uint32_t kMostTunes = 16;
    if (args[0] >= kMostTunes) { why = "index.txt gives it a bad number"; return false; }
    if (songs_.size() <= args[0]) songs_.resize(args[0] + 1);
    Song &song = songs_[args[0]];
    if (kind == Kind::Instruments) return instruments_from_csv(file, song, why);
    start_ = args[1];
    if (!song_from_midi(file, song, why)) return false;
    if (args[2] && !song.loops()) notes_.push_back(name + " has no loopStart and loopEnd any more: it plays once");
    return true;
}

bool SoundPart::assemble(Bytes &out, std::string &why) const {
    const bool music = !songs_.empty();
    const Bytes block = music ? write_song_pack(songs_) : effects_;
    const uint32_t room = music ? kSongMemorySize : kEffectMemorySize;
    if (block.size() > room) {
        why = name_ + ": " + (music ? "the tunes loaded with this one take " : "the effects take ") + std::to_string(block.size()) +
              " bytes of the sound chip's memory, there are " + std::to_string(room);
        return false;
    }
    out.clear();
    put_word(out, uint16_t(block.size()));
    put_word(out, uint16_t(music ? kSongMemory : kEffectMemory));
    out.insert(out.end(), block.begin(), block.end());
    put_word(out, 0);
    put_word(out, uint16_t(start_));
    return true;
}

}  // namespace assets
