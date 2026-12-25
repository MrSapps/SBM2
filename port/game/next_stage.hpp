// The stage the game goes on to (docs/restructure-plan.md, batch C).
//
// Replaces C1:27B2.
#pragma once

namespace stage {

class NextStage {
public:
    // C1:27B2  CurrentStage (world << 4 | stage) moves on by one; past the eighth stage of a world it is the
    // next world's first, and from the fifth world's on it is $60.
    static void advance();
};

}  // namespace stage

// Hook-table adapter (game.c).
extern "C" void NextStage_Advance(void);
