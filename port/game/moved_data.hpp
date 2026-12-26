// The game's data is named by the original's addresses. When it is loaded from asset files (port/assets), an
// edited tile block or map can be larger than its place: it is then somewhere else, and the loaders ask here.
#pragma once
#include <cstddef>
#include <cstdint>

namespace moved_data {

struct Move { uint32_t from, to; };

// `moves` by `from`; they have to stay where they are. None to start with.
void set(const Move *moves, size_t count);
// Where the block that belongs at `at` is.
uint32_t where(uint32_t at);

}  // namespace moved_data
