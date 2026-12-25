/* Routines translated by the c0a work item (see docs/port-parallel.md, round 2).
 * Included by game.c after the shared helpers.
 *
 * Convention: *_core() functions assume the carry/overflow in the globals
 * fc/fv (load_cv() before, store_cv() after); c0a_call() runs interpreted
 * or hooked code in between. */

static void c0a_call(uint32_t addr) { store_cv(); CallLong(addr); load_cv(); }

/* Register-exact helpers: each mirrors one instruction (16-bit accumulator unless
 * noted) so a routine's last instructions leave A/X/Y/N/Z as the asm does. */
static void c0a_lda(uint16_t v) { g_cpu->a = v; SetNZ16(v); }
static void c0a_lda8(uint8_t v) { g_cpu->a = (g_cpu->a & 0xFF00) | v; SetNZ8(v); }
static void c0a_bitz(uint16_t m) { SetFlag(FZ, !(g_cpu->a & m)); }
static void c0a_cmp(uint16_t a, uint16_t b) { fc = a >= b; SetNZ16((uint16_t)(a - b)); }

#define C0A_WRAP(name, core) \
    static void name(void) { load_cv(); core(); store_cv(); Ret_RTL(); }

/* C0:362B  Object [$6A]: counts down +$FC, else steps the +$F9 index into the table
 * at C5:EE5D (word per step; bit 15 = sets +$04 bit 6; $FFFF wraps the index). */
static void c0a_362B_core(void)
{
    Cpu *c = g_cpu;
    c->y = 0xFC;
    uint16_t cnt = ind16(0x6A, 0xFC);
    c0a_lda(cnt);
    if (cnt) {
        cnt--;
        c0a_lda(cnt);
        if (cnt) { ind16_set(0x6A, 0xFC, cnt); return; }
    }
    for (;;) {
        c->y = 0xF9;
        uint8_t i = ind8(0x6A, 0xF9);
        uint16_t ax = (c->a & 0xFF00) | i;
        c->a = ax;
        ind8_set(0x6A, 0xF9, i + 1);
        fc = ax >> 15;
        uint16_t t = (uint16_t)(ax << 1) & 0xFF;
        c->a = t; c->x = t; SetNZ16(t);
        uint16_t v = PeekLong16(0xC5EE5D + t);
        c0a_lda(v); c0a_cmp(v, 0xFFFF);
        if (v == 0xFFFF) {
            c->y = 0xF9; c->a = 0; SetNZ16(0);
            ind8_set(0x6A, 0xF9, 0);
            continue;
        }
        c->x = v;
        ind16_set(0x6A, 0xFC, v & 0x7FFF);
        uint16_t f = ind16(0x6A, 4) & 0xFFBF;
        ind16_set(0x6A, 4, f);
        c->y = 4;
        c0a_lda(v); c0a_bitz(0x8000);
        if (v & 0x8000) {
            f |= 0x40;
            ind16_set(0x6A, 4, f);
            c0a_lda(f);
        }
        return;
    }
}
C0A_WRAP(C0A_Sub362B, c0a_362B_core)

/* C0:1DCB  A = n: X = Y = 3 n (0 if n = 0), $40 = n. */
static void C0A_Sub1DCB(void)
{
    Cpu *c = g_cpu;
    uint16_t a = c->a;
    c->x = 0; c->y = 0;
    if (!a) { SetNZ16(0); Ret_RTL(); return; }
    ram16_set(0x40, a);
    load_cv();
    uint16_t r = adc16((uint16_t)(a << 1), a, 0);
    store_cv();
    c->a = r; c->x = r; c->y = r;
    SetNZ16(r);
    Ret_RTL();
}


/* --- moving objects stepping through cells (C0:5A73 and its callees); fields of the object [$6A]:
 * +$04 bit 2 moving, bit 3 started, +$5E direction (2 up, 4 down, 8 left, $10 right),
 * +$C6 phase, +$C7 step counter, +$C8 pointer (word) to the partner object in the same bank,
 * +$CC/+$CD position bytes. */

