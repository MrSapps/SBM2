// See game_data.hpp.
#include "game_data.hpp"

#include <sys/stat.h>

#include <cstdio>
#include <string>
#include <utility>
#include <vector>

#include "assets/addresses.hpp"
#include "assets/pack.hpp"
#include "assets/sound_set.hpp"
#include "game/moved_data.hpp"

namespace game_data {
namespace {

bool fail(const std::string &why) {
    std::fprintf(stderr, "%s\n", why.c_str());
    return false;
}

bool take(assets::Image &image, Machine &machine, audio::Library *sounds) {
    for (size_t i = 0; i < assets::kAddressCount; i++) data::places[size_t(assets::kAddresses[i].name)] = assets::kAddresses[i].at;
    static std::vector<moved_data::Move> moves;
    static std::vector<uint8_t> data;
    for (const assets::Move &move : image.moved) moves.push_back({move.from, move.to});
    moved_data::set(moves.data(), moves.size());
    if (sounds && !assets::read_sounds(image.data, image.moved, *sounds)) return fail("the music can't be read");
    data = std::move(image.data);
    machine.data = &data;
    return true;
}

}  // namespace

bool load(Machine &machine, const char *path, audio::Library *sounds) {
    struct stat info;
    if (stat(path, &info)) return fail(std::string("no ") + path + ": make it with  assets ROM " + path);
    assets::Image image;
    std::string why;
    if (!(S_ISDIR(info.st_mode) ? assets::load(path, image, why) : assets::read_rom(path, image.data, why))) return fail(why);
    for (const std::string &file : image.edited) std::fprintf(stderr, "edited: %s\n", file.c_str());
    for (const std::string &note : image.notes) std::fprintf(stderr, "note: %s\n", note.c_str());
    return take(image, machine, sounds);
}

}  // namespace game_data
