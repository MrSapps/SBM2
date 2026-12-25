/* Routines translated by the stage work item (see docs/port-parallel.md).
 * Functions first, then a macro listing the hook table entries. */

#define ST_STAGE 0x1A   /* CurrentStage, direct page */

/* lda [$6A],y into A (updates Y and N/Z as the original does). */
static uint16_t st_adc(uint16_t a, uint16_t b);
static uint16_t st_ldy(uint16_t y)
{
    Cpu *c = g_cpu;
    c->y = y;
    c->a = ind16(0x6A, y);
    SetNZ16(c->a);
    return c->a;
}

/* C1:210C  Collects up to 128 cells (scanning from 0, wrapping at $1000) whose
 * tile is 0 into the list $7FE100. */
static void sub_C1210C(void)
{
    uint16_t d40 = 0, d42 = 0, x = 0;
    for (;;) {
        x = d42 & 0xFFF;
        if (PeekLong16(TileMap + x) == 0) {
            ram16_set(0x7FE100 + d40, x);
            d40 += 2;
            if (d40 >= 0x100) break;
        }
        d42 += 2;
    }
    ram16_set(0x40, d40);
    ram16_set(0x42, d42);
    g_cpu->a = d40; g_cpu->x = d40 - 2; g_cpu->y = x;
    SetNZ16(d40 - 0x100);
    SetFlag(FC, 1);
    Ret_RTL();
}

/* Pause-button test for one pad: state byte $st (frame count of the press in
 * the low 5 bits, must be 1), raw pad word $joy, toggle bit `mask` of $7E5E36
 * (the held-start latch). Returns carry set when start was newly pressed. */
static void pause_pad(uint8_t st, uint8_t joy, uint16_t mask)
{
    Cpu *c = g_cpu;
    uint8_t lo = ram8(st) & 0x1F;
    uint16_t j, v;
    c->a = (c->a & 0xFF00) | lo;
    SetNZ8((uint8_t)(lo - 1));
    if (lo != 1) { SetFlag(FC, 0); Ret_RTL(); return; }
    j = ram16(joy);
    xlda(j); xcmp(j, 0xFFFF);
    if (j == 0xFFFF) { SetFlag(FC, 0); Ret_RTL(); return; }
    v = ram16(0x7E5E36); xlda(v); xbit(v, mask);
    xlda(j); xbit(j, 0x1000);
    if (v & mask) {
        if (j & 0x1000) { SetFlag(FC, 0); Ret_RTL(); return; }
    } else if (j & 0x1000) {
        v = ram16(0x7E5E36); xlda(v);
        v |= mask; xlda(v);
        ram16_set(0x7E5E36, v);
        SetFlag(FC, 1);
        Ret_RTL();
        return;
    }
    v = ram16(0x7E5E36); xlda(v);
    v &= ~mask; xlda(v);
    ram16_set(0x7E5E36, v);
    SetFlag(FC, 0);
    Ret_RTL();
}
static void sub_C10B2C(void) { pause_pad(0xCD, 0xC3, 0x80); }
static void sub_C10A04(void) { pause_pad(0xCE, 0xC5, 0x40); }
static void sub_C10A4E(void) { pause_pad(0xCF, 0xC7, 0x20); }
static void sub_C10A98(void) { pause_pad(0xD0, 0xC9, 0x10); }
static void sub_C10AE2(void) { pause_pad(0xD1, 0xCB, 0x08); }

/* C1:09C3  Start pressed on any pad toggles the pause latch bit 0 of $7E5E36
 * and queues sound $4D. */
