// The extra objects: see extra_objects.hpp.
#include "extra_objects.hpp"

#include "objects.hpp"
#include "sprites.hpp"
#include "wram.hpp"

extern "C" {
#include "hook.h"
}

namespace stage {
namespace {

constexpr uint32_t kSlots = 0x7EF000, kList = 0x7E2820;
constexpr uint16_t kSlotCount = 16, kSlotBytes = 0x100, kEnd = 0xFFFF, kInUse = 0x8000;
constexpr uint32_t kObjectState = 0x00, kTimer = 0x0C;
constexpr uint16_t kAnimationOver = 0x0FFF;

// The routines each object is given (they read the current object, $6A and its bank $6C).
constexpr uint32_t kCurrentObject = 0x6A, kObjectBank = 0x6C, kListIndex = 0x1C;
constexpr uint8_t kBank = 0x7E;

}  // namespace

void ExtraObjects::list() {
    wram::u16(kList) = kEnd;
    wram::u8(kObjectBank) = kBank;
    uint32_t put = kList;
    for (uint16_t slot = 0; slot < kSlotCount; slot++) {
        const uint16_t object = uint16_t(kSlots + slot * kSlotBytes);
        if (!(wram::u16(0x7E0000u + object + kObjectState) & kInUse)) continue;
        wram::u16(put) = object;
        wram::u16(put + 2) = kEnd;
        put += 2;
    }
    wram::u16(kCurrentObject) = uint16_t(kSlots + kSlotCount * kSlotBytes);
}

void ExtraObjects::run() {
    list();
    // (the callees may touch the loop's index: it is read back each time round)
    for (wram::u16(kListIndex) = 0;; wram::u16(kListIndex) = uint16_t(wram::u16(kListIndex) + 2)) {
        const uint16_t object = wram::u16(kList + wram::u16(kListIndex));
        if (object == kEnd) return;
        wram::u16(kCurrentObject) = object;
        if (wram::u16(0x7E0000u + object + kTimer) == kAnimationOver) {
            wram::u16(0x7E0000u + object + kObjectState) = 0;
        } else {
            const Object o(object);
            o.restart_own_animation();
            o.animate_own();
            sprites::draw_enemy(o);
        }
    }
}

}  // namespace stage

extern "C" {
void ExtraObjects_List(void) { stage::ExtraObjects::list(); Ret_RTL(); }
void ExtraObjects_Run(void) { stage::ExtraObjects::run(); Ret_RTL(); }
}