/* C0:5F45  $40 = the pad bits (direction pairs reduced) of the controller of the object
 * [$6A] (index = bits 8-11 of its address); objects with +$04 bit 0 use C0:5F25. */
static void c0a_5F45_core(void)
{
    Cpu *c = g_cpu;
    c->y = 4;
    uint16_t f = ind16(0x6A, 4);
    c0a_lda(f); c0a_bitz(1);
    if (f & 1) {
        SetM8(0);
        c0a_call(0xC05F25);
        ram16_set(0x40, c->a);
        return;
    }
    uint16_t idx = ((ram16(0x6A) & 0x0F00) >> 8) << 1;
    c->x = idx;
    uint16_t v = ram16(0xC3 + idx);
    ram16_set(0x40, v);
    uint16_t a = v & 0x300;
    c0a_lda(a); c0a_cmp(a, 0x300);
    if (a == 0x300) { v &= 0xFCFF; ram16_set(0x40, v); c0a_lda(v); }
    a = v & 0xC00;
    c0a_lda(a); c0a_cmp(a, 0xC00);
    if (a == 0xC00) { v &= 0xF3FF; ram16_set(0x40, v); c0a_lda(v); }
    a = v & 0x300;
    c0a_lda(a);
    if (!a) { a = v & 0xC00; c0a_lda(a); }
    ram16_set(0x40, a);
}
C0A_WRAP(C0A_Sub5F45, c0a_5F45_core)



/* C3:A5CE  The sound-chip upload: blocks "count, destination, bytes" read through the
 * 24-bit pointer $0B-$0D (a zero count ends it) and sent byte by byte through ports
 * $2140/$2141 with the handshake on $2140. When the port does not echo at once (the
 * sound CPU model is timed) the interpreter runs the wait and the continuation
 * hooks at C3:A602 / A624 take over. */
