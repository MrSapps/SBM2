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

}  // namespace bridge
