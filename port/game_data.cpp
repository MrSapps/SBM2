// See game_data.hpp.
#include "game_data.hpp"

#include <sys/stat.h>

#include <cstdio>
#include <string>
#include <vector>

#include "assets/pack.hpp"
#include "game/moved_data.hpp"

namespace game_data {
namespace {

bool load_folder(Snes &machine, const char *folder) {
    static std::vector<moved_data::Move> moves;
    assets::Image image;
    std::string why;
    if (!assets::load(folder, image, why)) {
        std::fprintf(stderr, "%s\n", why.c_str());
        return false;
    }
    for (const std::string &file : image.edited) std::fprintf(stderr, "edited: %s\n", file.c_str());
    for (const std::string &note : image.notes) std::fprintf(stderr, "note: %s\n", note.c_str());
    for (const assets::Move &move : image.moved) moves.push_back({move.from, move.to});
    moved_data::set(moves.data(), moves.size());
    return snes_load_image(&machine, image.data.data(), uint32_t(image.data.size())) == 0;
}

}  // namespace

bool load(Snes &machine, const char *path) {
    struct stat info;
    if (stat(path, &info)) {
        std::fprintf(stderr, "no %s: make it with  assets ROM %s\n", path, path);
        return false;
    }
    if (S_ISDIR(info.st_mode)) return load_folder(machine, path);
    if (snes_load(&machine, path) == 0) return true;
    std::fprintf(stderr, "can't load %s\n", path);
    return false;
}

}  // namespace game_data
