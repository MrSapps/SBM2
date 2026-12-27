#include "scene_random.hpp"

#include "wram.hpp"
#include "data.hpp"

namespace scene_random {
namespace {
constexpr data::Ref kTable = data::Name::RandomNumbers;                 // (a word is read at every byte of it)
constexpr uint16_t kPeriod = 0x37;
constexpr uint16_t kLag = 0x18;
}  // namespace

uint16_t next() {
    const uint16_t at = g_state->scene.random_place;
    g_state->scene.random_behind = at >= kLag ? at - kLag : uint16_t(at - kLag + kPeriod);
    g_state->scene.random_place = at + 1 >= kPeriod ? 0 : at + 1;
    return at ^ wram::rom16(kTable + at);
}

uint16_t below(uint16_t range) { return uint16_t(uint32_t(next()) * range >> 16); }

}  // namespace scene_random

// The screens read the number in A and the flags it leaves.