static void sub_C109C3(void)
{
    Cpu *c = g_cpu;
    CallLong(0xC10B2C);
    if (GetFlag(FC)) goto toggle;
    CallLong(0xC10A04);
    if (GetFlag(FC)) goto toggle;
    {
        uint8_t c2 = ram8(0xC2);
        c->a = (c->a & 0xFF00) | c2;
        SetNZ8(c2); SetFlag(FZ, !(c2 & 0x40));
        if (!(c2 & 0x40)) { Ret_RTL(); return; }
    }
    CallLong(0xC10A4E);
    if (GetFlag(FC)) goto toggle;
    CallLong(0xC10A98);
    if (GetFlag(FC)) goto toggle;
    CallLong(0xC10AE2);
    if (GetFlag(FC)) goto toggle;
    Ret_RTL();
    return;
toggle:
    xlda(ram16(0x7E5E36));
    xlda(ram16(0x7E5E36) ^ 1);
    ram16_set(0x7E5E36, ram16(0x7E5E36) ^ 1);
    xlda(0x4D);
    ram16_set(0x40, 0x4D);
    ram16_set(0x42, 0);
    CallLong(0xC3A4B5);
    Ret_RTL();
}

/* C1:0971  Per-frame pause handling (only in stage modes >= 8, no cutscene);
 * a latched pause continues in the wait loop at C1:09A1. */
static void sub_C10971(void)
{
    Cpu *c = g_cpu;
    uint16_t a = ram16(0xB9);
    xlda(a); xbit(a, 0x1000);
    if (a & 0x1000) { Ret_RTL(); return; }
    a = ram8(0x30);
    c->a = (c->a & 0xFF00) | a; SetNZ8(a);
    a &= 0x0F; xlda(a); xcmp(a, 8);
    if (a < 8) { Ret_RTL(); return; }
    a = ram16(0x7E5E3A); xlda(a);
    if (a) { Ret_RTL(); return; }
    a = ram16(0x7E5E38); xlda(a);
    if (a) { Ret_RTL(); return; }
    CallLong(0xC109C3);
    a = ram16(0x7E5E36); xlda(a); xbit(a, 1);
    if (a & 1) { JumpLong(0xC109A1); return; }
    Ret_RTL();
}

/* C1:226F  Clears the blast map ($7F8000, $2000 bytes). */
static void sub_C1226F(void)
{
    for (uint32_t i = 0; i < 0x2000; i += 2) ram16_set(BlastMap + i, 0);
    g_cpu->a = 0; g_cpu->x = 0x2000; g_cpu->y = 0;
    SetNZ16(0);
    Ret_RTL();
}

/* C1:348D  NMI-time: when $7E5EEE is set, two 64-byte DMAs to VRAM ($7E5EEF-
 * F3 and $7E5EF4-F8 give VRAM address and source) and clears the flag. */
static void sub_C1348D(void)
{
    Cpu *c = g_cpu;
    if (!ram8(0x7E5EEE)) { c->a &= 0xFF00; SetNZ8(0); SetM8(0); Ret_RTL(); return; }
    for (int i = 0; i < 2; i++) {
        uint32_t b = 0x7E5EEF + 5 * i;
        ppu_w(0x4300, 1);
        ppu_w(0x4301, 0x18);
        ppu_w(0x2116, ram8(b));
        ppu_w(0x2117, ram8(b + 1));
        ppu_w(0x4302, ram8(b + 2));
        ppu_w(0x4303, ram8(b + 3));
        ppu_w(0x4304, ram8(b + 4));
        ppu_w(0x4305, 0x40);
        ppu_w(0x4306, 0);
        ppu_w(0x420B, 1);
    }
    c->a = (c->a & 0xFF00);
    SetNZ8(0);
    ram8_set(0x7E5EEE, 0);
    SetM8(0);
    Ret_RTL();
}

/* Stage scroll along one axis: player 1's position ($7E8010 / $7E8018) outside
 * the dead zone ($60-$A0) moves the stage origin and the player back one
 * pixel at a time (limits at lo_lim/hi_lim), recording the step count. */
