// Makes the game's asset files from the ROM: assets ROM FOLDER. See docs/assets.md.
#include <cstdio>

#include "pack.hpp"

int main(int argc, char **argv) {
    if (argc != 3) {
        std::fprintf(stderr, "usage: assets ROM FOLDER     writes the game's pictures, maps, colours and sounds to FOLDER\n");
        return 2;
    }
    std::string why;
    assets::Bytes rom;
    assets::Extracted done;
    if (!assets::read_rom(argv[1], rom, why) || !assets::extract(rom, argv[2], done, why)) {
        std::fprintf(stderr, "assets: %s\n", why.c_str());
        return 1;
    }
    std::printf("%zu files in %s; they make the same %zu bytes again\n", done.files, argv[2], done.bytes);
}
