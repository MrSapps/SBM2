/* Dead scratch ranges (port/dead_scratch.h). Included by game.c. */
#include "dead_scratch.h"
#include <stdlib.h>
#include <string.h>

/* Candidates come from SBM2_SCRATCHLOG over the battle scripts and replays; a range stays only
 * while the SBM2_POISON runs of all six replays still match the interpreter. The owner module's
 * adapter poisons its ranges as it returns. */
const DeadRange g_dead_scratch[] = {
    /* bombs (bombs.cpp: update_all, the blast code, the barrel) */
    { 0x1C, 0x1F, DEAD_BOMBS,  "bomb list index and slot counter of C0:E0AA / DEEE; every caller sets its own loop counters" },
    { 0x48, 0x4B, DEAD_BOMBS,  "opposite flame list and the item's graphics cell while a blast is resolved (C0:EAA7-ED42)" },
    { 0x4C, 0x4F, DEAD_BOMBS,  "the flame entry's cell and the entries-left counter of the blast loops" },
    { 0x5C, 0x5F, DEAD_BOMBS,  "cell step and cell of the flame entry (read only by the panel and push block routines)" },
    { 0x6A, 0x72, DEAD_BOMBS,  "the bomb being updated, the flame entry pointers and the owner pointer" },
    { 0x7C, 0x7E, DEAD_BOMBS,  "the small bomb the barrel places (C1:2736)" },
    { 0x7F, 0x84, DEAD_BOMBS,  "the animation table pointer and the bomb being painted (C0:E174, E980)" },
    { 0x40, 0x45, DEAD_BOMBS,  "target cell and pixel centre of the push block (C1:2811)" },
    { 0x85, 0x87, DEAD_BOMBS,  "the object the push block code allocates (C1:2EC4)" },
    { 0x97, 0x99, DEAD_BOMBS,  "slot record pointer of the magnet turn (C1:46E9)" },
    { 0x5D84, 0x5D89, DEAD_BOMBS, "centre cell, graphics index and attribute of the barrel blast (C1:26AA), read only by that routine" },
    /* BlastExtend* (Bomb::extend) */
    { 0x40, 0x43, DEAD_EXTEND, "previous graphics index and cell of the blast being extended (C0:323F-3423)" },
    { 0x4E, 0x4F, DEAD_EXTEND, "entries-left counter" },
    { 0x79, 0x7B, DEAD_EXTEND, "pointer to the last entry written and the saved +$7E byte" },
    /* magnets (magnet.cpp) */
    { 0x20, 0x20, DEAD_MAGNET, "slots left of the free object search (C1:2EC4)" },
    { 0x40, 0x45, DEAD_MAGNET, "scan counter and the pixel centre of a cell (C0:EE1C)" },
    { 0x5C, 0x5F, DEAD_MAGNET, "scan counter and the turn's graphics (C1:46E9)" },
    { 0x7F, 0x81, DEAD_MAGNET, "the free object search pointer" },
    { 0x85, 0x87, DEAD_MAGNET, "the object just found (C1:2EC4 leaves it for its caller; the carrier code is the only one)" },
    { 0x8E, 0x99, DEAD_MAGNET, "bomb and object pointers of the pull and catch routines, the slot record (C1:4579-46E9)" },
    /* objects (objects.cpp) */
    { 0x4A, 0x4D, DEAD_OBJECTS, "the pixel position handed to the map lookup (C0:BFE2)" },
    { 0x4E, 0x4F, DEAD_OBJECTS, "the map index it works out" },
    { 0x5E, 0x5F, DEAD_OBJECTS, "the tile it read (C0:BEA6)" },
    /* player motion (player_motion.cpp) */
    { 0x40, 0x43, DEAD_MOTION, "the speed left after a slide step (C0:C388-C4D9)" },
    { 0x4A, 0x4B, DEAD_MOTION, "the pad word (C0:C2CE)" },
    { 0x4E, 0x4F, DEAD_MOTION, "the pad bits of one axis (C0:C139, C1E3)" },
    /* thrown bombs (thrown.cpp, Object::spawn_from, Player::pick_up_bomb) */
    { 0x20, 0x20, DEAD_THROWN, "slots left of the effect slot search (C0:2F1B)" },
    { 0x46, 0x47, DEAD_THROWN, "the animation step (C0:21DC)" },
    { 0x70, 0x78, DEAD_THROWN, "the record pointer, the new object and the animation tables (C0:2196-21DC, 2F1B)" },
    { 0x7C, 0x7E, DEAD_THROWN, "the frame pointer of the animation (C0:21B0)" },
    { 0x82, 0x84, DEAD_THROWN, "the bomb whose blast mark is cleared (C0:E2F7)" },
    { 0x5BFE, 0x5C00, DEAD_THROWN, "the object pointer C0:2F1B keeps for C0:2F0A" },
    { 0x5C08, 0x5C0C, DEAD_THROWN, "the path pointer bytes of C0:2C03, copied on at once" },
    /* stage (stage.cpp: the cell search) */
    { 0x46, 0x4F, DEAD_STAGE, "pixel position, cell and graphics index of the cell search's last look (C0:37E2, 3778)" },
    { 0x40, 0x41, DEAD_STAGE_CELLS, "the cell counter of the map builders (C0:F6E5, C1:2139); not the decoders': UnpackRuns's caller counts VRAM addresses in $40" },
    { 0x42, 0x45, DEAD_STAGE_SETUP, "graphics map offsets and the run marker of the decoders (C0:F6E5, F2A0, 2024, CC:7D95)" },
    { 0x46, 0x49, DEAD_STAGE_SETUP, "row and word counters of the run decoders (C0:F2A0, 2024, CC:7D95); $4A and $4E are the callers'" },
    { 0x79, 0x7B, DEAD_STAGE_SETUP, "the tileset's graphics table pointer (C0:F6E5)" },
    { 0x58, 0x5F, DEAD_STAGE, "its row / column counters" },
    /* the tile lookup the C callers take as a value (stage.cpp: Stage_TileUnder) */
    { 0x4E, 0x4F, DEAD_TILE_LOOKUP,   "the map index C0:BFE2 leaves; its callers use the returned cell and tile" },
    /* player (player.cpp: bomb button) */
    { 0x1E, 0x1F, DEAD_PLAYER, "bomb list index of the check for a bomb under the player ($1C is the caller's object loop: not ours)" },
    { 0x5A, 0x5F, DEAD_PLAYER, "special cell list index, object list index, the player's cell" },
    { 0x6D, 0x6F, DEAD_PLAYER, "object pointer of the object-on-cell check" },
    { 0x79, 0x7E, DEAD_PLAYER, "the new bomb (C0:34C0 BombPlace) and what its blast extension leaves" },
    { 0x40, 0x43, DEAD_PLAYER, "what the blast extension leaves" },
    { 0x4E, 0x4F, DEAD_PLAYER, "entries-left counter of the blast extension" },
    { 0x97, 0x99, DEAD_PLAYER, "the Louie's object while it takes the hit (C1:2A3F)" },
    { 0x40, 0x45, DEAD_PLAYER, "the pixel centre of the cell a hazard puts the player in (C0:456D)" },
    /* sound (sound.cpp: the SPC upload, C3:A303 / A385) */
    { 0x08, 0x0D, DEAD_SOUND,  "transfer counter, block length and stream pointer of the upload (C3:A5CE, A647)" },
    { 0x70, 0x78, DEAD_SOUND,  "the pack list pointer the upload walks and the copies of the data pointer (C3:A385)" },
    /* scenes (scenes.cpp: the password screen) */
    { 0x40, 0x43, DEAD_SCENES, "the draw's tile word and slot counter (CC:1ABA, 1BD7)" },
    { 0x6A, 0x6C, DEAD_SCENES, "the value and limit pointers of the option rows (CC:6563, 66E0, 689B)" },
    { 0x7F, 0x80, DEAD_SCENES, "the row flag pointer of the option rows" },
    { 0x6D, 0x6E, DEAD_SCENES, "the digit cell the draw and the spinner point at (table CC:1A90)" },
    { 0x73, 0x78, DEAD_SCENES, "the cell table pointer, the code table pointer and the VRAM table pointer (CC:1AA0, 1926)" },
    { 0x7C, 0x7E, DEAD_SCENES, "the tile table pointer of the digit draw (CC:1AA0)" },
    /* bosses (bosses.cpp: the sun) */
    { 0x40, 0x43, DEAD_BOSSES, "speed / spark mask / priority and the draw offsets handed to the boss routines (C:E73D, E36E, E655)" },
    { 0x6A, 0x6F, DEAD_BOSSES, "the child's code pointer and the box the checks take" },
    { 0x70, 0x72, DEAD_BOSSES, "the flame sense list and the record a spawned child got" },
    { 0x76, 0x7B, DEAD_BOSSES, "the hurt phase's flame and bomb lists" },
    /* the routines every boss calls (bosses.cpp); each adapter poisons only what its routine wrote,
     * the callers keep other values in the same bytes (the spark spawn reads $48/$4A it set) */
    { 0x44, 0x45, DEAD_BOSS_CHILD, "the record a new child was linked in front of (C:E655)" },
    { 0x46, 0x4D, DEAD_BOSS_FLAME, "the cell, tile and pixel position of the sense point (C:A266, A2C4)" },
    { 0x46, 0x47, DEAD_BOSS_BOX, "the last compare value of the box test (C:A573, 9775)" },
    { 0x73, 0x75, DEAD_BOSS_HURT, "the palette script record the hurt flash hands to C:E3D0" },
    { 0x42, 0x45, DEAD_BOSS_SETUP, "the counters of the tile decompression (C:E446) of the boss setups (C:97F0, A9EE, BE05, C63D) and of the scene picture (C:E32E)" },
    { 0x48, 0x49, DEAD_BOSS_SETUP, "the run counter of the same" },
    { 0x6A, 0x6F, DEAD_BOSS_SETUP, "the decompression's output pointer, the tile source pointer and the last child's code pointer" },
    { 0x70, 0x78, DEAD_BOSS_SETUP, "the colour copies' pointers, the scene map pointers and the last child's record" },
    /* enemies (enemies.cpp, objects.cpp: the walker core) */
    { 0x52, 0x53, DEAD_ENEMIES, "centre tolerance of the near-centre test (C1:6315, 6366)" },
    { 0x5E, 0x5F, DEAD_ENEMY_CELL, "the random direction pick (C1:6466), the harmless-type scan (C1:5624)" },
    { 0x22, 0x23, DEAD_CONTACT, "the list position of the enemy-on-cell scan (C1:558E)" },
    { 0x97, 0x99, DEAD_CONTACT, "the pointer to the object the scan looks at (C1:558E)" },
    { 0x20, 0x21, DEAD_ALLOC, "the slot count of the free-object search (C1:2EC4)" },
    { 0x7F, 0x81, DEAD_ALLOC, "the slot pointer of the free-object search (C1:2EC4)" },
    { 0x85, 0x87, DEAD_ALLOC, "the free object it found (C1:2EC4)" },
    { 0x40, 0x42, DEAD_DROP, "the tile table pointer of a dropped carried object (C1:525E)" },
    { 0x58, 0x59, DEAD_DROP, "the heading of a dropped carried object (C1:525E)" },
    { 0x7F, 0x81, DEAD_DISPATCH, "the jump vector of the type routine (C1:61E8)" },
    { 0x40, 0x45, DEAD_CHASE, "the cell and its centre of a chaser's step, detour and turns (C1:8843-8EA9); not the probed cell ($46, LastCellTested: real state, C1:64D6 reads it)" },
    { 0x40, 0x45, DEAD_WALK, "the cell and its pixel centre of a walker's step (C1:77AD, 8074, 9BFB via C0:EE1C), the neighbour scan's cell (C1:6571), a look's step, cell and range (C1:8AF9): left by the native type routines unwritten" },
    { 0x50, 0x51, DEAD_SIGHT, "the direction a look for the player noted (C1:8AF9, 9325-942A): only the routine that looked reads it" },
};
const int g_ndead_scratch = sizeof g_dead_scratch / sizeof g_dead_scratch[0];

static uint8_t s_dead_mask[0x20000];
static int s_dead_ready;

int dead_scratch(uint32_t off)
{
    if (!s_dead_ready) {
        for (int i = 0; i < g_ndead_scratch; i++)
            for (uint32_t a = g_dead_scratch[i].lo; a <= g_dead_scratch[i].hi; a++) s_dead_mask[a] = 1;
        s_dead_ready = 1;
    }
    return off < 0x20000 && s_dead_mask[off];
}

void dead_scratch_poison(int owner)
{
    static int on = -1;
    static unsigned long mask = ~0ul;       /* SBM2_POISON_MASK=hex: only the owners with their bit set (to find a live range) */
    if (on < 0) {
        const char *e = getenv("SBM2_POISON"), *m = getenv("SBM2_POISON_MASK");
        on = e && *e == '1';
        if (m && *m) mask = strtoul(m, 0, 16);
    }
    if (!on || !(mask >> owner & 1)) return;
    for (int i = 0; i < g_ndead_scratch; i++)
        if (g_dead_scratch[i].owner == owner)
            for (uint32_t a = g_dead_scratch[i].lo; a <= g_dead_scratch[i].hi; a++) g_ram[a] = 0xA5;
}