static void scroll_axis(uint32_t pos, uint32_t last, uint32_t origin, uint32_t lo_lim,
                        uint32_t hi_lim, uint32_t steps, uint32_t cnt2, uint16_t bitInc,
                        uint16_t bitDec, int vertical)
{
    Cpu *c = g_cpu;
    uint16_t a = ram16(pos), m = ram16(last);
    cmp16(a, m);
    xlda(a); xcmp(a, m);
    if (a == m) {
        xlda(0);
        ram16_set(steps, 0);
        ram16_set(cnt2, 0);
        return;
    }
    uint16_t d40 = 0, add;
    if (a > m) {
        xcmp(a, 0xA1);
        if (a < 0xA1) { xlda(a); ram16_set(last, a); return; }
        for (;;) {
            uint16_t so = ram16(origin);
            if (so == ram16(hi_lim)) break;
            so++; d40++;
            ram16_set(origin, so);
            if (vertical) {
                ram8_set(0x7E80CC, ram8(0x7E80CC) - 1);
                ram8_set(0x7E80C0, ram8(0x7E80C0) - 1);
            }
            uint16_t p = ram16(pos) - 1;
            ram16_set(pos, p);
            if (p == 0xA0) break;
        }
        add = bitInc;
    } else {
        xcmp(a, 0x60);
        if (a >= 0x60) { xlda(a); ram16_set(last, a); return; }
        for (;;) {
            uint16_t so = ram16(origin);
            if (so == ram16(lo_lim)) break;
            so--; d40++;
            ram16_set(origin, so);
            if (vertical) {
                ram8_set(0x7E80CC, ram8(0x7E80CC) + 1);
                ram8_set(0x7E80C0, ram8(0x7E80C0) + 1);
            }
            uint16_t p = ram16(pos) + 1;
            ram16_set(pos, p);
            if (p == 0x60) break;
        }
        add = bitDec;
    }
    c->a = add | ram16(0x7E5D2A);
    ram16_set(0x7E5D2A, c->a);
    ram16_set(0x40, d40);
    ram16_set(steps, d40);
    ram16_set(cnt2, 0);
    ram16_set(last, ram16(pos));
    xlda(ram16(pos));
    SetFlag(FC, 1);
}

/* C1:36A3  Horizontal scroll of the stage from player 1's x. */
static void sub_C136A3(void)
{
    scroll_axis(0x7E8010, 0x7E5D38, 0x7E5F01, 0x7E5D2C, 0x7E5D34, 0x7E5D26, 0x7E5D28,
                0x0100, 0x0200, 0);
    Ret_RTL();
}

/* C1:3733  Vertical scroll of the stage from player 1's y. */
static void sub_C13733(void)
{
    scroll_axis(0x7E8018, 0x7E5D3A, 0x7E5EFB, 0x7E5D2E, 0x7E5D36, 0x7E5D22, 0x7E5D24,
                0x0400, 0x0800, 1);
    Ret_RTL();
}

/* C1:368C  Scrolls both axes unless frozen ($7E5DE8). */
static void sub_C1368C(void)
{
    Cpu *c = g_cpu;
    c->a = ram16(0x7E5DE8);
    SetNZ16(c->a);
    if (c->a) { Ret_RTL(); return; }
    ram16_set(0x7E5D2A, 0);
    xlda(0);
    CallLong(0xC136A3);
    CallLong(0xC13733);
    Ret_RTL();
}

/* C1:3830  Adds/subtracts the scroll step ($7E5D26/28) to the 32-bit sub-pixel
 * stage offset $7E5EFF:5F0B according to the scroll direction bits. */
