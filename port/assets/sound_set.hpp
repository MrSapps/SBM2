// The sounds, as the game's sound engine takes them.
#pragma once
#include <vector>

#include "audio/engine.hpp"
#include "pack.hpp"

namespace assets {

// From the ROM or its image; `moved`: what is somewhere else in it.
bool read_sounds(const Bytes &rom, const std::vector<Move> &moved, audio::Library &out);

}  // namespace assets
