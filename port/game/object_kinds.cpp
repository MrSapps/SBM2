// The dispatch by kind: see object_kinds.hpp.
#include "object_kinds.hpp"

#include "dead_scratch.h"
#include "player.hpp"
#include "thrown.hpp"

namespace object_kinds {
namespace {
constexpr uint16_t kSpecialKind = 0x0080;         // one with a routine of its own
constexpr uint16_t kGroup = 0x0F00;
constexpr uint16_t kPlayerGroup = 0x0000, kBombGroup = 0x0100, kItemGroup = 0x0200, kBlockGroup = 0x0300;
}  // namespace

void update_by_kind(Object o) {
    const uint16_t state = o.u16(Object::State), kind = o.u16(Object::Kind);
    if (!(state & player::state::Live) || (state & player::state::Dying) || (kind & kSpecialKind)) return;
    switch (kind & kGroup) {
    case kPlayerGroup: player::Player(o.ptr()).leave_solid_cell(player::Arena::Battle); break;
    case kBombGroup: thrown::Thrown(o).update(); break;
    case kItemGroup: thrown::Thrown(o).update_debris(); break;
    case kBlockGroup: thrown::Thrown(o).slide_block(); break;
    default: break;
    }
}

void update_in_stage(Object o) {
    player::Player(o.ptr()).update(player::Arena::Stage);
    update_by_kind(o);
    o.choose_animation();
    o.wrap();
    o.animate();
}

}  // namespace object_kinds

// C0:8230 with the object in [$6A]; the update loops take no registers from it.
extern "C" void ObjectKinds_Update(void) {
    const Object o(wram::u16(0x6A));
    const bool player = !(o.u16(Object::Kind) & 0xFF00);
    object_kinds::update_by_kind(o);
    dead_scratch_poison(player ? DEAD_PUSHED_OFF : DEAD_MOVING_BOMB);
    SetM8(0);
    Ret_RTL();
}