static void sub_C13830_core(void)
{
    load_cv();
    uint16_t a = ram16(0x7E5D2A);
    xlda(a); xbit(a, 0x100);
    if (a & 0x100) {
        uint16_t lo = adc16(ram16(0x7E5F0B), ram16(0x7E5D28), 0);
        ram16_set(0x7E5F0B, lo);
        uint16_t hi = adc16(ram16(0x7E5EFF), ram16(0x7E5D26), fc);
        ram16_set(0x7E5EFF, hi);
        xlda(hi);
    } else {
        xbit(a, 0x200);
        if (a & 0x200) {
            uint16_t lo = sbc16(ram16(0x7E5F0B), ram16(0x7E5D28), 1);
            ram16_set(0x7E5F0B, lo);
            uint16_t hi = sbc16(ram16(0x7E5EFF), ram16(0x7E5D26), fc);
            ram16_set(0x7E5EFF, hi);
            xlda(hi);
        }
    }
    store_cv();
}
static void sub_C13830(void) { sub_C13830_core(); Ret_RTL(); }

/* C1:37EF  Stage type 4 (not stage 7): drifts the sub-pixel offset by $8000 per
 * frame, then applies the scroll step. */
static void sub_C137EF(void)
{
    uint16_t a = ram16(ST_STAGE) & 0xF0;
    xlda(ram16(ST_STAGE)); xlda(a); xcmp(a, 0x40);
    if (a != 0x40) { Ret_RTL(); return; }
    a = ram16(ST_STAGE) & 0x0F;
    xlda(ram16(ST_STAGE)); xlda(a); xcmp(a, 7);
    if (a == 7) { Ret_RTL(); return; }
    xlda(0x8000);
    ram16_set(0x7E5D20, 0x8000);
    xlda(0);
    ram16_set(0x7E5D1E, 0);
    load_cv();
    uint16_t lo = adc16(ram16(0x7E5F0B), 0x8000, 0);
    ram16_set(0x7E5F0B, lo);
    uint16_t hi = adc16(ram16(0x7E5EFF), 0, fc);
    ram16_set(0x7E5EFF, hi);
    xlda(hi);
    store_cv();
    sub_C13830_core();
    Ret_RTL();
}

/* C1:334B  Animated tiles: tiles list at $7E2BF0, runs TileAnimTick unless a
 * DMA is due (TileAnimNextDma sets carry). */
static void sub_C1334B(void)
{
    Cpu *c = g_cpu;
    c->a = 0x2BF0;
    ram16_set(0x7F, 0x2BF0);
    ram8_set(0x81, 0x7E);
    ram8_set(0x7E, 0x7E);
    c->a = (c->a & 0xFF00) | 0x7E;
    SetM8(0);
    CallLong(0xC1340A);          /* TileAnimNextDma */
    if (!GetFlag(FC)) CallLong(0xC13367);   /* TileAnimTick */
    Ret_RTL();
}

/* C1:581C  When $BB is set: DMA two 128-byte rows to VRAM $6000 and $6100
 * from $7E7800 and $7E7A00 (channels 3 and 6), then clears $BB. */
static void sub_C1581C(void)
{
    Cpu *c = g_cpu;
    uint8_t b = ram8(0xBB);
    c->a = (c->a & 0xFF00) | b; SetNZ8(b);
    if (!b) { SetM8(0); Ret_RTL(); return; }
    ppu_w(0x4330, 1);
    ppu_w(0x4331, 0x18);
    ppu_w(0x2116, 0);
    ppu_w(0x2117, 0x60);
    ppu_w(0x4332, 0);
    ppu_w(0x4333, 0x78);
    ppu_w(0x4334, 0x7E);
    ppu_w(0x4335, 0x80);
    ppu_w(0x4336, 0);
    ppu_w(0x420B, 8);
    ppu_w(0x4360, 1);
    ppu_w(0x4361, 0x18);
    ppu_w(0x2116, 0);
    ppu_w(0x2117, 0x61);
    ppu_w(0x4362, 0);
    ppu_w(0x4363, 0x7A);
    ppu_w(0x4364, 0x7E);
    ppu_w(0x4365, 0x80);
    ppu_w(0x4366, 0);
    ppu_w(0x420B, 0x40);
    ram8_set(0xBB, 0);
    c->a = (c->a & 0xFF00) | 0x40;
    SetNZ8(0x40);
    SetM8(0);
    Ret_RTL();
}

