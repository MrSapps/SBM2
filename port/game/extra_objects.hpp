// The extra objects of a stage (16 slots): the ones in use are listed and run each frame
// (docs/restructure-plan.md, batch C).
#pragma once

namespace stage {

class ExtraObjects {
public:
    // Every listed object: one whose animation timer says 0x0FFF is switched off, the others
    // start, animate and draw.
    static void run();
};

}  // namespace stage
