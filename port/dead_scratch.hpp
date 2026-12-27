// Memory that the original's routines left something in and that nothing reads: the hash of all memory (sbm2 --check)
// leaves it out. With SBM2_POISON=1 it is overwritten after each frame: a run that still comes out right proves it.
#pragma once
#include <cstdint>

bool dead_scratch(uint32_t offset);
void dump_memory(const uint8_t *memory);
void dead_scratch_poison(uint8_t *memory);
