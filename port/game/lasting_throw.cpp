// A bomb thrown by an object that lets it last: see lasting_throw.hpp.
#include "lasting_throw.hpp"

#include "bombs.hpp"
#include "objects.hpp"
#include "tiles.hpp"
#include "wram.hpp"

extern "C" {
#include "hook.h"
}

namespace bombs {
namespace {

constexpr uint32_t kThrower = 0x6A, kBomb = 0x7C;
constexpr uint16_t kLastingBit = 0x0010;   // Object::Status
constexpr uint8_t kLeastFuse = 0x38;

}  // namespace

void LastingThrow::keep_fuse() {
    if (!(wram::u16(wram::addr::GameModeFlags) & game_mode::Battle)) return;
    if (!(Object(wram::u16(kThrower)).u16(Object::Status) & kLastingBit)) return;
    const Bomb bomb(wram::u16(kBomb));
    if (bomb.fuse() < kLeastFuse) bomb.fuse() = kLeastFuse;
}

}  // namespace bombs

extern "C" {
void LastingThrow_KeepFuse(void) { bombs::LastingThrow::keep_fuse(); Ret_RTL(); }
}
