/* Dead scratch: working bytes the original routines write as temporaries and that no remaining code reads
 * (docs/restructure-plan.md, rule 6). The C++ keeps such values in locals; the checkers (sbm2 --check,
 * hybrid's frame compare and per-call compare) skip these ranges. Real game state stays compared exactly.
 *
 * Proof: with SBM2_POISON=1 the checkers overwrite every range with $A5 after each frame of the native
 * machine. If any code read one of them before writing it, the run would leave the interpreter's.
 * SBM2_SCRATCHLOG=1 (hook.c) lists which low-RAM bytes each hook leaves different, to find candidates. */
#ifndef DEAD_SCRATCH_H
#define DEAD_SCRATCH_H
#include <stdint.h>

typedef struct DeadRange {
    uint16_t lo, hi;         /* WRAM offsets, inclusive */
    const char *why;
} DeadRange;

#ifdef __cplusplus
extern "C" {
#endif
/* 1 if WRAM offset `off` is in a dead range. */
int dead_scratch(uint32_t off);
/* SBM2_POISON=1: fill every range with $A5, at the end of a frame; `pc` is where the program waits. */
void dead_scratch_poison(uint8_t *wram, uint32_t pc);
#ifdef __cplusplus
}
#endif
#endif
