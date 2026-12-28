// See game_data.hpp.
#include "app/game_data.hpp"

#include <sys/stat.h>

#include <cstdio>
#include <string>
#include <algorithm>
#include <utility>
#include <vector>

#include "assets/pack.hpp"
#include "assets/sound_book.hpp"
#include "game/arena_tables.hpp"
#include "game/bomb_tables.hpp"
#include "game/boss_tables.hpp"
#include "game/data.hpp"
#include "game/enemy_tables.hpp"
#include "game/menu_tables.hpp"
#include "game/player_tables.hpp"
#include "game/stage_tables.hpp"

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

}  // namespace

bool load(const char *path, audio::Library *sounds) {
    assets::Image image;
    std::string why;
    struct stat info;
    if (stat(path, &info) || !S_ISDIR(info.st_mode)) return fail(std::string("no folder ") + path + ": make it with  assets ROM " + path);
    if (!assets::load(path, image, why)) return fail(why);
    if (sounds) {
        assets::SoundBook book;
        std::vector<std::string> notes;
        if (!assets::read_sound_files(path, book, notes, why)) return fail(why);
        for (const std::string &note : notes) std::fprintf(stderr, "note: %s\n", note.c_str());
        assets::fill_library(book, *sounds);
    }
    take(image);
    // (The menus are checked against the stages and arenas, so they come last.)
    return (player_tables::read(why) && bomb_tables::read(why) && enemy::read_tables(why) && boss_tables::read(why) &&
            stage_tables::read(why) && arena_tables::read(why) && menu_tables::read(why)) ||
           fail(std::string(path) + ": " + why);
}

}  // namespace game_data