static uint8_t c3_getbyte(void)
{
    Cpu *c = g_cpu;
    uint32_t p = ram8(0x0B) | ram8(0x0C) << 8 | (uint32_t)ram8(0x0D) << 16;
    uint8_t b = PeekLong8(p);
    uint8_t v;
    c->a = (c->a & 0xFF00) | b;
    v = ram8(0x0B) + 1; ram8_set(0x0B, v); SetNZ8(v);
    if (v) return b;
    v = ram8(0x0C) + 1; ram8_set(0x0C, v); SetNZ8(v);
    if (v) return b;
    ram8_set(0x0D, ram8(0x0D) + 1);
    SetNZ8(b);
    return b;
}
static void C0A_SubC3A5CE(void)
{
    Cpu *c = g_cpu;
    uint8_t b, v, a8;
    uint32_t p;
    switch (g_entry_pc) {
    default:
    top:
        SetM8(1); SetX8(1);
        b = c3_getbyte(); ram8_set(0x09, b);
        b = c3_getbyte(); ram8_set(0x0A, b);
        v = b | ram8(0x09);
        c->a = (c->a & 0xFF00) | v; SetNZ8(v);
        if (!v) { Ret_RTL(); return; }
        c->a = (c->a & 0xFF00) | 0xFF; SetNZ8(0xFF);
        WriteLong8(0x002141, 0xFF);
        b = c3_getbyte(); WriteLong8(0x002142, b);
        b = c3_getbyte(); WriteLong8(0x002143, b);
        a8 = ram8(0x08);
        c->a = (c->a & 0xFF00) | a8; SetNZ8(a8);
        WriteLong8(0x002140, a8);
        v = ReadLong8(0x002140);
        if (v != a8) { JumpLong(0xC3A5FC); return; }
        SetFlag(FC, 1); SetNZ8(0);
        /* fall through */
    case 0xC3A602:
        c->x = ram8(0x09); SetNZ8(c->x);
        if (c->x) { v = ram8(0x0A) + 1; ram8_set(0x0A, v); SetNZ8(v); }
        a8 = ram8(0x0D);
        c->a = (c->a & 0xFF00) | a8; SetNZ8(a8);
        c->db = a8; SetNZ8(a8);
        ram8_set(0x08, 0);
        c->y = ram8(0x0B); SetNZ8(c->y);
        ram8_set(0x0B, 0);
    next_byte:
        p = ((uint32_t)ram8(0x0D) << 16 | ram8(0x0C) << 8 | ram8(0x0B)) + c->y;
        b = PeekLong8(p);
        c->a = (c->a & 0xFF00) | b; SetNZ8(b);
        WriteLong8(0x002141, b);
        a8 = ram8(0x08);
        c->a = (c->a & 0xFF00) | a8; SetNZ8(a8);
        WriteLong8(0x002140, a8);
        v = ReadLong8(0x002140);
        if (v != a8) { JumpLong(0xC3A61E); return; }
        SetFlag(FC, 1); SetNZ8(0);
        /* fall through */
    case 0xC3A624:
        c->y = (c->y + 1) & 0xFF; SetNZ8(c->y);
        if (!c->y) goto carry_up;
    after_byte:
        v = ram8(0x08) + 1; ram8_set(0x08, v); SetNZ8(v);
        c->x = (c->x - 1) & 0xFF; SetNZ8(c->x);
        if (c->x) goto next_byte;
        v = ram8(0x0A) - 1; ram8_set(0x0A, v); SetNZ8(v);
        if (v) goto next_byte;
        v = ram8(0x08) + 1; ram8_set(0x08, v); SetNZ8(v);
        if (!v) { v = ram8(0x08) + 1; ram8_set(0x08, v); SetNZ8(v); }
        ram8_set(0x0B, c->y);
        goto top;
    carry_up:
        v = ram8(0x0C) + 1; ram8_set(0x0C, v); SetNZ8(v);
        if (!v) {
            v = ram8(0x0D) + 1; ram8_set(0x0D, v);
            c->a = (c->a & 0xFF00) | v; SetNZ8(v);
            c->db = v; SetNZ8(v);
        }
        goto after_byte;
    }
}

/* ---- Round 4 (2026-12-07): entry points that were still interpreted ---- */

/* Instruction-exact helpers working on the CPU flags directly (no fc/fv). */
#define OBJ(off) ind16(0x6A, (off))
#define OBJ_SET(off, v) ind16_set(0x6A, (off), (v))
static void c0a_ldy(uint16_t v) { g_cpu->y = v; SetNZ16(v); }
static void c0a_ldx(uint16_t v) { g_cpu->x = v; SetNZ16(v); }
static uint16_t c0a_add(uint16_t a, uint16_t b)   /* clc ; adc */
{
    uint32_t r = (uint32_t)a + b;
    SetFlag(FC, r > 0xFFFF);
    SetFlag(FV, (~(a ^ b) & (a ^ r) & 0x8000) != 0);
    SetNZ16((uint16_t)r);
    return (uint16_t)r;
}
static void c0a_cmpf(uint16_t a, uint16_t b) { SetFlag(FC, a >= b); SetNZ16((uint16_t)(a - b)); }

/* C0:FD80  jml [$7F]: the script handler picked by the dispatch. */
static void C0A_ScriptJump(void)
{
    JumpLong(ram8(0x7F) | ram8(0x80) << 8 | (uint32_t)ram8(0x81) << 16);
}

/* C0:C990  Blast reaction of the moving object (unless +$BE bit 14), when its cell is in
 * a blast: C0:C9A8..; sets bit $C000 on +$BE and picks a handler from $58. */

