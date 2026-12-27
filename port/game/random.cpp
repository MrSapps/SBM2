// Random numbers: see random.hpp.
#include "random.hpp"

#include "state.hpp"

namespace core {
namespace {

constexpr uint16_t kMultiplier = 0x0383;
constexpr uint16_t kPlayerStep = 0x100, kPlayerMask = 0x300;

}  // namespace

uint16_t Random::below(uint8_t range) {
    const uint16_t seed = uint16_t((g_state->random.seed | 1) * kMultiplier);
    g_state->random.seed = seed;
    return uint16_t(uint32_t(seed) * range >> 16);
}

void Random::next_frame() {
    // (the range is the old seed's low byte)
    const uint16_t number = below(uint8_t(g_state->random.seed));
    auto &numbers = g_state->random.numbers;
    numbers[0] = number;
    numbers[g_state->frame.shown / 2 % 16] = number;
    const uint16_t player = g_state->battle.next_player;
    g_state->objects.records[player / kPlayerStep].random_number = number;
    g_state->battle.next_player = (player + kPlayerStep) & kPlayerMask;
}

}  // namespace core
