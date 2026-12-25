// The clock's warning object of a stage: when the time left reaches 0:38 an object crosses the screen, and
// once it has moved far enough it is let go (docs/restructure-plan.md, batch C).
//
// Replaces C1:0B76 (the check, with the object's making at 0BCC) and C1:0C3C (its frame).
#pragma once

namespace stage {

class HurryUp {
public:
    // C1:0B76  At 0:38 on the clock (outside the stages that skip it) the object is made, the warning
    // is marked as begun and its sound plays.
    static void check();
    // C1:0C3C  A frame: before the warning it is the check; after, the object moves until it is off
    // screen, which ends the warning.
    static void tick();
};

}  // namespace stage

// Hook-table adapters (game.c).
extern "C" {
void HurryUp_Check(void);
void HurryUp_Tick(void);
}
