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

}  // namespace

void ExtraObjects::list() {
    uint32_t put = kList;
    for (uint16_t slot = 0; slot < kSlotCount; slot++) {
        const uint16_t object = uint16_t(kSlots + slot * kSlotBytes);
        if (!(Object(object).u16(kObjectState) & kInUse)) continue;
        wram::u16(put) = object;
        put += 2;
    }
    wram::u16(put) = kEnd;
}

void ExtraObjects::run() {
    list();
    for (uint32_t at = kList; wram::u16(at) != kEnd; at += 2) {
        const Object o(wram::u16(at));
        if (o.u16(kTimer) == kAnimationOver) {
            o.u16(kObjectState) = 0;
            continue;
        }
        o.restart_own_animation();
        o.animate_own();
        sprites::draw_enemy(o);
    }
}

}  // namespace stage

extern "C" {
void ExtraObjects_List(void) { stage::ExtraObjects::list(); Ret_RTL(); }
void ExtraObjects_Run(void) { stage::ExtraObjects::run(); Ret_RTL(); }
}
