// Random numbers: see random.hpp.
#include "random.hpp"

#include "dead_scratch.h"
#include "wram.hpp"

namespace core {
namespace {

namespace addr = wram::addr;

constexpr uint16_t kMultiplier = 0x0383;
constexpr uint16_t kRowMask = 0x001E;                 // 16 words
constexpr uint32_t kNextPlayer = 0x7E5C3A;            // whose record gets the number: its offset
constexpr uint16_t kPlayerRandom = 0xBA, kPlayerStep = 0x100, kPlayerMask = 0x300;

}  // namespace

uint16_t Random::below(uint8_t range) {
    const uint16_t seed = uint16_t((wram::u16(addr::RngSeed) | 1) * kMultiplier);
    wram::u16(addr::RngSeed) = seed;
    return uint16_t(uint32_t(seed) * range >> 16);
}

void Random::next_frame() {
    // (the range is the old seed's low byte)
    const uint16_t number = below(uint8_t(wram::u16(addr::RngSeed)));
    wram::u16(addr::RandomWord) = number;
    wram::u16(addr::RandomWord + (wram::u16(addr::NmiFrames) & kRowMask)) = number;
    const uint16_t player = wram::u16(kNextPlayer);
    wram::u16(addr::Player1 + uint16_t(player + kPlayerRandom)) = number;
    wram::u16(kNextPlayer) = (player + kPlayerStep) & kPlayerMask;
}

}  // namespace core

// Hook adapter: C0:0CAA. A is the next player's offset, X where the number went, Y the number.
extern "C" void Core_RandomNextFrame(void) {
    core::Random::next_frame();
    const uint16_t next = wram::u16(core::kNextPlayer);
    const uint16_t player = (next - core::kPlayerStep) & core::kPlayerMask;
    dead_scratch_poison(DEAD_RANDOM);
    g_cpu->a = next;
    g_cpu->x = uint16_t(player + core::kPlayerRandom);
    g_cpu->y = wram::u16(wram::addr::RandomWord);
    SetNZ16(next);
    SetFlag(FC, 0);
    SetFlag(FV, 0);
    Ret_RTL();
}
