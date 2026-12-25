// The animated background tiles of a stage (docs/restructure-plan.md, batch C): a list of records at $7E2BF0,
// each a picture that changes every few frames. A change is sent to VRAM during the NMI, one a frame.
//
// Replaces C1:334B (every frame), 3367 (the records count down), 340A (the next picture to send), 3547 (the
// list emptied), 355A, 3517 (the lists loaded) and 348D (the NMI's two copies).
#pragma once
#include <cstdint>

namespace stage {

class TileAnimation {
public:
    // C1:334B  The next picture due is made ready to send; when none is, the records count down.
    static void update();
    // C1:3367  Every record that is not held counts down; on 0 it reloads, is marked due and steps to its next
    // picture (a loop marker among them sends it back to the first, finishing a fuse record's job).
    static void tick();
    // C1:340A  The first record that is due is made ready to send (its picture's address, the VRAM place) and
    // no longer due. False when none is.
    static bool prepare_next();
    // C1:3547  The list is emptied.
    static void clear();
    // C1:355A, 3517  The list of a stage's world (the boss's level has its own), or of a battle's arena.
    static void load_for_stage();
    static void load_for_battle();
    // C1:348D  In the NMI: the picture made ready goes to VRAM, in two parts ($40 bytes at the place and at
    // $100 words on).
    static void send();

private:
    static void load(uint32_t source);
};

}  // namespace stage

// Hook-table adapters (game.c).
extern "C" {
void TileAnimation_Update(void);
void TileAnimation_Tick(void);
void TileAnimation_PrepareNext(void);
void TileAnimation_Clear(void);
void TileAnimation_Send(void);
}
