// The clock's warning object of a stage: when the time left reaches 0:38 an object crosses the screen, and
// once it has moved far enough it is let go (docs/restructure-plan.md, batch C).
#pragma once

namespace stage {

class HurryUp {
public:
    // At 0:38 on the clock (outside the stages that skip it) the object is made, the warning
    // is marked as begun and its sound plays.
    static void check();
    // A frame: before the warning it is the check; after, the object moves until it is off
    // screen, which ends the warning.
    static void tick();
};

}  // namespace stage
