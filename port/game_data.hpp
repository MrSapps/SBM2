// Where the programs get the game's data from.
#pragma once

extern "C" {
#include "snes.h"
}

namespace audio { struct Library; }

namespace game_data {

// The folder of asset files (docs/assets.md), or the ROM itself. False, and a message on stderr, if that fails.
// `sounds`: if they are wanted.
bool load(Snes &machine, const char *path, audio::Library *sounds = nullptr);

}  // namespace game_data
