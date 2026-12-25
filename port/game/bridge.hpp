// Calls from a module into game code that is not converted yet (docs/restructure-plan.md, rule 4).
// The old register contract lives only here. Each bridge names the module that removes it; the
// list only shrinks.
#pragma once
#include <cstdint>

#include "wram.hpp"

namespace bridge {

// The routines below take the object they work on in [$6A] (bank $7E in [$6C]).
inline void set_current_object(uint16_t p) {
    wram::u16(0x6A) = p;
    wram::u8(0x6C) = 0x7E;
}

// TODO(objects): C1:5383  The update of an object that is not an enemy.
inline void update_other_object(uint16_t p, uint16_t index) {
    set_current_object(p);
    g_cpu->x = index;
    g_cpu->y = 0x7E;
    CallLong(0xC15383);
}

// TODO(player): C0:986A  The player picks up the item on its cell.
inline void pick_up_items(uint16_t player) {
    set_current_object(player);
    CallLong(0xC0986A);
}

// TODO(stage): C0:97A0  In a battle a dead player's items go back onto the field.
inline void give_back_items(uint16_t player) {
    set_current_object(player);
    CallLong(0xC097A0);
}

}  // namespace bridge
