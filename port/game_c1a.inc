/* Routines translated by the c1a work item (see docs/port-parallel.md, round 2).
 * Included by game.c after the shared helpers. */

/* C1:0156 / C1:0143  Remember the object's pixel position in $7E5C2A-30. */
static void sub_C10156(void)
{
    ram16_set(0x7E5C2E, obj_r(0x1A));
    ram16_set(0x7E5C30, obj_r(0x18));
    g_cpu->y = 0x18; g_cpu->a = obj_r(0x18); SetNZ16(g_cpu->a);
    Ret_RTL();
}

/* C1:278C  First free ($7F2000 + $100 n, n < 40) bomb slot -> $7C; carry set
 * when none. */
static void AllocBombSlot(void)
{
    ram8_set(0x7C, 0x00); ram8_set(0x7D, 0x20); ram8_set(0x7E, 0x7F);
    fv = GetFlag(FV);
    uint16_t x = 0x28;
    int none = 0;
    for (;;) {
        if ((int16_t)ind16(0x7C, 0) >= 0) break;
        ram16_set(0x7C, adc16(ram16(0x7C), 0x100, 0));
        if (--x == 0) { none = 1; break; }
    }
    g_cpu->a = none ? ram16(0x7C) : ind16(0x7C, 0);
    g_cpu->x = none ? 0 : x;
    SetFlag(FC, none);
    SetFlag(FV, fv);
    Ret_RTL();
}

/* ---- menu task handlers (CC bank). Each runs once per frame from
 * the task pointer at $7F0000,x (X = task index, 16 bit). ---- */

   /* jsl AnimDrawFrame */

/* The mechanically generated hooks gen_xxxxxx (HOOKS_C1A_GEN), translated from the ROM at
 * build time by tools/sbm2/gen_c1a.py; not kept in git. */
#include "game_c1a_gen.inc"

#define HOOKS_C1A \
    HOOKS_C1A_GEN \
    { 0xC10156, "sub_C10156", sub_C10156, FM | FX, 0, 0 }, \
    { 0xC1278C, "AllocBombSlot", AllocBombSlot, FM | FX, 0, 0 }, \