/* cmp with the carry set in the live P at once. */
static uint16_t cmpC16(uint16_t a, uint16_t b)
{
    uint16_t d = cmp16(a, b);
    SetFlag(FC, fc);
    return d;
}

/* C1:00BD, C1:5B3E  Disabled code (lda #0 / branch): return at once. */
static void sub_C100BD(void)
{
    g_cpu->a = 0;
    SetNZ16(0);
    Ret_RTL();
}
static void sub_C15B3E(void)
{
    g_cpu->a = 0;
    SetNZ16(0);
    Ret_RTL();
}

/* C1:232C  Panel checks: tile-$68 panels, then gold panels. */
static void sub_C1232C(void)
{
    CallLong(0xC1239D);
    CallLong(0xC12335);
    Ret_RTL();
}

/* C1:239D  Tile $68 panels ($7E5AD4 list, 8 bytes each: +0 state, +2 cell):
 * marks each one whose cell shows tile $6F; when all are marked (C1:23ED) the
 * 8F enemies die. */
static void Check8FPanels(void)
{
    Cpu *c = g_cpu;
    uint16_t a = ram16(0x7E5AD4);
    c->a = a;
    xcmp(a, 0xFFFF);
    if (a == 0xFFFF) { Ret_RTL(); return; }
    xbit(a, 0x4000);
    if (a & 0x4000) { Ret_RTL(); return; }
    ram8_set(0x97, 0xD4); ram8_set(0x98, 0x5A); ram8_set(0x99, 0x7E);
    load_cv();
    for (;;) {
        uint16_t p = ram16(0x97);
        a = ram16(0x7E0000 | p);
        c->a = a;
        cmp16(a, 0xFFFF);
        if (a == 0xFFFF) break;
        if (!(a & 0x8000)) {
            uint16_t cell = ram16(0x7E0000 | (uint16_t)(p + 2));
            c->x = cell; c->y = 2;
            uint16_t t = PeekLong16(TileMap + cell);
            c->a = t;
            cmp16(t, 0x6F);
            if (t == 0x6F) ram16_set(0x7E0000 | p, a | 0x8000);
        }
        p = adc16(ram16(0x97), 8, 0);
        ram16_set(0x97, p);
    }
    store_cv();
    CallLong(0xC123ED);
    Ret_RTL();
}

/* C1:23ED  If every entry of the $7E5AD4 list is marked (bit 15), sets bit 14
 * of the first entry and kills all type $8F enemies. */
static void sub_C123ED(void)
{
    Cpu *c = g_cpu;
    uint16_t x = 0;
    load_cv();
    for (;;) {
        uint16_t a = ram16(0x7E5AD4 + x);
        c->a = a;
        c->x = x;
        uint16_t d = cmp16(a, 0xFFFF);
        SetNZ16(d);
        if (a == 0xFFFF) {
            store_cv();
            a = ram16(0x7E5AD4) | 0x4000;
            xlda(a);
            ram16_set(0x7E5AD4, a);
            CallLong(0xC12413);
            Ret_RTL();
            return;
        }
        if (!(d & 0x8000)) { store_cv(); Ret_RTL(); return; }
        x = adc16(x, 8, 0);
    }
}

/* C1:2413  Every live type $8F enemy (object list $7E2620) is hurt to death. */
static void KillAllType8F(void)
{
    Cpu *c = g_cpu;
    ram8_set(0x6C, 0x7E);
    ram16_set(0x40, 0x0A);
    for (;;) {
        uint16_t x = ram16(0x40);
        c->x = x;
        uint16_t a = ram16(0x7E2620 + x);
        c->a = a;
        cmpC16(a, 0xFFFF);
        if (a == 0xFFFF) { Ret_RTL(); return; }
        ram16_set(0x6A, a);
        c->a = st_ldy(0x7E);
        if (c->a == 0x8F) {
            ind8_set(0x6A, 0x43, 0);
            c->y = 0x43;
            c->a = (c->a & 0xFF00);
            CallLong(0xC15110);   /* EnemyHurt */
            CallLong(0xC150EE);   /* EnemyDying */
        }
        ram16_set(0x40, ram16(0x40) + 2);
    }
}

