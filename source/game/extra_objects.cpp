// The extra objects: see extra_objects.hpp.
#include "extra_objects.hpp"

#include <iterator>

#include "objects.hpp"
#include "sprites.hpp"
#include "state.hpp"
#include "shared_constants.hpp"

namespace stage {
namespace {

constexpr uint16_t kFirst = 0xF000, kStep = 0x100, kInUse = 0x8000;

}  // namespace

void ExtraObjects::run() {
    for (int i = 0; i < int(std::size(g_state->objects.extra)); i++) {
        const Object o(uint16_t(kFirst + i * kStep));
        if (!(o->state & kInUse)) continue;
        if (o->timer == kAnimationOver) {
            o->state = 0;
            continue;
        }
        o.restart_own_animation();
        o.animate_own();
        sprites::draw_enemy(o);
    }
}

}  // namespace stage
