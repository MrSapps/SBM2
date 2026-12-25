// A bomb thrown by an object that lets it last (docs/restructure-plan.md, batch C).
//
// Replaces C1:0734.
#pragma once

namespace bombs {

class LastingThrow {
public:
    // C1:0734  In a battle, when the thrower (the current object, [$6A]) has the lasting bit in its status, the
    // bomb it threw ([$7C]) is given a fuse of $38 ticks at least.
    static void keep_fuse();
};

}  // namespace bombs

// Hook-table adapter (game.c).
extern "C" void LastingThrow_KeepFuse(void);