/* C0:FDEF  Per-frame upload and scroll registers (skipped in mode $1000 with $C0 set). */
static void C0A_SubFDEF(void)
{
    uint16_t a = ram16(0xB9);
    c0a_lda(a);
    c0a_cmpf(a, 0x1000);
    if (a == 0x1000) {
        a = ram16(0xC0);
        c0a_lda(a);
        if (a) { SetM8(0); Ret_RTL(); return; }
    }
    CallLong(0xC0211A);
    CallLong(0xC0F60E);
    CallLong(0xC1348D);
    CallLong(0xC11D41);
    CallLong(0xC11356);
    CallLong(0xC107F1);
    CallLong(0xC0159E);
    SetM8(1);
    c0a_lda8(ram8(0x38));
    WriteLong8(0x00420C, ram8(0x38));
    SetM8(0);
    Ret_RTL();
}

/* 00:FA27  The reset code's RAM clear: A (0) to all of $7E0000-$7FFFFF, two bytes at a time. */
static void C0A_SubFA27(void)
{
    Cpu *c = g_cpu;
    uint16_t x = c->x;
    int n = 0;
    do {
        ram16_set(0x7E0000 + x, c->a);
        ram16_set(0x7F0000 + x, c->a);
        x += 2;
    } while (x != 0 && ++n < 0x10000);
    c->x = x;
    SetNZ16(x);
    JumpLong(0x00FA33);
}

/* C0:FA39  ... and the low RAM $0000-$1FFF. */
static void C0A_SubFA39(void)
{
    Cpu *c = g_cpu;
    uint16_t x = c->x;
    int n = 0;
    do {
        ram16_set(x, c->a);
        x += 2;
    } while (x != 0x2000 && ++n < 0x10000);
    c->x = x;
    c0a_cmpf(x, 0x2000);
    JumpLong(0x00FA44);
}

/* ---- the pushed/kicked bomb handlers (C0:66xx - 68xx) ---- */

/* C0:DDF7  Puts cell $42's items/tiles back: TileMap = CellItems, BlastMap = 0, and the
 * graphics from the second map ($44). */
static void C0A_SubDDF7(void)
{
    Cpu *c = g_cpu;
    c0a_ldx(ram16(0x42));
    uint16_t a = PeekLong16(CellItems + c->x); c0a_lda(a);
    ram16_set(TileMap + c->x, a);
    c0a_lda(0);
    ram16_set(BlastMap + c->x, 0);
    c0a_ldx(ram16(0x44));
    a = ram16(TileGfxMap2 + c->x); c0a_lda(a);
    ram16_set(TileGfxMap + c->x, a);
    Ret_RTL();
}

/* ---- direction scans of the moving object (C0:D0E7 - D441) ---- */

/* C0:2F0A  $6A/$6C = the saved object pointer at $7E:5BFE. */
static void C0A_Sub2F0A(void)
{
    uint16_t a = ram16(0x7E5BFE); c0a_lda(a);
    ram16_set(0x6A, a);
    SetM8(1);
    c0a_lda8(ram8(0x7E5C00));
    ram8_set(0x6C, ram8(0x7E5C00));
    SetM8(0);
    Ret_RTL();
}

/* C0:2F1B  Saves $6A/$6C, then allocates the first free object slot of the 28 at
 * $7E:8400 (+$100 each): carry clear and $6A set to it, carry set when none. */
static void C0A_Sub2F1B(void)
{
    Cpu *c = g_cpu;
    uint16_t a = ram16(0x6A); c0a_lda(a);
    ram16_set(0x7E5BFE, a);
    SetM8(1);
    c0a_lda8(ram8(0x6C));
    ram8_set(0x7E5C00, ram8(0x6C));
    SetM8(0);
    SetM8(1);
    c0a_lda8(0); ram8_set(0x73, 0);
    c0a_lda8(0x84); ram8_set(0x74, 0x84);
    c0a_lda8(0x7E); ram8_set(0x75, 0x7E);
    SetM8(0);
    c0a_lda(0x1C);
    ram16_set(0x20, 0x1C);
    for (;;) {
        a = ind16(0x73, 0); c0a_lda(a);
        if (!(a & 0x8000)) break;
        a = ram16(0x73); c0a_lda(a);
        a = c0a_add(a, 0x100); c->a = a;
        ram16_set(0x73, a);
        uint16_t t = ram16(0x20) - 1;
        ram16_set(0x20, t); SetNZ16(t);
        if (!t) { SetFlag(FC, 1); Ret_RTL(); return; }
    }
    a = ram16(0x73); c0a_lda(a);
    ram16_set(0x6A, a);
    SetM8(1);
    c0a_lda8(ram8(0x75));
    ram8_set(0x6C, ram8(0x75));
    c0a_lda8(0);
    c0a_ldy(0xA8); ind8_set(0x73, 0xA8, 0);
    c0a_ldy(0xAA); ind8_set(0x73, 0xAA, 0);
    SetM8(0);
    SetFlag(FC, 0);
    Ret_RTL();
}

