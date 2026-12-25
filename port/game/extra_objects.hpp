// The extra objects of a stage ($7EF000, 16 slots): the ones in use are listed and run each frame
// (docs/restructure-plan.md, batch C).
//
// Replaces C1:0C73 (the list) and C1:0CAF (the run).
#pragma once

namespace stage {

class ExtraObjects {
public:
    // C1:0C73  The slots whose state has bit 15 set are listed in $7E2820, ended by $FFFF.
    static void list();
    // C1:0CAF  Every listed object: one whose animation timer says $0FFF is switched off, the others
    // start, animate and draw.
    static void run();
};

}  // namespace stage

// Hook-table adapters (game.c).
extern "C" {
void ExtraObjects_List(void);
void ExtraObjects_Run(void);
}
