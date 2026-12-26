#include "moved_data.hpp"

#include <algorithm>

namespace moved_data {
namespace {
const Move *all;
size_t count_of_all;
}  // namespace

void set(const Move *moves, size_t count) {
    all = moves;
    count_of_all = count;
}

uint32_t where(uint32_t at) {
    const Move *const end = all + count_of_all;
    const Move *const found = std::lower_bound(all, end, at, [](const Move &m, uint32_t a) { return m.from < a; });
    return found != end && found->from == at ? found->to : at;
}

}  // namespace moved_data
