/* Routines translated by the stage work item (see docs/port-parallel.md).
 * Functions first, then a macro listing the hook table entries. */

#define ST_STAGE 0x1A   /* CurrentStage, direct page */

/* lda [$6A],y into A (updates Y and N/Z as the original does). */
static uint16_t st_adc(uint16_t a, uint16_t b);

/* C1:7000 as a hook (the helper in game.c has no return): X = 0, Y = $100, A = 0. */
static void ObjectClearHook(void)
{
    Cpu *c = g_cpu;
    ObjectClear();
    c->x = 0; c->y = 0x100; c->a = 0;
    SetNZ16(0);
    Ret_RTL();
}

/* C1:0E6C  Stage-clear screen per frame: clears OAM, points [$6A] at the
 * object $7E8500 and runs its timer, path and drawing. */
static void sub_C10E6C(void)
{
    CallLong(0xC020FA);          /* ClearOamBuffer */
    ram8_set(0x6A, 0); ram8_set(0x6B, 0x85); ram8_set(0x6C, 0x7E);
    CallLong(0xC14E82);
    CallLong(0xC153D4);
    CallLong(0xC14DBB);
    Ret_RTL();
}

/* C1:0D73  Stage-clear screen (scene $F): the object $7E8510 rises; flags in
 * $7E85C0 (bit 0 climbing started, bit 1 waited, bit 2 off screen). */
/* clc; adc #b on the live A = a: result in A, N/Z/C/V set. */
static uint16_t st_adc(uint16_t a, uint16_t b)
{
    uint16_t r = adc16(a, b, 0);
    xlda(r);
    SetFlag(FC, fc); SetFlag(FV, fv);
    return r;
}

static void sub_C10D73(void)
{
    uint16_t a = ram8(0x30) & 0x0F;
    xlda(a); xcmp(a, 0x0F);
    if (a != 0x0F) { Ret_RTL(); return; }
    a = ram16(0x7E85C0); xlda(a); xbit(a, 2);
    int goto_c8 = (a & 2) != 0;
    if (!goto_c8) {
        xbit(a, 1);
        if (a & 1) {
            a = ram16(0x7E85C2) + 1; xlda(a);
            ram16_set(0x7E85C2, a);
            xcmp(a, 0x80);
            if (a < 0x80) { Ret_RTL(); return; }
            a = ram16(0x7E85C0); xlda(a);
            a |= 2; xlda(a);
            ram16_set(0x7E85C0, a);
        } else {
            a = ram16(0x7E8510); xlda(a);
            a = st_adc(a, 0xFFF0);
            ram16_set(0x7E8510, a);
            xcmp(a, 0x83);
            if (a >= 0x83) { Ret_RTL(); return; }
            a = ram16(0x7E85C0); xlda(a);
            a |= 1; xlda(a);
            ram16_set(0x7E85C0, a);
            Ret_RTL();
            return;
        }
    }
    a = ram16(0x7E8510); xlda(a);
    a = st_adc(a, 0xFFF0);
    ram16_set(0x7E8510, a);
    a &= 0x01F0; xlda(a);
    xcmp(a, 0x01A0);
    if (a != 0x01A0) { Ret_RTL(); return; }
    a = ram16(0x7E85C0); xlda(a);
    a |= 4; xlda(a);
    ram16_set(0x7E85C0, a);
    Ret_RTL();
}

/* C1:0EC8  Clears the palette buffer ($7E2420, $200 bytes) and loads 16
 * colours from C1:D886 into $7E2520. */
static void sub_C10EC8(void)
{
    Cpu *c = g_cpu;
    for (int i = 0; i < 0x100; i++) ram16_set(0x7E2420 + 2 * i, 0);
    uint16_t w = 0;
    for (int i = 0; i < 16; i++) {
        w = PeekLong16(0xC1D886 + 2 * i);
        ram16_set(0x7E2520 + 2 * i, w);
    }
    c->a = w; c->x = 0x20; c->y = 0;
    SetNZ16(0);
    Ret_RTL();
}

#define HOOKS_STAGE \
    { 0xC10EC8, "sub_C10EC8", sub_C10EC8, FM | FX, 0, 0 }, \
    { 0xC10E6C, "sub_C10E6C", sub_C10E6C, FM | FX, 0, IGN_REGS | IGN_C | IGN_V }, \
    { 0xC10D73, "sub_C10D73", sub_C10D73, FM | FX, 0, 0 }, \
    { 0xC17000, "ObjectClearHook", ObjectClearHook, FM | FX, 0, 0 }, \
    { 0xC15518, "PlayerEnemyContact", Enemy_PlayerContact, FM | FX, 0, 0 },
