/* Routines translated by the stage work item (see docs/port-parallel.md).
 * Functions first, then a macro listing the hook table entries. */

#define ST_STAGE 0x1A   /* CurrentStage, direct page */

/* lda [$6A],y into A (updates Y and N/Z as the original does). */

/* C1:7000 as a hook (the helper in game.c has no return): X = 0, Y = $100, A = 0. */
static void ObjectClearHook(void)
{
    Cpu *c = g_cpu;
    ObjectClear();
    c->x = 0; c->y = 0x100; c->a = 0;
    SetNZ16(0);
    Ret_RTL();
}

/* C1:0D73  Stage-clear screen (scene $F): the object $7E8510 rises; flags in
 * $7E85C0 (bit 0 climbing started, bit 1 waited, bit 2 off screen). */

#define HOOKS_STAGE \
    { 0xC17000, "ObjectClearHook", ObjectClearHook, FM | FX, 0, 0 }, \
    { 0xC15518, "PlayerEnemyContact", Enemy_PlayerContact, FM | FX, 0, 0 },
