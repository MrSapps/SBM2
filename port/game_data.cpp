// See game_data.hpp.
#include "game_data.hpp"

#include <sys/stat.h>

#include <cstdio>
#include <string>
#include <algorithm>
#include <utility>
#include <vector>

#include "assets/addresses.hpp"
#include "assets/pack.hpp"
#include "assets/sound_book.hpp"

namespace game_data {
namespace {

bool fail(const std::string &why) {
    std::fprintf(stderr, "%s\n", why.c_str());
    return false;
}

void take(assets::Image &image) {
    static std::vector<uint8_t> data;
    std::copy(image.places.begin(), image.places.end(), data::places);
    data = std::move(image.data);
    data::bytes = data.data();
    data::size = uint32_t(data.size());
}

// The ROM as it is. The checks use it; the game plays from the files.
bool load_rom(const char *path, assets::Image &image, std::string &why) {
    image.places.resize(data::kNames);
    for (size_t i = 0; i < assets::kAddressCount; i++) image.places[size_t(assets::kAddresses[i].name)] = assets::kAddresses[i].at;
    return assets::read_rom(path, image.data, why);
}

}  // namespace

bool load(const char *path, audio::Library *sounds) {
    struct stat info;
    if (stat(path, &info)) return fail(std::string("no ") + path + ": make it with  assets ROM " + path);
    assets::Image image;
    std::string why;
    const bool folder = S_ISDIR(info.st_mode);
    if (!(folder ? assets::load(path, image, why) : load_rom(path, image, why))) return fail(why);
    if (sounds) {
        assets::SoundBook book;
        std::vector<std::string> notes;
        if (!(folder ? assets::read_sound_files(path, book, notes, why) : assets::sounds_from_rom(image.data, book))) return fail(why);
        for (const std::string &note : notes) std::fprintf(stderr, "note: %s\n", note.c_str());
        assets::fill_library(book, *sounds);
    }
    take(image);
    return true;
}

}  // namespace game_data
