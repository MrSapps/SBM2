/* Routines translated by the c1a work item (see docs/port-parallel.md, round 2).
 * Included by game.c after the shared helpers. */

/* C1:0C73  Collects the active (bit 15 of +0) objects of $7EF000 + n*$100
 * into the list $7E2820 (FFFF-terminated). Carry/overflow from the last add. */
static void sub_C10C73_core(void)
{
    ram8_set(0x6A, 0x00); ram8_set(0x6B, 0xF0); ram8_set(0x6C, 0x7E);
    ram16_set(0x7E2820, 0xFFFF);
    uint16_t x = 0;
    for (int n = 0; n < 16; n++) {
        if ((int16_t)ind16(0x6A, 0) < 0) {
            ram16_set(0x7E2820 + x, ram16(0x6A));
            ram16_set(0x7E2822 + x, 0xFFFF);
            x += 2;
        }
        ram16_set(0x6A, adc16(ram16(0x6A), 0x100, 0));
    }
    store_cv();
    g_cpu->y = 0; g_cpu->x = x; g_cpu->a = ram16(0x6A);
    SetFlag(FZ, 1); SetFlag(FN, 0);
}
static void sub_C10C73(void) { sub_C10C73_core(); Ret_RTL(); }

/* C1:0CAF  Objects of the active list: a +$0C of $0FFF deactivates the
 * object, otherwise route start, piece setup and drawing run. */
static void sub_C10CAF(void)
{
    CallLong(0xC10C73);
    ram16_set(0x1C, 0);
    for (;;) {
        uint16_t x = ram16(0x1C);
        uint16_t p = ram16(0x7E2820 + x);
        g_cpu->a = p; g_cpu->x = x;
        if (p == 0xFFFF) break;
        ram16_set(0x6A, p);
        if (obj_r(0x0C) == 0x0FFF) {
            g_cpu->y = 0x0C;
            obj_w(0, 0);
        } else {
            CallLong(0xC14E82);          /* EnemyPathStart */
            CallLong(0xC153D4);
            CallLong(0xC14DBB);          /* ObjDrawIfActive */
        }
        ram16_set(0x1C, ram16(0x1C) + 2);
    }
    SetFlag(FC, 1);
    SetFlag(FZ, 1); SetFlag(FN, 0);
    Ret_RTL();
}

/* C1:0156 / C1:0143  Remember the object's pixel position in $7E5C2A-30. */
static void sub_C10156(void)
{
    ram16_set(0x7E5C2E, obj_r(0x1A));
    ram16_set(0x7E5C30, obj_r(0x18));
    g_cpu->y = 0x18; g_cpu->a = obj_r(0x18); SetNZ16(g_cpu->a);
    Ret_RTL();
}

/* C1:0DE8  Initialises the stage-intro helper object at $7E8500. */
static void sub_C10DE8(void)
{
    Cpu *c = g_cpu;
    ram8_set(0x6A, 0x00); ram8_set(0x6B, 0x85); ram8_set(0x6C, 0x7E);
    for (uint16_t y = 0; y < 0x100; y += 2) obj_w(y, 0);
    obj_w(0, 0x9000);
    obj_w(4, 0x0C00);
    obj_w(0x10, 0x0140);
    obj_w(0x18, 0x0070);
    obj_w(0x2A, 0);
    obj_w(6, 0);
    obj_w(0x88, 0);
    c->a = ram16(0x1A);
    CallLong(0xC01DCB);
    uint16_t x = c->x;
    ind8_set(0x6A, 0x90, PeekLong8(0xC1D056 + x));
    ind8_set(0x6A, 0x91, PeekLong8(0xC1D056 + x + 1));
    ind8_set(0x6A, 0x92, PeekLong8(0xC1D056 + x + 2));
    uint16_t w = PeekLong16(0xC1CF96 + (uint16_t)(ram16(0x1A) << 1));
    obj_w(0x6A, (uint16_t)(w << 1));
    SetFlag(FC, w >> 15);
    c->y = 0x6A; c->a = (uint16_t)(w << 1); c->x = (uint16_t)(ram16(0x1A) << 1);
    SetFlag(FN, 0); SetFlag(FZ, 0);          /* last flag op: ldy #$6A */
    Ret_RTL();
}

/* C1:0C3C  Fade/scroll tick of the exit object: $7E5E34 bit 15 clear runs
 * C1:0B76; otherwise $7EF010 counts down by 2 until the row bits hit $1A0. */
