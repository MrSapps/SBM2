// All that is played, by the names its files have: from the ROM once, then from the folder of asset files.
//
//   sound/music.csv        a line for each group of tunes that is loaded together: samples, effects, tunes
//   sound/NAME.csv         a set of samples: their files, where they loop, how they are tuned
//   sound/NAME.txt         the effects (effects.hpp)
//   sound/echo_filters.csv
//   music/NAME.mid, .csv   a tune and its instruments (song.hpp)
#pragma once
#include <map>
#include <string>
#include <vector>

#include "audio/engine.hpp"
#include "files.hpp"
#include "song.hpp"

namespace assets {

struct SampleSet {
    struct Entry {
        std::string file;             // empty: there is none with this number
        audio::Sample sample;
    };
    std::vector<Entry> entries;
};

struct SoundBook {
    struct Group { std::string samples, effects; std::vector<std::string> tunes; };
    std::vector<Group> groups;
    std::map<std::string, SampleSet> samples;
    std::map<std::string, audio::Effects> effects;
    std::map<std::string, Song> tunes;
    std::vector<audio::EchoFilter> echo_filters;
};

using Files = std::map<std::string, Bytes>;       // by path

struct Stretch { uint32_t from, to; };
// The parts of the ROM that are sound.
std::vector<Stretch> sound_stretches(const Bytes &rom);
bool sounds_from_rom(const Bytes &rom, SoundBook &out);

bool sound_files(const SoundBook &book, Files &out);
// `notes`: what is odd about the files, though they can be played.
bool read_sound_files(const std::string &folder, SoundBook &out, std::vector<std::string> &notes, std::string &why);

void fill_library(const SoundBook &book, audio::Library &out);

}  // namespace assets