/* ---- gx_*: the 65816 instruction effects used by the mechanically generated hooks
 * (G_xxxxxx below).  Each helper does what the instruction does to A/X/Y/P (binary
 * arithmetic; D = 0 and DB as in c->db), memory through the bus. ---- */
#define GXDP(v) ((uint32_t)(uint16_t)(v))
static inline uint8_t gx_r8(uint32_t a) { return ReadLong8(a & 0xFFFFFF); }
static inline uint16_t gx_r16(uint32_t a) { return gx_r8(a) | (uint16_t)gx_r8(a + 1) << 8; }

static inline void gx_w8(uint32_t a, uint8_t v) { WriteLong8(a & 0xFFFFFF, v); }
static inline void gx_w16(uint32_t a, uint16_t v) { gx_w8(a, (uint8_t)v); gx_w8(a + 1, (uint8_t)(v >> 8)); }

static inline void gx_lda8(uint8_t v) { g_cpu->a = (g_cpu->a & 0xFF00) | v; SetNZ8(v); }
static inline void gx_lda16(uint16_t v) { g_cpu->a = v; SetNZ16(v); }

static inline uint16_t gx_inc_g(uint16_t v, int b8) { v++; if (b8) { SetNZ8((uint8_t)v); return (uint8_t)v; } SetNZ16(v); return v; }

static inline uint16_t gx_inc16(uint16_t v) { return gx_inc_g(v, 0); }

static inline void gx_tax16(void) { g_cpu->x = g_cpu->a; SetNZ16(g_cpu->x); }

/* stack */
static inline void gx_push8(uint16_t v) { Push8((uint8_t)v); }

/* The mechanically generated hooks G_xxxxxx (HOOKS_C0A_GEN), translated from the ROM at
 * build time by tools/sbm2/hookgen.py --c0a from tools/sbm2/hookgen_c0a_entries.txt; not
 * kept in git. */
#include "game_c0a_gen.inc"  /* generated (untracked): python3 tools/sbm2/hookgen.py --c0a */

/* 00:FD83  The IRQ / COP / BRK vector: rti. */
static void C0A_Rti(void)
{
    Cpu *c = g_cpu;
    uint8_t np = Pull8();
    uint8_t lo = Pull8();
    uint8_t hi = Pull8();
    uint8_t bk = Pull8();
    c->p = np;
    if (np & FX) { c->x &= 0xFF; c->y &= 0xFF; }
    JumpLong((uint32_t)bk << 16 | (uint32_t)hi << 8 | lo);
}

/* 00:FD84  The NMI handler: forced blank, HDMA off, then (unless $18 = NmiOff) with the
 * frame's logic done ($16): NmiFrames++, OAM and palette DMA, the VRAM upload routine of
 * the mode; else a palette DMA (when $C0) or HDMA on ($38); the screen brightness ($30)
 * back into $2100, the sound queue pump; NmiCount++ ($36). Ends like rti. */
