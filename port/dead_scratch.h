/* Dead scratch: direct-page working bytes the original routines write as temporaries and that no
 * remaining code reads after a native module has finished with them (docs/restructure-plan.md,
 * rule 6). The modules keep such values in locals and do not write them; the checkers (sbm2
 * --check hash, hybrid frame compare and the per-hook shadow compare) skip these ranges. Real
 * game state stays compared exactly.
 *
 * Every range names the module that stops writing it and says why it is dead.
 *
 * Proof, per module: with SBM2_POISON=1 the module's adapter overwrites its ranges with $A5 as it
 * returns; if any later code read one of them, the replays would diverge from the interpreter
 * (sbm2 --check, hybrid -c). Run on R4, R1, R3 and the battle scripts before a range is added.
 * SBM2_SCRATCHLOG=1 (hook.c) lists which low-RAM bytes each hook leaves different, to find
 * candidates. */
#ifndef DEAD_SCRATCH_H
#define DEAD_SCRATCH_H
#include <stdint.h>

enum DeadOwner { DEAD_BOMBS, DEAD_EXTEND, DEAD_MAGNET, DEAD_PLAYER, DEAD_OBJECTS, DEAD_MOTION, DEAD_SOUND, DEAD_THROWN, DEAD_BOSSES, DEAD_STAGE, DEAD_SCENES, DEAD_ENEMIES, DEAD_CONTACT, DEAD_DISPATCH, DEAD_ALLOC, DEAD_DROP, DEAD_STAGE_SETUP, DEAD_STAGE_CELLS,
                 DEAD_BOSS_CHILD, DEAD_BOSS_FLAME, DEAD_BOSS_BOX, DEAD_BOSS_HURT, DEAD_BOSS_SETUP, DEAD_CHASE, DEAD_ENEMY_CELL, DEAD_WALK, DEAD_SIGHT, DEAD_TILE_LOOKUP, DEAD_PALETTE, DEAD_SCREEN, DEAD_SCROLL, DEAD_PADS, DEAD_RANDOM, DEAD_MATCH, DEAD_SPRITES, DEAD_DRAW_ORDER,
                 DEAD_HEADING, DEAD_OBJECT_CELL, DEAD_ANIMATION, DEAD_START_ANIMATION, DEAD_OBJECT_LIST, DEAD_STAGE_OBJECTS, DEAD_PLAIN_TYPES, DEAD_BLOCKS, DEAD_BOMB_BUTTONS, DEAD_BLAST_CLEAR, DEAD_MOVING_BOMB, DEAD_ITEM_LOSS, DEAD_HUD_SPLIT, DEAD_HUD_WORDS, DEAD_PLAYER_UPDATE, DEAD_FIELD_ITEMS, DEAD_PUSHED_OFF, DEAD_SPRING, DEAD_STAGE_WORLD, DEAD_BATTLE_ARENA, DEAD_PLAYER_ARENA, DEAD_CROWD, DEAD_COMPUTER_PLAYER, DEAD_BATTLE_FRAME, DEAD_STAGE_ITEMS, DEAD_STAGE_START, DEAD_STAGE_SPAWN, DEAD_PAUSE, DEAD_PALETTE_FADES, DEAD_SCENE_RANDOM, DEAD_MENU_DRAW, DEAD_MENU_LISTS, DEAD_MENU_PADS, DEAD_SCENE_GRAPHICS, DEAD_N };

typedef struct DeadRange {
    uint16_t lo, hi;         /* direct page offsets, inclusive */
    int owner;               /* DeadOwner */
    const char *why;
} DeadRange;

#ifdef __cplusplus
extern "C" {
#endif
extern const DeadRange g_dead_scratch[];
extern const int g_ndead_scratch;

/* 1 if WRAM offset `off` is in a dead range. */
int dead_scratch(uint32_t off);
/* SBM2_POISON=1: fill the ranges of one module with $A5 (call as its adapter returns). */
void dead_scratch_poison(int owner);
#ifdef __cplusplus
}
#endif
#endif
