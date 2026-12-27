// A recorded game: what pad 1 held in each frame. The file is text: "<frame> <buttons>" where that changes, the
// buttons joined by "+" (up down left right a b x y l r start select, or none), and "<frame> end".
#pragma once
#include <cstdint>
#include <vector>

namespace recording {

using Pads = std::vector<uint16_t>;                    // core::Button bits, one word a frame

// False, and a message on stderr, if that fails.
bool load(const char *path, Pads &pads);
bool save(const char *path, const Pads &pads);

}  // namespace recording
