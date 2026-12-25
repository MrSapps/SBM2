#include "scene_random.hpp"

#include "dead_scratch.h"
#include "wram.hpp"

namespace scene_random {
namespace {
constexpr uint32_t kTable = 0xCC5ACE;                 // (a word is read at every byte of it)
constexpr uint16_t kPeriod = 0x37;
constexpr uint32_t kAt = 0x7F4008;
constexpr uint32_t kBehind = 0x7F400A;                // the place $18 before it; nothing reads it for its value
constexpr uint16_t kLag = 0x18;
}  // namespace

uint16_t next() {
    const uint16_t at = wram::u16(kAt);
    wram::u16(kBehind) = at >= kLag ? at - kLag : uint16_t(at - kLag + kPeriod);
    wram::u16(kAt) = at + 1 >= kPeriod ? 0 : at + 1;
    return at ^ wram::rom16(kTable + at);
}

uint16_t below(uint16_t range) { return uint16_t(uint32_t(next()) * range >> 16); }

}  // namespace scene_random

// The screens read the number in A and the flags it leaves.
static void leave_number(uint16_t number) {
    SetM8(0);
    g_cpu->a = number;
    SetNZ16(number);
    Ret_RTL();
}
extern "C" void SceneRandom_Next(void) { leave_number(scene_random::next()); }      // CC:5A92
extern "C" void SceneRandom_Below(void) {                                           // CC:5A61  (the range in Y)
    const uint16_t number = scene_random::below(g_cpu->y);
    dead_scratch_poison(DEAD_SCENE_RANDOM);
    g_cpu->y = 0;
    leave_number(number);
}