static void C0A_Nmi(void)
{
    Cpu *c = g_cpu;
    uint16_t a0 = c->a, x0 = c->x, y0 = c->y;
    uint8_t db0 = c->db;
    uint16_t sp0 = c->sp;
    c->sp -= 7;                              /* phb pha phx phy */
    SetM8(0); SetX8(0);
    c->db = 0;
    ReadLong8(0x004210);
    WriteLong8(0x002100, 0x8F);
    WriteLong8(0x00420C, 0x00);
    c->a = a0 & 0xFF00;
    c->x = x0; c->y = y0;
    uint16_t v = ram16(0x18);
    c->a = v; SetNZ16(v);
    if (!v) {
        v = ram16(0x16);
        c->a = v; SetNZ16(v);
        if (v) {
            uint16_t n = ram16(0x32) + 1;
            ram16_set(0x32, n);
            if (!n) ram16_set(0x34, ram16(0x34) + 1);
            CallLong(0xC0209F);                  /* DmaOamCh4 */
            CallLong(0xC00F2C);                  /* DmaPalette */
            c->a = ram16(0xB9);
            SetNZ16(c->a);
            CallLong(c->a & 0x8000 ? 0xC0FDEF : 0xC0FE20);
        } else {
            v = ram16(0xC0);
            c->a = v; SetNZ16(v);
            if (v) {
                CallLong(0xC00F2C);
            } else {
                SetM8(1);
                c->a = (c->a & 0xFF00) | ram8(0x38);
                SetNZ8(c->a);
                WriteLong8(0x00420C, ram8(0x38));
            }
        }
        SetM8(1);
        c->a = (c->a & 0xFF00) | ram8(0x30);
        SetNZ8(c->a);
        WriteLong8(0x002100, ram8(0x30));
        CallLong(0xC3A436);                      /* SoundQueuePump */
    }
    SetM8(0); SetX8(0);
    ram16_set(0x36, ram16(0x36) + 1);
    c->a = a0; c->x = x0; c->y = y0; c->db = db0;
    c->sp = sp0;
    uint8_t p = Pull8();
    uint16_t lo = Pull8();
    c->pc = lo | Pull8() << 8;
    c->pb = Pull8();
    c->p = p;
    if (p & FX) { c->x &= 0xFF; c->y &= 0xFF; }
}

#define HOOKS_C0A \
    { 0xC0362B, "C0A_Sub362B", C0A_Sub362B, FM | FX, 0, 0 }, \
    { 0xC01DCB, "C0A_Sub1DCB", C0A_Sub1DCB, FM | FX, 0, 0 }, \
    { 0xC05F45, "C0A_Sub5F45", C0A_Sub5F45, FM | FX, 0, 0 }, \
    { 0xC3A5CE, "C0A_SubC3A5CE", C0A_SubC3A5CE, 0, 0, 0 }, \
    { 0xC3A602, "C0A_SubC3A5CE@602", C0A_SubC3A5CE, 0, 0, NO_SHADOW }, \
    { 0xC3A624, "C0A_SubC3A5CE@624", C0A_SubC3A5CE, 0, 0, NO_SHADOW }, \
    { 0xC0FD80, "C0A_ScriptJump", C0A_ScriptJump, 0, 0, 0 }, \
    { 0xC0FDEF, "C0A_SubFDEF", C0A_SubFDEF, FM | FX, 0, 0 }, \
    { 0x00FA27, "C0A_SubFA27", C0A_SubFA27, FM | FX, 0, 0 }, \
    { 0x00FA39, "C0A_SubFA39", C0A_SubFA39, FM | FX, 0, 0 }, \
    { 0xC0DDF7, "C0A_SubDDF7", C0A_SubDDF7, FM | FX, 0, 0 }, \
    { 0xC02F0A, "C0A_Sub2F0A", C0A_Sub2F0A, FM | FX, 0, 0 }, \
    { 0xC02F1B, "C0A_Sub2F1B", C0A_Sub2F1B, FM | FX, 0, 0 }, \
    { 0x00FD83, "C0A_Rti", C0A_Rti, 0, 0, 0 }, \
    HOOKS_C0A_GEN \
    { 0x00FD84, "C0A_Nmi", C0A_Nmi, 0, 0, 0 },