/* C1:7000 as a hook (the helper in game.c has no return): X = 0, Y = $100, A = 0. */
static void ObjectClearHook(void)
{
    Cpu *c = g_cpu;
    ObjectClear();
    c->x = 0; c->y = 0x100; c->a = 0;
    SetNZ16(0);
    Ret_RTL();
}

/* C1:3547  Fills the animated-tile list $7E2BF0 ($400 bytes) with $FFFF. */
static void sub_C13547(void)
{
    Cpu *c = g_cpu;
    for (int i = 0; i < 0x200; i++) ram16_set(0x7E2BF0 + 2 * i, 0xFFFF);
    c->x = 0x400; c->y = 0; c->a = 0xFFFF;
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
    { 0xC13547, "sub_C13547", sub_C13547, FM | FX, 0, 0 }, \
    { 0xC100BD, "sub_C100BD", sub_C100BD, FM | FX, 0, 0 }, \
    { 0xC15B3E, "sub_C15B3E", sub_C15B3E, FM | FX, 0, 0 }, \
    { 0xC1232C, "sub_C1232C", sub_C1232C, FM | FX, 0, 0 }, \
    { 0xC1239D, "Check8FPanels", Check8FPanels, FM | FX, 0, 0 }, \
    { 0xC123ED, "sub_C123ED", sub_C123ED, FM | FX, 0, 0 }, \
    { 0xC12413, "KillAllType8F", KillAllType8F, FM | FX, 0, 0 }, \
    { 0xC19661, "sub_C19661", Enemy_CatchPlayer, FM | FX, 0, 0 }, \
    { 0xC1334B, "sub_C1334B", sub_C1334B, FM | FX, 0, 0 }, \
    { 0xC1581C, "sub_C1581C", sub_C1581C, FM | FX, 0, 0 }, \
    { 0xC1226F, "sub_C1226F", sub_C1226F, FM | FX, 0, 0 }, \
    { 0xC15518, "PlayerEnemyContact", Enemy_PlayerContact, FM | FX, 0, 0 }, \
    { 0xC1348D, "sub_C1348D", sub_C1348D, FM | FX, 0, 0 }, \
    { 0xC136A3, "sub_C136A3", sub_C136A3, FM | FX, 0, 0 }, \
    { 0xC13733, "sub_C13733", sub_C13733, FM | FX, 0, 0 }, \
    { 0xC1368C, "sub_C1368C", sub_C1368C, FM | FX, 0, 0 }, \
    { 0xC13830, "sub_C13830", sub_C13830, FM | FX, 0, 0 }, \
    { 0xC137EF, "sub_C137EF", sub_C137EF, FM | FX, 0, 0 }, \
    { 0xC1210C, "sub_C1210C", sub_C1210C, FM | FX, 0, 0 }, \
    { 0xC10B2C, "sub_C10B2C", sub_C10B2C, FM | FX, 0, 0 }, \
    { 0xC10A04, "sub_C10A04", sub_C10A04, FM | FX, 0, 0 }, \
    { 0xC10A4E, "sub_C10A4E", sub_C10A4E, FM | FX, 0, 0 }, \
    { 0xC10A98, "sub_C10A98", sub_C10A98, FM | FX, 0, 0 }, \
    { 0xC10AE2, "sub_C10AE2", sub_C10AE2, FM | FX, 0, 0 }, \
    { 0xC109C3, "sub_C109C3", sub_C109C3, FM | FX, 0, 0 }, \
    { 0xC10971, "sub_C10971", sub_C10971, FM | FX, 0, 0 },