static void sub_C10C3C(void)
{
    uint16_t a = ram16(0x7E5E34);
    if (!(a & 0x8000)) { CallLong(0xC10B76); Ret_RTL(); return; }
    g_cpu->a = a;
    if (a & 1) { SetFlag(FN, 1); SetFlag(FZ, 0); Ret_RTL(); return; }
    uint16_t v = adc16(ram16(0x7EF010), 0xFFFE, 0);
    ram16_set(0x7EF010, v);
    cmp16(v & 0x1F0, 0x1A0);
    store_cv();
    g_cpu->a = v & 0x1F0; SetNZ16((uint16_t)((v & 0x1F0) - 0x1A0));
    if ((v & 0x1F0) == 0x1A0) {
        ram16_set(0x7E5E34, ram16(0x7E5E34) | 1);
        ram16_set(0x7EF000, 0);
        g_cpu->a = 0; SetNZ16(0);
    }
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

/* C1:27B2  Next stage number: +1; past the 8th stage of a world on to the next
 * world; at $58 and above $60. */
static void sub_C127B2(void)
{
    uint16_t a = ram16(0x1A) + 1;
    uint16_t x = a;
    fv = GetFlag(FV);
    cmp16(a, 0x58);
    if (fc) {
        x = 0x60;
    } else {
        cmp16(a & 0xF, 8);
        if (fc) x = adc16(x & 0xF0, 0x10, 0);
    }
    ram16_set(0x1A, x);
    g_cpu->a = x; g_cpu->x = x;
    store_cv();
    Ret_RTL();
}

/* C1:0734  Battle mode: an object with +$52 bit 4 raises the byte at [$7C]+4 to $38. */
static void sub_C10734(void)
{
    Cpu *c = g_cpu;
    uint16_t a = ram16(0xB9);
    c->a = a;
    if (!(a & 0x8000)) { Ret_RTL(); return; }
    c->y = 0x52;
    uint16_t v = obj_r(0x52);
    c->a = v;
    if (!(v & 0x10)) { Ret_RTL(); return; }
    c->y = 4;
    uint16_t b = ind8(0x7C, 4);
    c->a = b;
    cmp16(b, 0x38);
    SetFlag(FC, fc);
    if (b >= 0x38) { Ret_RTL(); return; }
    ind8_set(0x7C, 4, 0x38);
    c->a = 0x38;
    Ret_RTL();
}

/* C1:0B76  At the 3:08 mark of a count-down that runs ($7E5C54 != 4, timer
 * digits 0:3:08 or 1:0:05): starts the end-of-time object and the sound $4E. */
static void sub_C10B76(void)
{
    Cpu *c = g_cpu;
    uint16_t a = ram16(0x7E5C54);
    cmp16(a, 4);
    SetFlag(FC, fc); SetNZ16((uint16_t)(a - 4));
    c->a = a;
    if (a == 4) { Ret_RTL(); return; }
    a = ram16(0x7E5E04);
    c->a = a; SetNZ16(a);
    if (a != 0) { Ret_RTL(); return; }
    a = ram16(0x7E5E06);
    cmp16(a, 3); c->a = a;
    SetFlag(FC, fc); SetNZ16((uint16_t)(a - 3));
    if (a != 3) { Ret_RTL(); return; }
    a = ram16(0x7E5E08);
    cmp16(a, 8); c->a = a;
    SetFlag(FC, fc); SetNZ16((uint16_t)(a - 8));
    if (a != 8) { Ret_RTL(); return; }
    CallLong(0xC10BCC);
    ram16_set(0x7E5E34, ram16(0x7E5E34) | 0x8000);
    ram16_set(0x40, 0x4E); ram16_set(0x42, 0);
    c->a = 0x4E;
    CallLong(0xC3A4B5);
    Ret_RTL();
}

/* C1:0CE6  Battle-mode intro/loop (stage digit != 7): sets up the intro
 * objects, then runs frames (C0:0C36, C1:0D73, C1:0E6C) until +$7E85C0 bit 2.
 * Two NMI waits of one frame each; a continuation routine: it is entered at
 * C1:0CE6, after each jsl that may wait, and at the exits of the two wait
 * loops (C1:0D19 / C1:0D4E). */
static void sub_C10CE6(void)
{
    Cpu *c = g_cpu;
    CO_BEGIN;
    ram16_set(0x7E5E38, 0);
    c->a = ram16(0x1A) & 0xF;
    cmp16(c->a, 7);
    SetFlag(FC, fc); SetNZ16((uint16_t)(c->a - 7));
    if (c->a == 7) { Ret_RTL(); return; }
    c->a = 0xFFFF; ram16_set(0x18, 0xFFFF);
    SetFlag(FN, 1); SetFlag(FZ, 0);
    CO_CALL(0xC156EC, 0xC10D01);
    WriteLong8(0x2100, 0x80);
    c->a = (c->a & 0xFF00) | 0x80;
    SetM8(0);
    SetFlag(FN, 1); SetFlag(FZ, 0);
    Push8(c->x >> 8); Push8(c->x);
    Push8(c->a >> 8); Push8(c->a);
    c->x = 1;
    c->a = ram16(0x36); SetNZ16(c->a);
    JumpLong(0xC10D14);
    return;
    case 0xC10D19:
    c->x = (uint16_t)(c->x - 1); SetNZ16(c->x);
    if (c->x) { JumpLong(0xC10D11); return; }
    c->a = Pull16(); c->x = Pull16(); SetNZ16(c->x);
    c->a = 1; SetFlag(FN, 0); SetFlag(FZ, 0);
    CO_CALL(0xC0F02A, 0xC10D27);
    CO_CALL(0xC10EEE, 0xC10D2B);
    CO_CALL(0xC01EB1, 0xC10D2F);
    CO_CALL(0xC10DE8, 0xC10D33);
    CO_CALL(0xC10EC8, 0xC10D37);
    CO_CALL(0xC10E8D, 0xC10D3B);
    ram16_set(0x18, 0);
  top:
    Push8(c->x >> 8); Push8(c->x);
    Push8(c->a >> 8); Push8(c->a);
    c->x = 1;
    c->a = ram16(0x36); SetNZ16(c->a);
    JumpLong(0xC10D49);
    return;
    case 0xC10D4E:
    c->x = (uint16_t)(c->x - 1); SetNZ16(c->x);
    if (c->x) { JumpLong(0xC10D46); return; }
    c->a = Pull16(); c->x = Pull16(); SetNZ16(c->x);
    ram16_set(0x16, 0);
    CO_CALL(0xC00C36, 0xC10D5B);
    CO_CALL(0xC10D73, 0xC10D5F);
    CO_CALL(0xC10E6C, 0xC10D63);
    {
        uint16_t v = (uint16_t)(ram16(0x16) + 1);
        ram16_set(0x16, v);
        c->a = ram16(0x7E85C0);
        SetFlag(FN, c->a >> 15); SetFlag(FZ, !(c->a & 4));
        if (!(c->a & 4)) goto top;
    }
    CO_CALL(0xC00BD6, 0xC10D72);
    Ret_RTL();
    CO_END;
}


/* ---- Round 4: menu task handlers (CC bank). Each runs once per frame from
 * the task pointer at $7F0000,x (X = task index, 16 bit). ---- */

static void anim_draw(void) { CallLong(0xCC73ED); }   /* jsl AnimDrawFrame */

/* The mechanically generated hooks gen_xxxxxx (HOOKS_C1A_GEN), translated from the ROM at
 * build time by tools/sbm2/gen_c1a.py; not kept in git. */
#include "game_c1a_gen.inc"

#define HOOKS_C1A \
    HOOKS_C1A_GEN \
    { 0xC10CE6, "sub_C10CE6", sub_C10CE6, FM | FX, 0, NO_SHADOW }, \
    { 0xC10D01, "sub_C10CE6@D01", sub_C10CE6, 0, 0, NO_SHADOW }, \
    { 0xC10C73, "sub_C10C73", sub_C10C73, FM | FX, 0, 0 }, \
    { 0xC10CAF, "sub_C10CAF", sub_C10CAF, FM | FX, 0, IGN_REGS | IGN_C | IGN_V }, \
    { 0xC10156, "sub_C10156", sub_C10156, FM | FX, 0, 0 }, \
    { 0xC10DE8, "sub_C10DE8", sub_C10DE8, FM | FX, 0, 0 }, \
    { 0xC10C3C, "sub_C10C3C", sub_C10C3C, FM | FX, 0, 0 }, \
    { 0xC1278C, "AllocBombSlot", AllocBombSlot, FM | FX, 0, 0 }, \
    { 0xC127B2, "sub_C127B2", sub_C127B2, FM | FX, 0, 0 }, \
    { 0xC10734, "sub_C10734", sub_C10734, FM | FX, 0, 0 }, \
    { 0xC10B76, "sub_C10B76", sub_C10B76, FM | FX, 0, 0 }, \
