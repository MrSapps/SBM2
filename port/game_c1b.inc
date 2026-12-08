/* Routines translated by the c1b work item (see docs/port-parallel.md, round 2).
 * Included by game.c after the shared helpers. */

#define C1B_BOMBLIST 0x7E2960
#define C1B_P1CELL   0x7E80A8
#define C1B_STAGE    0x1A

/* adc/cmp with the flags written straight into P (so a CallLong afterwards sees them). */
static uint16_t c1b_adc(uint16_t a, uint16_t b, int c)
{
    uint16_t r = adc16(a, b, c);
    SetFlag(FC, fc); SetFlag(FV, fv);
    return r;
}
static void c1b_cmp(uint16_t a, uint16_t b) { SetNZ16(cmp16(a, b)); SetFlag(FC, fc); }
static void c1b_lda(uint16_t v) { g_cpu->a = v; SetNZ16(v); }
static void o85w(uint16_t y, uint16_t v) { ind16_set(0x85, y, v); }

/* C1:739A  A = cell offset: is cell $5C + A walkable for the pushed bomb (no wall bit $80, not
 * $43, not P1's cell)? Carry set = yes. */
static int c1b_CellFree(uint16_t delta)
{
    uint16_t x = c1b_adc(delta, ram16(0x5C), 0);
    uint16_t t = ram16(TileMap + x);
    g_cpu->x = x;
    if (t & 0x80) { c1b_lda(t); SetFlag(FC, 0); return 0; }
    if (t == 0x43) { g_cpu->a = t; SetNZ16(0); SetFlag(FC, 0); return 0; }
    g_cpu->a = x;
    uint16_t d = cmp16(x, ram16(C1B_P1CELL));
    SetNZ16(d);
    SetFlag(FC, d != 0);
    return d != 0;
}
static void sub_C1739A(void) { c1b_CellFree(g_cpu->a); Ret_RTL(); }

/* C1:755F  New object at [$85] from direction bits $4C (1 right, 2 left, 4 down, 8 up):
 * +$4A step, velocity words, bits 0/1 of +0. */
static void sub_C1755F(void)
{
    uint16_t d = ram16(0x4C), x;
    x = (d & 1) ? 2 : (d & 2) ? 0xFFFE : (d & 4) ? 0x80 : 0xFF80;
    o85w(0x4A, x);
    if (d < 4) {
        o85w(0x14, 2); o85w(0x16, 0); o85w(0x1C, 0); o85w(0x1E, 0);
    } else {
        o85w(0x1C, 2); o85w(0x1E, 0); o85w(0x14, 0); o85w(0x16, 0);
    }
    o85w(0, ind16(0x85, 0) & 0xFFFC);
    g_cpu->x = x; g_cpu->y = d < 4 ? 0x1E : 0x16;
    if (d == 2) { uint16_t v = ind16(0x85, 0) | 1; o85w(0, v); c1b_lda(v); SetFlag(FC, 1); }
    else if (d == 8) { uint16_t v = ind16(0x85, 0) | 2; o85w(0, v); c1b_lda(v); SetFlag(FC, 1); }
    else { c1b_lda(d); c1b_cmp(d, 8); }
    Ret_RTL();
}

/* C1:7473  X = direction bits: a pushed bomb [$97] (state byte +4 >= 3) becomes a sliding
 * object: bomb marked (+0 bit 12), cell restored, new object at [$85] (type $EF). */
static void sub_C17473(void)
{
    ram16_set(0x4C, g_cpu->x);
    uint16_t s = ind8(0x97, 4);
    g_cpu->y = 4; c1b_lda(s); c1b_cmp(s, 3);
    if (s < 3) { Ret_RTL(); return; }
    CallLong(0xC12EC4);
    if (GetFlag(FC)) { Ret_RTL(); return; }
    CallLong(0xC17000);
    ind16_set(0x97, 0, ind16(0x97, 0) | 0x1000);
    ram16_set(0x42, ind16(0x97, 0x0A));
    ram16_set(0x44, ind16(0x97, 2));
    CallLong(0xC0DDF7);
    o85w(0, 0x9000); o85w(4, 0x0C00);
    o85w(0xA8, ram16(0x42)); o85w(0x4C, ram16(0x42));
    g_cpu->a = ram16(0x42);
    CallLong(0xC0EE1C);
    o85w(0x10, ram16(0x42)); o85w(0x18, ram16(0x44));
    CallLong(0xC1755F);
    o85w(0x2A, obj_r(0x2A)); o85w(6, obj_r(0x2A));
    o85w(0x7E, 0xEF); o85w(0x88, obj_r(0x88));
    o85w(0x50, 0); o85w(0x0C, 0); o85w(0x0E, 0); o85w(0x52, 0); o85w(0x68, 0);
    o85w(8, 0); o85w(0x6A, 0x14);
    for (int i = 0; i < 3; i++) ind8_set(0x85, 0x90 + i, ind8(0x6A, 0x90 + i));
    for (uint16_t y = 0xC0; y < 0xD0; y += 2) o85w(y, 0);
    o85w(0xBC, ram16(0x97));
    ram16_set(0x82, ram16(0x97));
    ram8_set(0x84, ram8(0x99));
    CallLong(0xC0E303);
    Ret_RTL();
}

/* C1:73B7/73E6/7415/7444  Scan up to 10 cells right/left/down/up of $5C for P1's cell ($4E, $4C
 * counting); on it, if the next cell is free, push the bomb that way (X = 1/2/4/8). Carry set =
 * pushed. */
static void c1b_scan(uint16_t delta, uint16_t code)
{
    ram16_set(0x4E, ram16(0x5C));
    ram16_set(0x4C, 10);
    for (;;) {
        uint16_t v = c1b_adc(ram16(0x4E), delta, 0);
        ram16_set(0x4E, v);
        if (v == ram16(C1B_P1CELL)) {
            if (!c1b_CellFree(delta)) { SetFlag(FC, 0); return; }
            g_cpu->x = code;
            CallLong(0xC17473);
            SetFlag(FC, 1);
            return;
        }
        uint16_t n = ram16(0x4C) - 1;
        ram16_set(0x4C, n);
        if (!n) { g_cpu->a = v; SetNZ16(0); SetFlag(FC, 0); return; }
    }
}
static void sub_C173B7(void) { c1b_scan(2, 1); Ret_RTL(); }
static void sub_C173E6(void) { c1b_scan(0xFFFE, 2); Ret_RTL(); }
static void sub_C17415(void) { c1b_scan(0x80, 4); Ret_RTL(); }
static void sub_C17444(void) { c1b_scan(0xFF80, 8); Ret_RTL(); }

/* C1:7372  World 1 bomb [$97]: unless P1 is busy (+0 bit 11), look for P1 in line with it. */
static void sub_C17372(void)
{
    uint16_t pf = ram16(0x7E8000);
    if (pf & 0x0800) { c1b_lda(pf); Ret_RTL(); return; }
    ram16_set(0x5C, ind16(0x97, 0x0A));
    CallLong(0xC173B7); if (GetFlag(FC)) { Ret_RTL(); return; }
    CallLong(0xC173E6); if (GetFlag(FC)) { Ret_RTL(); return; }
    CallLong(0xC17415); if (GetFlag(FC)) { Ret_RTL(); return; }
    CallLong(0xC17444);
    Ret_RTL();
}

/* C1:722A  Per stage world ($1A >> 4): 1 -> 7372, 3 -> 724E, 4 -> 75E3. */
static void sub_C1722A(void)
{
    uint16_t w = ram16(C1B_STAGE) & 0xF0;
    c1b_lda(w); c1b_cmp(w, 0x10);
    if (w == 0x10) { CallLong(0xC17372); Ret_RTL(); return; }
    c1b_cmp(w, 0x30);
    if (w == 0x30) { CallLong(0xC1724E); Ret_RTL(); return; }
    c1b_cmp(w, 0x40);
    if (w == 0x40) CallLong(0xC175E3);
    Ret_RTL();
}

/* C1:71FA  For each bomb in BombList (state +0 bits 12/14/8 clear, bit 11 set): sub_C1722A. */
static void sub_C171FA(void)
{
    ram8_set(0x99, 0x7F);
    ram16_set(0x50, 0);
    for (;;) {
        uint16_t b = ram16(C1B_BOMBLIST + ram16(0x50));
        g_cpu->x = ram16(0x50); g_cpu->a = b;
        if (b == 0xFFFF) { SetNZ16(0); SetFlag(FC, 1); break; }
        ram16_set(0x97, b);
        uint16_t f = ind16(0x97, 0);
        if (!(f & 0x5100) && (f & 0x0800)) CallLong(0xC1722A);
        ram16_set(0x50, ram16(0x50) + 2);
    }
    Ret_RTL();
}

/* ===== helpers for the chaser / path code (C1:7xxx-8Fxx) ===== */
#define C1B_W(a)       ram16(0x7E0000 | (a))
#define C1B_WSET(a, v) ram16_set(0x7E0000 | (a), (v))
static uint16_t c1b_sbc(uint16_t a, uint16_t b, int c) { return c1b_adc(a, (uint16_t)~b, c); }
/* x = 2 (bit 0), $FFFE (bit 1), $80 (bit 2), else $FF80 */
static uint16_t c1b_dir(uint16_t b) { return (b & 1) ? 2 : (b & 2) ? 0xFFFE : (b & 4) ? 0x80 : 0xFF80; }
/* Tile probe, the pattern "bit #$80 / cmp #$43 / BlastMap" (C from the last cmp that ran). */
static int c1b_blockedA(uint16_t x)
{
    uint16_t t = ram16(TileMap + x), bm;
    g_cpu->x = x;
    if (t & 0x80) { c1b_lda(t); return 1; }
    c1b_cmp(t, 0x43);
    g_cpu->a = t;
    if (t == 0x43) return 1;
    bm = ram16(BlastMap + x);
    c1b_lda(bm);
    return bm != 0;
}
/* "cmp #$43 / cmp #$01 / bit #$80 / BlastMap" (side cells of the corridor scans). */
static int c1b_blockedB(uint16_t x)
{
    uint16_t t = ram16(TileMap + x);
    c1b_cmp(t, 0x43);
    if (t == 0x43) return 1;
    c1b_cmp(t, 1);
    if (t == 1) return 1;
    if (t & 0x80) return 1;
    return ram16(BlastMap + x) != 0;
}
/* "cmp #$E / cmp #$43 / cmp #$01 / bit #$80" (the cell itself); 1 = stop. */
static int c1b_blockedC(uint16_t x)
{
    uint16_t t = ram16(TileMap + x);
    g_cpu->a = t;
    c1b_cmp(t, 0x0E);
    if (t == 0x0E) return 1;
    c1b_cmp(t, 0x43);
    if (t == 0x43) return 1;
    c1b_cmp(t, 1);
    if (t == 1) return 1;
    SetFlag(FZ, !(t & 0x80));
    return (t & 0x80) != 0;
}
/* "cmp #$43 / bit #$80" (tile only). */
static int c1b_blockedD(uint16_t x)
{
    uint16_t t = ram16(TileMap + x);
    g_cpu->x = x; g_cpu->a = t;
    c1b_cmp(t, 0x43);
    if (t == 0x43) return 1;
    SetFlag(FZ, !(t & 0x80));
    return (t & 0x80) != 0;
}
/* "bit #$80 / cmp #$43" (7973's neighbour count). */
static int c1b_blockedE(uint16_t x)
{
    uint16_t t = ram16(TileMap + x);
    if (t & 0x80) return 1;
    c1b_cmp(t, 0x43);
    return t == 0x43;
}
/* $52 = the centre box of the object's speed class (table C5:D900 by +$46). */
static void c1b_setbox(void)
{
    uint16_t xi = (uint16_t)(obj_r(0x46) << 1), v = PeekLong16(0xC5D900 + xi);
    ram16_set(0x52, v);
    g_cpu->y = 0x46; g_cpu->x = xi; c1b_lda(v);
}

/* C1:7F62  The free-cell count (+$40) of the first direction bit set in $7E5DB0; C = count >= 3. */
static void k_C17F62(void)
{
    uint16_t b = C1B_W(0x5DB0), v;
    if (b & 1) v = C1B_W(0x5DA0);
    else if (b & 2) v = C1B_W(0x5DA2);
    else if (b & 4) v = C1B_W(0x5DA6);
    else v = C1B_W(0x5DA4);
    ram16_set(0x40, v);
    c1b_lda(v & 0xFF);
    c1b_cmp(v & 0xFF, 3);
}
static void sub_C17F62(void) { k_C17F62(); Ret_RTL(); }

/* C1:7FB8/7FE7/8016/8045  Free run from $5E in one direction: counts cells (to $7E5DA2/A4/A6/A0) until
 * a blast cell or a wall; $50 = the last cell. */
static void c1b_run(uint16_t delta, uint16_t cnt)
{
    C1B_WSET(cnt, 0);
    ram16_set(0x50, ram16(0x5E));
    for (;;) {
        uint16_t x = c1b_adc(ram16(0x50), delta, 0);
        ram16_set(0x50, x);
        g_cpu->x = x;
        uint16_t bm = ram16(BlastMap + x);
        if (bm) { c1b_lda(bm); return; }
        uint16_t t = ram16(TileMap + x);
        if (t & 0x80) { c1b_lda(t); return; }
        C1B_WSET(cnt, C1B_W(cnt) + 1);
    }
}
static void k_C17FB8(void) { c1b_run(0xFFFE, 0x5DA2); }
static void k_C17FE7(void) { c1b_run(0xFF80, 0x5DA4); }
static void k_C18016(void) { c1b_run(0x0080, 0x5DA6); }
static void k_C18045(void) { c1b_run(0x0002, 0x5DA0); }
static void sub_C17FB8(void) { k_C17FB8(); Ret_RTL(); }
static void sub_C17FE7(void) { k_C17FE7(); Ret_RTL(); }
static void sub_C18016(void) { k_C18016(); Ret_RTL(); }
static void sub_C18045(void) { k_C18045(); Ret_RTL(); }

/* C1:7FA0  All four free runs from the cell of the object ($5E). */
static void k_C17FA0(void)
{
    ram16_set(0x5E, obj_r(0xA8));
    k_C17FE7(); k_C18016(); k_C18045(); k_C17FB8();
}
static void sub_C17FA0(void) { k_C17FA0(); Ret_RTL(); }

/* C1:7850  Distance of the object to P1: dominant axis as direction bits in $7E5DB0/$5DAA
 * (x: 2 right / 1 left, y: 8 down / 4 up), both candidates in $5DB2 (x) / $5DB4 (y). */
static void k_C17850(void)
{
    uint16_t x = 2, a;
    a = c1b_sbc(obj_r(0x10), C1B_W(0x8010), 1);
    if (a & 0x8000) { a = (uint16_t)(~a + 1); x = 1; }
    ram16_set(0x40, a);
    C1B_WSET(0x5DB2, x);
    x = 8;
    a = c1b_sbc(obj_r(0x18), C1B_W(0x8018), 1);
    if (a & 0x8000) { a = (uint16_t)(~a + 1); x = 4; }
    ram16_set(0x42, a);
    C1B_WSET(0x5DB4, x);
    uint16_t y = C1B_W(0x5DB2);
    c1b_cmp(ram16(0x42), ram16(0x40));
    if (ram16(0x42) >= ram16(0x40)) y = C1B_W(0x5DB4);
    C1B_WSET(0x5DB0, y);
    C1B_WSET(0x5DAA, y);
    g_cpu->x = x; g_cpu->y = y; g_cpu->a = y; SetNZ16(y);
}
static void sub_C17850(void) { k_C17850(); Ret_RTL(); }

/* C1:79E2  Stop at the cell centre, face the direction (+$6C): +$6A = 2/6/4/0, +$0C = 0, +$68 bit 15 off. */
static void k_C179E2(void)
{
    CallLong(0xC18074);
    uint16_t b = obj_r(0x6C);
    uint16_t xv = (b & 1) ? 2 : (b & 2) ? 6 : (b & 4) ? 4 : 0;
    obj_w(0x6A, xv);
    obj_w(0x0C, 0);
    uint16_t v = obj_r(0x68) & 0x7FFF;
    obj_w(0x68, v);
    g_cpu->x = xv; g_cpu->y = 0x68; c1b_lda(v);
}
static void sub_C179E2(void) { k_C179E2(); Ret_RTL(); }

/* C1:78A4  Pick the walking direction toward P1 ($7E5DB0), or the other axis ($5DB2/$5DB4);
 * $7E5DAA = the choice, $5DAC = $4000 (stuck: turn round) / $8000 (cannot move). */
static void k_C178A4(void)
{
    C1B_WSET(0x5DAC, 0);
    k_C17FA0();
    uint16_t cell = obj_r(0xA8), t, x;
    g_cpu->y = 0xA8;
    ram16_set(0x5E, cell);
    x = c1b_adc(c1b_dir(C1B_W(0x5DB0)), cell, 0);
    g_cpu->x = x;
    t = ram16(TileMap + x);
    if (!(t & 0x80) && t != 0x43 && ram16(BlastMap + x) == 0) { k_C17F62(); return; }
    uint16_t v = C1B_W(0x5DB2);
    ram16_set(0x40, v);
    if (v == C1B_W(0x5DB0)) { v = C1B_W(0x5DB4); ram16_set(0x40, v); }
    x = c1b_adc(c1b_dir(v), cell, 0);
    g_cpu->x = x;
    t = ram16(TileMap + x);
    if (!(t & 0x80)) {
        c1b_cmp(t, 0x43);
        if (t != 0x43 && ram16(BlastMap + x) == 0) {
            c1b_lda(v);
            C1B_WSET(0x5DAA, v);
            return;
        }
    }
    g_cpu->x = cell;
    uint16_t bm = ram16(BlastMap + cell);
    if (bm == 0) {
        t = ram16(TileMap + cell);
        c1b_lda(t); c1b_cmp(t, 0x43);
        if (t != 0x43) {
            CallLong(0xC179E2);
            C1B_WSET(0x5DAC, 0x4000);
            g_cpu->y = 0xEC;
            obj_w(0xEC, 0xFFFF);
            c1b_lda(0xFFFF);
            return;
        }
    }
    c1b_lda(0x8000);
    C1B_WSET(0x5DAC, 0x8000);
}
static void sub_C178A4(void) { k_C178A4(); Ret_RTL(); }

/* C1:7973  Counts the walled neighbours of the object's cell in $42; all but one: C180F1. */
static void k_C180F1(void);
static void k_C17973(void)
{
    ram16_set(0x42, 0);
    ram16_set(0x40, obj_r(0xA8));
    static const uint16_t d[4] = { 2, 0xFFFE, 0x80, 0xFF80 };
    for (int i = 0; i < 4; i++) {
        uint16_t x = c1b_adc(ram16(0x40), d[i], 0);
        g_cpu->x = x;
        if (c1b_blockedE(x)) ram16_set(0x42, ram16(0x42) + 1);
    }
    uint16_t n = ram16(0x42);
    g_cpu->y = 0xA8;
    c1b_lda(n); c1b_cmp(n, 3);
    if (n == 3) k_C180F1();
}
static void sub_C17973(void) { k_C17973(); Ret_RTL(); }

/* C1:7BC9/7C01/7C39/7C71  Start walking along a corridor: face dir, stop unless already, set the target
 * cell (the cell + count * step), $7E5DC8 = dir, $5DCA = the corridor flags. */
static void c1b_walkto(uint16_t dirv, uint32_t startaddr, uint16_t cnt, uint16_t step, uint16_t flagsrc)
{
    if (obj_r(0x6C) != dirv) CallLong(0xC18074);
    CallLong(startaddr);
    uint16_t x = C1B_W(cnt), a = obj_r(0xA8);
    do { a = adc16(a, step, 0); x--; } while (x);
    SetFlag(FC, fc); SetFlag(FV, fv);
    obj_w(0x4C, a);
    C1B_WSET(0x5DC8, dirv);
    C1B_WSET(0x5DCA, C1B_W(flagsrc));
    c1b_lda(C1B_W(flagsrc)); g_cpu->x = 0; g_cpu->y = 0x4C;
}
static void sub_C17BC9(void) { c1b_walkto(1, 0xC18290, 0x5DBA, 2, 0x5DB8); Ret_RTL(); }
static void sub_C17C01(void) { c1b_walkto(2, 0xC182E1, 0x5DBE, 0xFFFE, 0x5DBC); Ret_RTL(); }
static void sub_C17C39(void) { c1b_walkto(4, 0xC18310, 0x5DC6, 0x80, 0x5DC4); Ret_RTL(); }
static void sub_C17C71(void) { c1b_walkto(8, 0xC1833F, 0x5DC2, 0xFF80, 0x5DC0); Ret_RTL(); }

/* C1:7CA9/7D5B/7E08/7EB5  Corridor scan from the object's cell: up / down / left / right (step
 * delta); flags word f (bit 15: dead end reached, bit 1/0: side exits), count c. */
static void c1b_corridor(uint16_t delta, uint16_t s1, uint16_t s2, uint16_t f, uint16_t c, int bound)
{
    C1B_WSET(f, 0);
    C1B_WSET(c, 0);
    uint16_t cell = obj_r(0xA8);
    g_cpu->y = 0xA8;
    ram16_set(0x50, cell);
    for (;;) {
        uint16_t x = c1b_adc(ram16(0x50), delta, 0);
        ram16_set(0x50, x);
        g_cpu->a = x;
        if (bound) {
            c1b_cmp(x, 0x2000);
            if (x >= 0x2000) return;
        }
        g_cpu->x = x;
        if (c1b_blockedC(x)) return;
        C1B_WSET(c, C1B_W(c) + 1);
        uint16_t bm = ram16(BlastMap + x);
        c1b_lda(bm);
        if (bm == 0) { uint16_t v = C1B_W(f) | 0x8000; C1B_WSET(f, v); c1b_lda(v); return; }
        x = c1b_adc(ram16(0x50), s1, 0);
        g_cpu->x = x;
        if (!c1b_blockedB(x)) { uint16_t v = (C1B_W(f) | 0x8002) & 0xFFFE; C1B_WSET(f, v); c1b_lda(v); return; }
        x = c1b_adc(ram16(0x50), s2, 0);
        g_cpu->x = x;
        if (!c1b_blockedB(x)) { uint16_t v = C1B_W(f) | 0x8003; C1B_WSET(f, v); c1b_lda(v); return; }
    }
}
static void k_C17CA9(void) { c1b_corridor(0xFF80, 0xFFFE, 0x0002, 0x5DC0, 0x5DC2, 1); }
static void k_C17D5B(void) { c1b_corridor(0x0080, 0xFFFE, 0x0002, 0x5DC4, 0x5DC6, 0); }
static void k_C17E08(void) { c1b_corridor(0xFFFE, 0xFF80, 0x0080, 0x5DBC, 0x5DBE, 0); }
static void k_C17EB5(void) { c1b_corridor(0x0002, 0xFF80, 0x0080, 0x5DB8, 0x5DBA, 0); }
static void sub_C17CA9(void) { k_C17CA9(); Ret_RTL(); }
static void sub_C17D5B(void) { k_C17D5B(); Ret_RTL(); }
static void sub_C17E08(void) { k_C17E08(); Ret_RTL(); }
static void sub_C17EB5(void) { k_C17EB5(); Ret_RTL(); }

/* C1:7B67  Corridor scans in all four directions; none leads anywhere: turn round ($4000), else
 * take the first direction with a way (bit 15 of its flags) -> walk there. */
static void k_C17B67(void)
{
    k_C17EB5(); k_C17E08(); k_C17CA9(); k_C17D5B();
    uint16_t a = C1B_W(0x5DB8) | C1B_W(0x5DBC) | C1B_W(0x5DC4) | C1B_W(0x5DC0);
    if (!(a & 0x8000)) {
        k_C179E2();
        C1B_WSET(0x5DAC, 0x4000);
        c1b_lda(0x4000);
        return;
    }
    C1B_WSET(0x5DAC, C1B_W(0x5DAC) | 0x2000);
    if (C1B_W(0x5DB8) & 0x8000) CallLong(0xC17BC9);
    else if (C1B_W(0x5DBC) & 0x8000) CallLong(0xC17C01);
    else if (C1B_W(0x5DC4) & 0x8000) CallLong(0xC17C39);
    else CallLong(0xC17C71);
}
static void sub_C17B67(void) { k_C17B67(); Ret_RTL(); }

/* C1:7B34  Start the walk the corridor scan chose ($5DC8 direction class, $5DCA bit 0). */
static void k_C17B34(void)
{
    CallLong(0xC18074);
    uint16_t a = C1B_W(0x5DC8);
    c1b_cmp(a, 4);
    if (a < 4) CallLong((C1B_W(0x5DCA) & 1) ? 0xC18310 : 0xC1833F);
    else       CallLong((C1B_W(0x5DCA) & 1) ? 0xC18290 : 0xC182E1);
}
static void sub_C17B34(void) { k_C17B34(); Ret_RTL(); }

/* C1:7B0D  Without $5DAC bit 13: C17B67; else bit 1 of $5DCA: C17B34; $5DAC &= $0FFF. */
static void k_C17B0D(void)
{
    if (!(C1B_W(0x5DAC) & 0x2000)) { k_C17B67(); return; }
    if (C1B_W(0x5DCA) & 2) k_C17B34();
    uint16_t m = C1B_W(0x5DAC) & 0x0FFF;
    C1B_WSET(0x5DAC, m);
    c1b_lda(m);
}
static void sub_C17B0D(void) { k_C17B0D(); Ret_RTL(); }

/* C1:7A1F  Stuck chaser: count walls (C17973); on a blast/bomb cell give up ($8000), else try
 * the two directions $5DB2 / $5DB4 and walk. */
static void k_C17A1F(void)
{
    k_C17973();
    uint16_t x = obj_r(0xA8), t, v, bm = 0;
    g_cpu->y = 0xA8; g_cpu->x = x;
    t = ram16(TileMap + x);
    c1b_lda(t); c1b_cmp(t, 0x43);
    if (t != 0x43) { bm = ram16(BlastMap + x); c1b_lda(bm); }
    if (t == 0x43 || bm != 0) {
        c1b_lda(0x8000);
        C1B_WSET(0x5DAC, 0x8000);
        k_C17B0D();
        return;
    }
    v = C1B_W(0x5DB2);
    x = c1b_adc(c1b_dir(v), obj_r(0xA8), 0);
    if (!c1b_blockedA(x)) {
        c1b_lda(C1B_W(0x5DB2));
        C1B_WSET(0x5DAA, C1B_W(0x5DB2));
    } else {
        v = C1B_W(0x5DB4);
        x = c1b_adc(c1b_dir(v), obj_r(0xA8), 0);
        if (c1b_blockedA(x)) return;
        c1b_lda(C1B_W(0x5DB4));
        C1B_WSET(0x5DAA, C1B_W(0x5DB4));
    }
    uint16_t w = C1B_W(0x5DAC) & 0xBFFF;
    C1B_WSET(0x5DAC, w);
    c1b_lda(w);
    CallLong(0xC18074);
    g_cpu->y = 0xEC;
    obj_w(0xEC, 1);
    uint16_t d = C1B_W(0x5DAA);
    c1b_lda(d);
    CallLong((d & 1) ? 0xC18290 : (d & 2) ? 0xC182E1 : (d & 4) ? 0xC18310 : 0xC1833F);
}
static void sub_C17A1F(void) { k_C17A1F(); Ret_RTL(); }

/* C1:77D0  One chaser decision: aim at P1 (7850, 78A4 unless a state is pending), then act on
 * $5DAC: $4000 stuck -> 7A1F, $8000 -> 7B0D, else head for $5DAA (stop, new direction, C set) or
 * keep going (C clear, target cell = next). */
static void k_C177D0(void)
{
    C1B_WSET(0x5D9E, 0);
    if ((C1B_W(0x5DAC) & 0xC000) == 0) { k_C17850(); k_C178A4(); }
    uint16_t s = C1B_W(0x5DAC);
    if (s & 0x4000) { k_C17A1F(); return; }
    if (s & 0x8000) { k_C17B0D(); return; }
    uint16_t a = obj_r(0x6C), d = C1B_W(0x5DAA);
    g_cpu->a = a; g_cpu->y = 0x6C;
    c1b_cmp(a, d);
    if (a == d) {
        uint16_t r = c1b_adc(obj_r(0xA8), obj_r(0x4A), 0);
        obj_w(0x4C, r);
        g_cpu->a = r; g_cpu->y = 0x4C; SetNZ16(0x4C);
        SetFlag(FC, 0);
        return;
    }
    CallLong(0xC18074);
    d = C1B_W(0x5DAA);
    CallLong((d & 1) ? 0xC18290 : (d & 2) ? 0xC182E1 : (d & 4) ? 0xC18310 : 0xC1833F);
    SetFlag(FC, 1);
}
static void sub_C177D0(void) { k_C177D0(); Ret_RTL(); }

/* C1:8290/82E1/8310/833F  Set a direction (+$6C 1/2/4/8, animation +$6A, step +$4A, target cell +$4C)
 * and the velocity. */
static void c1b_setdir(uint16_t dirv, uint16_t anim, uint16_t step)
{
    obj_w(0x6C, dirv);
    obj_w(0x6A, anim);
    obj_w(0x4A, step);
    obj_w(0x4C, c1b_adc(obj_r(0xA8), step, 0));
    CallLong(0xC182BF);
    CallLong(0xC1640A);
}
static void sub_C18290(void) { c1b_setdir(1, 0x0A, 0x0002); Ret_RTL(); }
static void sub_C182E1(void) { c1b_setdir(2, 0x0E, 0xFFFE); Ret_RTL(); }
static void sub_C18310(void) { c1b_setdir(4, 0x0C, 0x0080); Ret_RTL(); }
static void sub_C1833F(void) { c1b_setdir(8, 0x08, 0xFF80); Ret_RTL(); }

/* C1:82BF  Object position = centre of its cell (+$A8): x +$10, y +$18; +$68 bit 15 off. */
static void sub_C182BF(void)
{
    g_cpu->y = 0xA8; g_cpu->a = obj_r(0xA8);
    CallLong(0xC0EE1C);
    obj_w(0x10, ram16(0x42));
    obj_w(0x18, ram16(0x44));
    uint16_t v = obj_r(0x68) & 0x7FFF;
    obj_w(0x68, v);
    g_cpu->y = 0x68; c1b_lda(v);
    Ret_RTL();
}

/* C1:7755  Chaser at a cell: snap the cross axis; wall/bomb ahead -> stop; at the cell centre decide
 * (177D0) and act on the result (180D0). */
static void k_C17755(void)
{
    CallLong(0xC177AD);
    uint16_t x = obj_r(0x4C), t = ram16(TileMap + x);
    g_cpu->x = x;
    c1b_cmp(t, 0x43);
    if (t == 0x43 || (t & 0x80)) {
        CallLong(0xC18074);
        obj_w(0x4C, obj_r(0xA8));
    } else {
        uint16_t a = obj_r(0xA8);
        g_cpu->a = a; g_cpu->y = 0x4C;
        c1b_cmp(a, obj_r(0x4C));
        if (a != obj_r(0x4C)) return;
        c1b_setbox();
        CallLong(0xC19BFB);
        if (!GetFlag(FC)) return;
    }
    k_C177D0();
    CallLong(0xC180D0);
}
static void sub_C17755(void) { k_C17755(); Ret_RTL(); }

/* C1:8098  Do the next two cells ahead (+$4A steps, $40/$42) stay free? C clear = yes. */
static void k_C18098(void)
{
    ram16_set(0x40, obj_r(0xA8));
    ram16_set(0x42, 2);
    g_cpu->y = 0x4A;
    for (;;) {
        uint16_t x = c1b_adc(obj_r(0x4A), ram16(0x40), 0);
        ram16_set(0x40, x);
        g_cpu->x = x;
        uint16_t t = ram16(TileMap + x);
        g_cpu->a = t;
        int blocked = 0;
        c1b_cmp(t, 0x43);
        if (t == 0x43) blocked = 1;
        else {
            c1b_cmp(t, 1);
            if (t == 1) blocked = 1;
            else {
                SetFlag(FZ, !(t & 0x80));
                if (t & 0x80) blocked = 1;
                else {
                    uint16_t bm = ram16(BlastMap + x);
                    c1b_lda(bm);
                    if (bm) blocked = 1;
                }
            }
        }
        if (blocked) { SetFlag(FC, 1); return; }
        uint16_t n = ram16(0x42) - 1;
        ram16_set(0x42, n);
        SetNZ16(n);
        if (!n) { SetFlag(FC, 0); return; }
    }
}
static void sub_C18098(void) { k_C18098(); Ret_RTL(); }

/* C1:813D  Is there an object in ObjectList ($7E2620) with +$7E bit 8 or type $29 on this cell?
 * C set = yes. */
static void k_C1813D(void)
{
    ram8_set(0xA8, 0x7E);
    ram16_set(0x68, 0);
    uint16_t yy = g_cpu->y;
    for (;;) {
        uint16_t o = C1B_W(0x2620 + ram16(0x68));
        g_cpu->x = ram16(0x68); g_cpu->a = o;
        c1b_cmp(o, 0xFFFF);
        if (o == 0xFFFF) { g_cpu->y = yy; SetFlag(FC, 0); return; }
        c1b_cmp(o, 0x8400);
        if (o >= 0x8400) {
            ram16_set(0xA6, o);
            yy = 0x7E;
            uint16_t f = ind16(0xA6, 0x7E);
            int hit = (f & 0x100) != 0;
            if (!hit) hit = (f & 0x3F) == 0x29;
            if (hit) {
                yy = 0xA8;
                ram16_set(0x66, obj_r(0xA8));
                uint16_t a = ind16(0xA6, 0xA8);
                if (a == ram16(0x66)) {
                    g_cpu->a = a; g_cpu->y = yy; SetNZ16(0); SetFlag(FC, 1); return;
                }
            }
        }
        ram16_set(0x68, ram16(0x68) + 2);
    }
}
static void sub_C1813D(void) { k_C1813D(); Ret_RTL(); }

/* C1:81BB  The enemy's bomb object at [$7C]: $8800, +2 = $5C, +$A = $5E, +4 = $48, +8 = 1,
 * +7 = enemy +$F2, +6 = 1, +$C = $10. */
static void sub_C181BB(void)
{
    ind16_set(0x7C, 0, 0x8800);
    ind16_set(0x7C, 2, ram16(0x5C));
    ind16_set(0x7C, 0x0A, ram16(0x5E));
    ind16_set(0x7C, 4, 0x48);
    ind16_set(0x7C, 8, 1);
    ind8_set(0x7C, 7, ind8(0x6A, 0xF2));
    ind8_set(0x7C, 6, 1);
    ind16_set(0x7C, 0x0C, 0x10);
    g_cpu->y = 0x0C; c1b_lda(0x10);
    SetNZ16(0x0C);
    Ret_RTL();
}

/* C1:8184  The chaser lays a bomb on its own cell: $5E = cell, $5C = C16631, slot, object, four
 * blasts, tile $43. */
static void k_C18184(void)
{
    ram16_set(0x5E, obj_r(0xA8));
    CallLong(0xC16631);
    ram16_set(0x5C, g_cpu->a);
    CallLong(0xC1278C);
    if (GetFlag(FC)) return;
    CallLong(0xC181BB);
    CallLong(0xC0323F);
    CallLong(0xC032E5);
    CallLong(0xC03386);
    CallLong(0xC03423);
    uint16_t cell = obj_r(0xA8);
    ram16_set(TileMap + cell, 0x43);
    g_cpu->y = 0xA8; g_cpu->x = cell; c1b_lda(0x43);
}
static void sub_C18184(void) { k_C18184(); Ret_RTL(); }

/* C1:80F1  A waiting chaser (+$50 = 0, +$F1 bombs left, not on tile bit 6, nobody on the cell):
 * lays a bomb (+$F1 -1, +$F8 +1). */
static void k_C180F1(void)
{
    uint16_t v50 = obj_r(0x50);
    g_cpu->y = 0x50; c1b_lda(v50);
    if (v50 != 0) return;
    g_cpu->y = 0xF1;
    if (ind8(0x6A, 0xF1) == 0) { SetNZ8(0); return; }
    uint16_t cell = obj_r(0xA8), t = ram16(TileMap + cell);
    g_cpu->y = 0xA8; g_cpu->x = cell; c1b_lda(t);
    if (t & 0x40) return;
    SetFlag(FZ, 1);
    k_C1813D();
    if (GetFlag(FC)) return;
    obj_w(0xEC, obj_r(0xEA));
    obj_w(0xF1, obj_r(0xF1) - 1);
    ind8_set(0x6A, 0xF8, ind8(0x6A, 0xF8) + 1);
    k_C18184();
}
static void sub_C180F1(void) { k_C180F1(); Ret_RTL(); }

/* C1:80D0  After a move: when the way ahead is free count down +$EC (reload +$EA); at 0 lay a bomb. */
static void k_C180D0(void)
{
    k_C18098();
    if (GetFlag(FC)) return;
    uint16_t a = obj_r(0xEC);
    g_cpu->y = 0xEC; c1b_lda(a);
    if (a == 0) { k_C180F1(); return; }
    if (a & 0x8000) { a = obj_r(0xEA); obj_w(0xEC, a); c1b_lda(a); }
    a--;
    c1b_lda(a);
    if (a == 0) { k_C180F1(); return; }
    obj_w(0xEC, a);
}
static void sub_C180D0(void) { k_C180D0(); Ret_RTL(); }

/* C1:86A6  Back to wandering: clears $5D9A, the two P1-tracking words ($8020/22/28/30/32), +$0C, +$68,
 * +$C0, +$D0, +$EC, +$50; animation $C. */
static void k_C186A6(void)
{
    C1B_WSET(0x5D9A, 0);
    C1B_WSET(0x8020, 0); C1B_WSET(0x8022, 0); C1B_WSET(0x8028, 0); C1B_WSET(0x8030, 0); C1B_WSET(0x8032, 0);
    obj_w(0x0C, 0); obj_w(0x68, 0); obj_w(0xC0, 0); obj_w(0xD0, 0); obj_w(0xEC, 0); obj_w(0x50, 0);
    obj_w(0x6A, 0x0C);
    c1b_lda(0x0C); g_cpu->y = 0x6A; SetNZ16(0x6A);
}
static void sub_C186A6(void) { k_C186A6(); Ret_RTL(); }

/* C1:867B  Like 86A6 but only +$EC and the low nibble of +$C0 are touched. */
static void k_C1867B(void)
{
    C1B_WSET(0x5D9A, 0);
    C1B_WSET(0x8020, 0); C1B_WSET(0x8022, 0); C1B_WSET(0x8028, 0); C1B_WSET(0x8030, 0); C1B_WSET(0x8032, 0);
    obj_w(0xEC, 0);
    uint16_t v = obj_r(0xC0) & 0xFFF0;
    obj_w(0xC0, v);
    g_cpu->y = 0xC0; c1b_lda(v);
}
static void sub_C1867B(void) { k_C1867B(); Ret_RTL(); }

/* C1:861F  From the direction bits in $50 (1 right, 2 left, 4 down, 8 up): $8028 = $200/$100/$800/$400,
 * $8020/22/30/32 = (0, $8FFF, 0, 0) for horizontal, (0, 0, 0, $8FFF) for vertical. C = $50 >= 4. */
static void k_C1861F(void)
{
    uint16_t d = ram16(0x50);
    g_cpu->x = (d & 1) ? 0x200 : (d & 2) ? 0x100 : (d & 4) ? 0x800 : 0x400;
    C1B_WSET(0x8028, g_cpu->x);
    C1B_WSET(0x8020, 0); C1B_WSET(0x8022, 0x8FFF);
    C1B_WSET(0x8030, 0); C1B_WSET(0x8032, 0);
    g_cpu->a = d;
    c1b_cmp(d, 4);
    if (d < 4) return;
    C1B_WSET(0x8030, 0); C1B_WSET(0x8032, 0x8FFF);
    C1B_WSET(0x8020, 0); C1B_WSET(0x8022, 0);
    c1b_lda(0);
}
static void sub_C1861F(void) { k_C1861F(); Ret_RTL(); }

/* C1:85D5  The chaser has seen P1: sub_C1C6CE, claim $5D9A/$5D9C, +$C0 bit 0, +$BE = 0, direction
 * tracking words, stop, animation $12. */
static void k_C185D5(void)
{
    CallLong(0xC1C6CE);
    C1B_WSET(0x5D9A, 0x8000);
    C1B_WSET(0x5D9C, ram16(0x6A));
    obj_w(0xC0, obj_r(0xC0) | 1);
    obj_w(0xBE, 0);
    k_C1861F();
    obj_w(0x0C, 0);
    obj_w(0x68, obj_r(0x68) & 0x7FFF);
    obj_w(0x50, 0);
    obj_w(0x6A, 0x12);
    c1b_lda(0x12); g_cpu->y = 0x6A; SetNZ16(0x6A);
}
static void sub_C185D5(void) { k_C185D5(); Ret_RTL(); }

/* C1:8559  Seen P1: if another chaser holds $5D9A (bit 15) go back to wandering (C clear), else take over
 * (C set). */
static void k_C18559(void)
{
    if ((C1B_W(0x5D9A) & 0x8000) && C1B_W(0x5D9C) != ram16(0x6A)) {
        k_C186A6();
        SetFlag(FC, 0);
        return;
    }
    k_C185D5();
    SetFlag(FC, 1);
}
static void sub_C18559(void) { k_C18559(); Ret_RTL(); }

/* C1:8520  Wandering chaser at a cell centre looks for P1 (SeesP1, range 4): C set = it started a chase. */
static void k_C18520(void)
{
    uint16_t pw = C1B_W(0x8000);
    if (pw & 0x0800) { c1b_lda(pw); SetFlag(FC, 0); return; }
    c1b_setbox();
    CallLong(0xC19BFB);
    if (!GetFlag(FC)) { SetFlag(FC, 0); return; }
    C1B_WSET(0x5D96, 4);
    C1B_WSET(0x5D98, 0);
    c1b_lda(0);
    CallLong(0xC18AF9);
    if (!GetFlag(FC)) { SetFlag(FC, 0); return; }
    k_C18559();
}
static void sub_C18520(void) { k_C18520(); Ret_RTL(); }

/* C1:84F7  A chasing enemy: still sees P1 and < $140 frames: C set; else back to wandering. */
static void k_C184F7(void)
{
    C1B_WSET(0x5D96, 4);
    C1B_WSET(0x5D98, 0);
    c1b_lda(0);
    CallLong(0xC18AF9);
    if (GetFlag(FC)) {
        uint16_t n = obj_r(0xBE) + 1;
        obj_w(0xBE, n);
        g_cpu->y = 0xBE; c1b_lda(n);
        c1b_cmp(n, 0x140);
        if (n < 0x140) { SetFlag(FC, 1); return; }
    }
    k_C186A6();
    SetFlag(FC, 0);
}
static void sub_C184F7(void) { k_C184F7(); Ret_RTL(); }

/* C1:84B0  Every enemy tick: +$EC + 1; below $40: C clear. Later: with +$C0 bit 12 (hurt) release the
 * chase once (bit 3); else chasing (+$C0 bit 0) -> 84F7, wandering -> 8520. C set = the enemy
 * is busy chasing. */
static void k_C184B0(void)
{
    uint16_t a = obj_r(0xEC) + 1;
    obj_w(0xEC, a);
    g_cpu->y = 0xEC; c1b_lda(a);
    c1b_cmp(a, 0x40);
    if (a < 0x40) { SetFlag(FC, 0); return; }
    a = obj_r(0xC0);
    g_cpu->y = 0xC0; c1b_lda(a);
    if (a & 0x1000) {
        if (!(a & 1)) SetFlag(FZ, 1);
        else if (!(a & 8)) {
            k_C1867B();
            uint16_t v = obj_r(0xC0) | 8;
            obj_w(0xC0, v);
            g_cpu->y = 0xC0; c1b_lda(v);
        }
        SetFlag(FC, 0);
        return;
    }
    if (a & 1) k_C184F7(); else k_C18520();
}
static void sub_C184B0(void) { k_C184B0(); Ret_RTL(); }

/* C1:8573/8F11  Face the direction (+$6C) when it changed since +$DA: remember it, +$68 bit 15 off, +$50 = 0,
 * animation +$6A from the table (A/E/C/8 resp. 16/1A/18/14). C = (+$6C >= +$DA). */
static void c1b_face(uint16_t a0, uint16_t a1, uint16_t a2, uint16_t a3)
{
    uint16_t d = obj_r(0x6C), old = obj_r(0xDA);
    g_cpu->a = d; g_cpu->y = 0xDA;
    c1b_cmp(d, old);
    if (d == old) return;
    obj_w(0xDA, d);
    obj_w(0x68, obj_r(0x68) & 0x7FFF);
    obj_w(0x50, 0);
    uint16_t xv = (d & 1) ? a0 : (d & 2) ? a1 : (d & 4) ? a2 : a3;
    obj_w(0x6A, xv);
    g_cpu->x = xv; g_cpu->a = xv; g_cpu->y = 0x6A; SetNZ16(0x6A);
}
static void sub_C18573(void) { c1b_face(0x0A, 0x0E, 0x0C, 0x08); Ret_RTL(); }
static void sub_C18F11(void) { c1b_face(0x16, 0x1A, 0x18, 0x14); Ret_RTL(); }

/* C1:89CA  Enemy bomb object at [$7C]: type $8020 (+$8024 when $50), +2 = $5C, +4 = 1, +6 = $301 ($901
 * from world 4), +$A = $5E, +$C = 4. C = stage >= $40. */
static void sub_C189CA(void)
{
    ind16_set(0x7C, 0, ram16(0x50) ? 0x8024 : 0x8020);
    ind16_set(0x7C, 2, ram16(0x5C));
    ind16_set(0x7C, 4, 1);
    uint16_t st = ram16(0x1A);
    c1b_cmp(st, 0x40);
    ind16_set(0x7C, 6, st >= 0x40 ? 0x901 : 0x301);
    ind16_set(0x7C, 0x0A, ram16(0x5E));
    ind16_set(0x7C, 0x0C, 4);
    g_cpu->x = st >= 0x40 ? 0x901 : 0x301; c1b_lda(4); g_cpu->y = 0x0C; SetNZ16(0x0C);
    Ret_RTL();
}

/* ===== chase detours: C1:8Bxx-9010 ===== */

/* C1:8D99 / 8DCF  Turn onto the cross axis: $42 = $80 (or $FF80 when +$DE) -> dir 4 (8); / $42 = 2 (or
 * $FFFE when +$DC) -> dir 1 (2). Target cell +$4C = cell + $42, velocity. */
static void k_C18D99(void)
{
    uint16_t s = 0x80, x = 4;
    if (obj_r(0xDE)) { s = 0xFF80; x = 8; }
    ram16_set(0x42, s);
    obj_w(0x6C, x);
    obj_w(0x4A, s);
    obj_w(0x4C, c1b_adc(obj_r(0xA8), s, 0));
    CallLong(0xC1640A);
}
static void k_C18DCF(void)
{
    uint16_t s = 2, x = 1;
    if (obj_r(0xDC)) { s = 0xFFFE; x = 2; }
    ram16_set(0x42, s);
    obj_w(0x6C, x);
    obj_w(0x4A, s);
    obj_w(0x4C, c1b_adc(obj_r(0xA8), s, 0));
    CallLong(0xC1640A);
}
static void sub_C18D99(void) { k_C18D99(); Ret_RTL(); }
static void sub_C18DCF(void) { k_C18DCF(); Ret_RTL(); }

/* C1:8CE8 / 8CFB  Same speed ($4A = $42)? nothing; else stop at the centre and turn (8DCF / 8D99). C clear. */
static void k_C18CE8(void)
{
    uint16_t a = obj_r(0x4A);
    g_cpu->a = a; g_cpu->y = 0x4A;
    c1b_cmp(a, ram16(0x42));
    if (a != ram16(0x42)) { CallLong(0xC18074); k_C18DCF(); }
    SetFlag(FC, 0);
}
static void k_C18CFB(void)
{
    uint16_t a = obj_r(0x4A);
    g_cpu->a = a; g_cpu->y = 0x4A;
    c1b_cmp(a, ram16(0x42));
    if (a != ram16(0x42)) { CallLong(0xC18074); k_C18D99(); }
    SetFlag(FC, 0);
}
static void sub_C18CE8(void) { k_C18CE8(); Ret_RTL(); }
static void sub_C18CFB(void) { k_C18CFB(); Ret_RTL(); }

/* C1:8C2C / 8C8A  Detour for a vertical / horizontal walker: try the preferred side cell ($42 = +-2 by
 * +$DC, or +-$80 by +$DE), then the other; C set = both blocked. */
static int c1b_side(uint16_t s)   /* 1 = free: tile not $43, not wall */
{
    ram16_set(0x42, s);
    g_cpu->y = 0xA8;
    uint16_t x = c1b_adc(obj_r(0xA8), s, 0);
    return !c1b_blockedD(x);
}
static void k_C18C2C(void)
{
    if (c1b_side(obj_r(0xDC) ? 0xFFFE : 2)) { k_C18CE8(); SetFlag(FC, 0); return; }
    if (c1b_side(obj_r(0xDE) ? 0xFF80 : 0x80)) { k_C18CFB(); SetFlag(FC, 0); return; }
    SetFlag(FC, 1);
}
static void k_C18C8A(void)
{
    if (c1b_side(obj_r(0xDE) ? 0xFF80 : 0x80)) { k_C18CFB(); SetFlag(FC, 0); return; }
    if (c1b_side(obj_r(0xDC) ? 0xFFFE : 2)) { k_C18CE8(); SetFlag(FC, 0); return; }
    SetFlag(FC, 1);
}
static void sub_C18C2C(void) { k_C18C2C(); Ret_RTL(); }
static void sub_C18C8A(void) { k_C18C8A(); Ret_RTL(); }

/* C1:8C18  Detour turn by the current direction (+$6C >= 4: vertical walker -> 8C2C, else 8C8A). */
static void k_C18C18(void)
{
    uint16_t d = obj_r(0x6C);
    g_cpu->a = d; g_cpu->y = 0x6C;
    c1b_cmp(d, 4);
    if (d >= 4) k_C18C2C(); else k_C18C8A();
}
static void sub_C18C18(void) { k_C18C18(); Ret_RTL(); }

/* C1:8E05  Detour preferences: side +$DC / +$DE from the direction bit and a random bit ($0400/$0402). */
static void k_C18E05(void)
{
    uint16_t d = obj_r(0x6C), v;
    c1b_cmp(d, 4);
    if (d < 4) {
        obj_w(0xDC, (d & 1) ? 1 : 0);
        v = ram16(0x400) & 1;
        obj_w(0xDE, v);
        g_cpu->x = d & 1; g_cpu->y = 0xDE;
    } else {
        obj_w(0xDE, (d & 4) ? 1 : 0);
        v = ram16(0x402) & 1;
        obj_w(0xDC, v);
        g_cpu->x = (d & 4) ? 1 : 0; g_cpu->y = 0xDC;
    }
    c1b_lda(v);
}
static void sub_C18E05(void) { k_C18E05(); Ret_RTL(); }

/* C1:8D29  First detour move: horizontal walker (+$6C < 4) tries the +/-$80 side (+$DE) first, vertical the
 * +/-2 side; free -> 8D99/8DCF, blocked -> the other. */
static void k_C18D29(void)
{
    uint16_t d = obj_r(0x6C);
    ram16_set(0x40, d);
    c1b_cmp(d, 4);
    if (d < 4) {
        if (c1b_side(obj_r(0xDE) ? 0xFF80 : 0x80)) k_C18D99(); else k_C18DCF();
    } else {
        if (c1b_side(obj_r(0xDC) ? 0xFFFE : 2)) k_C18DCF(); else k_C18D99();
    }
}
static void sub_C18D29(void) { k_C18D29(); Ret_RTL(); }

/* C1:8D0E  Start a detour: +$D0 bit 14, preferences, first move, +$CC = 3. */
static void k_C18D0E(void)
{
    obj_w(0xD0, obj_r(0xD0) | 0x4000);
    k_C18E05();
    k_C18D29();
    obj_w(0xCC, 3);
    c1b_lda(3); g_cpu->y = 0xCC; SetNZ16(0xCC);
}
static void sub_C18D0E(void) { k_C18D0E(); Ret_RTL(); }

/* C1:8BC1  One detour step: snap, wall ahead -> stop (C set); at the cell centre turn (8C18), else
 * count +$CC down and try to continue; C set = the detour is over. */
static void k_C18BC1(void)
{
    CallLong(0xC177AD);
    uint16_t x = obj_r(0x4C), t = ram16(TileMap + x);
    g_cpu->x = x;
    c1b_cmp(t, 0x43);
    int stop = (t == 0x43) || (t & 0x80);
    if (!stop) {
        uint16_t a = obj_r(0xA8);
        g_cpu->a = a; g_cpu->y = 0x4C;
        c1b_cmp(a, obj_r(0x4C));
        if (a != obj_r(0x4C)) { SetFlag(FC, 0); return; }
        c1b_setbox();
        CallLong(0xC19BFB);
        if (!GetFlag(FC)) { SetFlag(FC, 0); return; }
        k_C18C18();
        if (GetFlag(FC)) stop = 1;
        else {
            a = obj_r(0xCC);
            if (a == 0) stop = 1;
            else {
                a--;
                if (a == 0) stop = 1;
                else {
                    obj_w(0xCC, a);
                    CallLong(0xC163BB);
                    if (!GetFlag(FC)) { SetFlag(FC, 0); return; }
                    stop = 1;
                }
            }
        }
    }
    CallLong(0xC18074);
    SetFlag(FC, 1);
}
static void sub_C18BC1(void) { k_C18BC1(); Ret_RTL(); }

/* C1:8BA2  Detour (+$D0 bit 14 = started): init once, step; when over clear +$D0 bits 5 and 13-15. */
static void k_C18BA2(void)
{
    if (!(obj_r(0xD0) & 0x4000)) k_C18D0E();
    k_C18BC1();
    if (!GetFlag(FC)) return;
    uint16_t v = obj_r(0xD0) & 0x1FDF;
    obj_w(0xD0, v);
    g_cpu->y = 0xD0; c1b_lda(v);
}
static void sub_C18BA2(void) { k_C18BA2(); Ret_RTL(); }

/* C1:8EA9  Chase step: snap; blocked -> stop and flag the detour (+$D0 bit 15); at the cell centre keep
 * going when possible, else re-aim (906D) and detour when the aim changed. */
static void k_C18EA9(void)
{
    CallLong(0xC177AD);
    uint16_t x = obj_r(0x4C), t = ram16(TileMap + x);
    g_cpu->x = x;
    c1b_cmp(t, 0x43);
    int stop = (t == 0x43) || (t & 0x80);
    if (!stop) {
        uint16_t a = obj_r(0xA8);
        g_cpu->a = a; g_cpu->y = 0x4C;
        c1b_cmp(a, obj_r(0x4C));
        if (a != obj_r(0x4C)) return;
        c1b_setbox();
        CallLong(0xC19BFB);
        if (!GetFlag(FC)) return;
        CallLong(0xC163BB);
        if (!GetFlag(FC)) {
            CallLong(0xC1906D);
            a = obj_r(0xD0) & 0x0F;
            g_cpu->y = 0xCE; c1b_lda(a);
            c1b_cmp(a, obj_r(0xCE));
            if (a == obj_r(0xCE)) return;
        }
    }
    obj_w(0x4E, 0);
    CallLong(0xC18074);
    uint16_t v = obj_r(0xD0) | 0x8000;
    obj_w(0xD0, v);
    g_cpu->y = 0xD0; c1b_lda(v);
}
static void sub_C18EA9(void) { k_C18EA9(); Ret_RTL(); }

/* ===== furnaces, push blocks, carriers: C1:A6xx-B2xx ===== */
#define C1B_MOVE      0xC0A380
#define C1B_DRIFT     0xC15643
#define C1B_TILEUPD   0xC0BEA6
#define C1B_GFXIDX    0xC0A515
#define C1B_NMIFRAMES 0x32

/* C1:A887  Push block: +$C8 = own cell (tile/item $C5), +$C6 = cell + +$C4 (the next cell), its tile saved
 * in +$CA and replaced by $C5. */
static void sub_C1A887(void)
{
    uint16_t x = obj_r(0xA8);
    obj_w(0xC8, x);
    ram16_set(TileMap + x, 0xC5);
    ram16_set(CellItems + x, 0xC5);
    x = c1b_adc(obj_r(0xA8), obj_r(0xC4), 0);
    obj_w(0xC6, x);
    obj_w(0xCA, ram16(TileMap + x));
    ram16_set(TileMap + x, 0xC5);
    ram16_set(CellItems + x, 0xC5);
    g_cpu->x = x; g_cpu->y = 0xCA; c1b_lda(0xC5);
    Ret_RTL();
}

/* C1:A851  Graphics cell under the block (TileGfxIndexAtXY of x/y) -> +$AA, both gfx maps = $1808. */
static void sub_C1A851(void)
{
    ram16_set(0x4C, obj_r(0x18));
    ram16_set(0x4A, obj_r(0x10));
    CallLong(C1B_GFXIDX);
    obj_w(0xAA, ram16(0x46));
    uint16_t x = obj_r(0xAA);
    ram16_set(TileGfxMap + x, 0x1808);
    ram16_set(TileGfxMap2 + x, 0x1808);
    g_cpu->x = x; g_cpu->y = 0xAA; c1b_lda(0x1808);
    Ret_RTL();
}

/* C1:A827  Push direction +$C2: +0 low nibble from C5:D8CC[+$C2 * 2], velocity words from C5:D8BC. A = last table word. */
static uint16_t k_C1A827(void)
{
    uint16_t x = (uint16_t)(obj_r(0xC2) << 1);
    obj_w(0, (ind16(0x6A, 0) & 0xFFF0) | PeekLong16(0xC5D8CC + x));
    x = (uint16_t)(x << 1);
    obj_w(0x16, PeekLong16(0xC5D8BC + x));
    x += 2;
    uint16_t a = PeekLong16(0xC5D8BC + x);
    obj_w(0x1E, a);
    c1b_lda(a); g_cpu->x = x; g_cpu->y = 0x1E;
    return a;
}
static void sub_C1A827(void) { k_C1A827(); Ret_RTL(); }

/* C1:A810  Start pushing: +$C0 bit 15, mark the cells (A887), graphics (A851), velocity (A827). */
static uint16_t k_C1A810(void)
{
    obj_w(0xC0, obj_r(0xC0) | 0x8000);
    CallLong(0xC1A887);
    CallLong(0xC1A851);
    return k_C1A827();
}
static void sub_C1A810(void) { k_C1A810(); Ret_RTL(); }

/* C1:A7E9  End of a push: +$C0 bit 0, the block's old cell ($C8) emptied. */
static void sub_C1A7E9(void)
{
    obj_w(0xC0, obj_r(0xC0) | 1);
    uint16_t x = obj_r(0xC8);
    ram16_set(TileMap + x, 0);
    ram16_set(CellItems + x, 0);
    g_cpu->x = x; g_cpu->y = 0xC8; c1b_lda(0);
    Ret_RTL();
}

/* C1:A797  Block moving: at the cell centre (box 2) fix the position, +$C0 bit 1, animation. */
static void sub_C1A797(void)
{
    ram16_set(0x52, 2);
    c1b_lda(2);
    CallLong(0xC19BFB);
    if (!GetFlag(FC)) { Ret_RTL(); return; }
    obj_w(0xC0, obj_r(0xC0) | 2);
    obj_w(0x10, ram16(0x42));
    obj_w(0x18, ram16(0x44));
    obj_w(0x16, 0);
    obj_w(0x1E, 0);
    uint16_t a = obj_r(0xCA);
    c1b_cmp(a, 0xD3);
    obj_w(0x6A, a == 0xD3 ? 2 : 4);
    g_cpu->x = a == 0xD3 ? 2 : 4;
    uint16_t v68 = obj_r(0x68) & 0x7FFF;
    obj_w(0x68, v68);
    g_cpu->y = 0x68; c1b_lda(v68);
    Ret_RTL();
}

/* C1:A72F  Block arrived and animation done (+$0C = $0FFF): the tile under it becomes $18/$40 or $E2/$0E
 * graphics and the object ends (+0 = 0). */
static void sub_C1A72F(void)
{
    uint16_t a = obj_r(0x0C);
    g_cpu->a = a; g_cpu->y = 0x0C;
    c1b_cmp(a, 0x0FFF);
    if (a != 0x0FFF) { Ret_RTL(); return; }
    ram16_set(0x4C, obj_r(0x18));
    ram16_set(0x4A, obj_r(0x10));
    CallLong(C1B_GFXIDX);
    obj_w(0xAA, ram16(0x46));
    uint16_t t = 0, g = 0x1808;
    a = obj_r(0xCA);
    c1b_cmp(a, 0xD3);
    if (a != 0xD3) { t = 0xE2; g = 0x1C0E; }
    ram16_set(0x40, t);
    ram16_set(0x42, g);
    uint16_t x = obj_r(0xA8);
    ram16_set(TileMap + x, t);
    ram16_set(CellItems + x, t);
    x = obj_r(0xAA);
    ram16_set(TileGfxMap + x, g);
    ram16_set(TileGfxMap2 + x, g);
    obj_w(0, 0);
    g_cpu->x = x; g_cpu->y = 0xAA; c1b_lda(0);
    Ret_RTL();
}

/* C1:A6F3  PushBlockObject  move/drift/tile; start pushing once; then by state (+$C0 bits 1, 0). */
static void sub_C1A6F3(void)
{
    CallLong(C1B_MOVE);
    CallLong(C1B_DRIFT);
    CallLong(C1B_TILEUPD);
    uint16_t a = obj_r(0xC0);
    if (!(a & 0x8000)) a = k_C1A810();
    if (a & 2) { CallLong(0xC1A72F); Ret_RTL(); return; }
    if (a & 1) { CallLong(0xC1A797); Ret_RTL(); return; }
    a = obj_r(0xA8);
    g_cpu->a = a; g_cpu->y = 0xC6;
    c1b_cmp(a, obj_r(0xC6));
    if (a == obj_r(0xC6)) CallLong(0xC1A7E9);
    Ret_RTL();
}

/* C1:AAA8  Furnace: animation $4 once (+$6A), +$68 = 0. C = (+$6A >= 4). */
static void sub_C1AAA8(void)
{
    uint16_t a = obj_r(0x6A);
    g_cpu->a = a; g_cpu->y = 0x6A;
    c1b_cmp(a, 4);
    if (a != 4) { obj_w(0x6A, 4); obj_w(0x68, 0); g_cpu->y = 0x68; c1b_lda(0); }
    Ret_RTL();
}

/* C1:A8CE  Furnace9F  type $DF: moves/drifts; machine bit 0 -> AAA8; else the tile below ($C2 = cell + $80)
 * is $43 (a bomb) and the machine is idle: A93F takes it. */
static void sub_C1A8CE(void)
{
    CallLong(C1B_DRIFT);
    CallLong(C1B_TILEUPD);
    uint16_t m = C1B_W(0x5D5C);
    c1b_lda(m);
    if (m & 1) { CallLong(0xC1AAA8); Ret_RTL(); return; }
    if (m & 0x8000) { Ret_RTL(); return; }
    uint16_t bl = ram16(C1B_BOMBLIST);
    c1b_lda(bl);
    if (bl & 0x8000) { Ret_RTL(); return; }
    uint16_t x = c1b_adc(obj_r(0xA8), 0x80, 0);
    obj_w(0xC2, x);
    uint16_t t = ram16(TileMap + x);
    g_cpu->x = x; g_cpu->y = 0xC2; g_cpu->a = t;
    c1b_cmp(t, 0x43);
    if (t == 0x43) { CallLong(0xC1A93F); }
    Ret_RTL();
}

/* C1:AAC0  BombCarrierE3  Counts +$C8 down, then drops its bomb ([+$C4]) on its cell: tile $43, four blasts,
 * flag $80, fuse byte 1; the carrier ends (+0 = 0). */
static void sub_C1AAC0(void)
{
    CallLong(C1B_MOVE);
    CallLong(C1B_DRIFT);
    CallLong(C1B_TILEUPD);
    uint16_t a = obj_r(0xC8);
    if (a != 0) {
        a--;
        if (a != 0) { obj_w(0xC8, a); g_cpu->y = 0xC8; c1b_lda(a); Ret_RTL(); return; }
    }
    obj_w(0x1C, 0);
    obj_w(0, 0);
    ram16_set(0x4C, obj_r(0x18));
    ram16_set(0x4A, obj_r(0x10));
    CallLong(C1B_GFXIDX);
    obj_w(0xAA, ram16(0x46));
    ram16_set(0x7C, obj_r(0xC4));
    ram8_set(0x7E, 0x7F);
    uint16_t x = obj_r(0xA8);
    ind16_set(0x7C, 0x0A, x);
    ram16_set(TileMap + x, 0x43);
    ind16_set(0x7C, 2, obj_r(0xAA));
    ind16_set(0x7C, 0, ind16(0x7C, 0) & 0xEFFF);
    g_cpu->x = x;
    CallLong(0xC0323F); CallLong(0xC032E5); CallLong(0xC03386); CallLong(0xC03423);
    ind16_set(0x7C, 0, ind16(0x7C, 0) | 0x80);
    ind8_set(0x7C, 4, 1);
    c1b_lda(1); g_cpu->y = 4; SetNZ16(4);
    Ret_RTL();
}

/* C1:AF19  Always C clear. */
static void sub_C1AF19(void) { SetFlag(FC, 0); Ret_RTL(); }

/* C1:AF56  Robot reached its target cell ($4C = $A8) at the centre (box 2): stop, snap to the centre,
 * C set; else C clear. */
static void sub_C1AF56(void)
{
    uint16_t a = obj_r(0x4C);
    g_cpu->a = a; g_cpu->y = 0xA8;
    c1b_cmp(a, obj_r(0xA8));
    if (a != obj_r(0xA8)) { SetFlag(FC, 0); Ret_RTL(); return; }
    ram16_set(0x52, 2);
    c1b_lda(2);
    CallLong(0xC19BFB);
    if (!GetFlag(FC)) { SetFlag(FC, 0); Ret_RTL(); return; }
    CallLong(0xC08D52);
    CallLong(0xC08D3A);
    g_cpu->a = obj_r(0xA8);
    CallLong(0xC0EE1C);
    obj_w(0x10, ram16(0x42));
    obj_w(0x18, ram16(0x44));
    c1b_lda(ram16(0x44)); g_cpu->y = 0x18; SetNZ16(0x18);
    SetFlag(FC, 1);
    Ret_RTL();
}

/* C1:ADF7/AE3F/AE87/AECF  Look up to 4 cells left/down/right/up of the robot for tile K (D5/D2/E1/E0) before
 * any $C0 bit: found -> cell in +$DE/DC/DA/D8 and the distance in +$CE/CC/CA/C8; not found: that distance = $FFFF. */
static void c1b_look(uint16_t delta, uint16_t tile, uint16_t offCell, uint16_t offCnt, int bmi)
{
    ram16_set(0x40, 0);
    ram16_set(0x44, 4);
    ram16_set(0x42, obj_r(0xA8));
    uint16_t xl = g_cpu->x;
    for (;;) {
        uint16_t x = c1b_adc(ram16(0x42), delta, 0);
        if (bmi && (x & 0x8000)) break;
        ram16_set(0x42, x);
        xl = x;
        uint16_t t = ram16(TileMap + x);
        c1b_cmp(t, tile);
        if (t == tile) {
            obj_w(offCell, x);
            obj_w(offCnt, ram16(0x40));
            g_cpu->x = x; g_cpu->y = offCnt; c1b_lda(ram16(0x40)); SetNZ16(offCnt);
            SetFlag(FC, 0);        /* AF19: clc */
            return;
        }
        if (t & 0xC0) break;
        ram16_set(0x40, ram16(0x40) + 1);
        uint16_t n = ram16(0x44) - 1;
        ram16_set(0x44, n);
        if (!n) break;
    }
    obj_w(offCnt, 0xFFFF);
    g_cpu->x = xl; g_cpu->y = offCnt; c1b_lda(0xFFFF); SetNZ16(offCnt);
}
static void sub_C1ADF7(void) { c1b_look(0xFFFE, 0xD5, 0xDE, 0xCE, 0); Ret_RTL(); }
static void sub_C1AE3F(void) { c1b_look(0x0080, 0xD2, 0xDC, 0xCC, 0); Ret_RTL(); }
static void sub_C1AE87(void) { c1b_look(0x0002, 0xE1, 0xDA, 0xCA, 0); Ret_RTL(); }
static void sub_C1AECF(void) { c1b_look(0xFF80, 0xE0, 0xD8, 0xC8, 1); Ret_RTL(); }

/* C1:AC2E  Find in the 4 records at $7E5828 ($40 apart) the one with +2 = the cell +$5E+$10 of the robot: set its bit 0
 * (C clear) unless already set / not found (C set). */
static void sub_C1AC2E(void)
{
    uint16_t y = c1b_adc(ram16(0x5E), 0x10, 0);
    ram16_set(0x5C, ind16(0x6A, y));
    ram16_set(0x9D, 0x5828);
    ram8_set(0x9F, 0x7E);
    uint16_t n = 4;
    g_cpu->y = y; g_cpu->x = n;
    for (;;) {
        uint16_t a = ind16(0x9D, 0);
        g_cpu->a = a;
        c1b_cmp(a, 0xFFFF);
        if (a == 0xFFFF) break;
        g_cpu->y = 2;
        uint16_t b = ind16(0x9D, 2);
        g_cpu->a = b;
        c1b_cmp(b, ram16(0x5C));
        if (b == ram16(0x5C)) {
            a = ind16(0x9D, 0);
            c1b_lda(a);
            if (a & 1) break;
            ind16_set(0x9D, 0, a | 1);
            c1b_lda(a | 1);
            SetFlag(FC, 0);
            Ret_RTL();
            return;
        }
        uint16_t s = c1b_adc(ram16(0x9D), 0x40, 0);
        ram16_set(0x9D, s);
        g_cpu->a = s;
        n--;
        g_cpu->x = n; SetNZ16(n);
        if (!n) break;
    }
    SetFlag(FC, 1);
    Ret_RTL();
}

/* C1:AC77  The slot ($C8 + 2 i) holding $50: heads that way (target +$4C += C5:D89C[i], direction bits, velocity
 * from C5:D8AC / D8B4), after checking the furnace record (AC2E) unless +$C0 bit 0. */
static void sub_C1AC77(void)
{
    ram16_set(0x40, 0);
    uint16_t y = 0xC8, n = 4, a = 0;
    int found = 0;
    for (; n; ) {
        a = ind16(0x6A, y);
        c1b_cmp(a, ram16(0x50));
        if (a == ram16(0x50)) { found = 1; break; }
        ram16_set(0x40, ram16(0x40) + 1);
        y += 2;
        n--;
    }
    if (!found) { g_cpu->a = a; g_cpu->x = 0; g_cpu->y = y; SetNZ16(0); Ret_RTL(); return; }
    ram16_set(0x5E, y);
    g_cpu->x = n; g_cpu->y = 0xC0;
    uint16_t c0 = obj_r(0xC0);
    c1b_lda(c0);
    if (!(c0 & 1)) {
        CallLong(0xC1AC2E);
        if (GetFlag(FC)) { Ret_RTL(); return; }
    }
    uint16_t x = (uint16_t)(ram16(0x40) << 1);
    uint16_t v = c1b_adc(PeekLong16(0xC5D89C + x), obj_r(0x4C), 0);
    obj_w(0x4C, v);
    obj_w(0, (ind16(0x6A, 0) & 0xFFFC) | PeekLong16(0xC5D8A4 + x));
    obj_w(0x14, PeekLong16(0xC5D8AC + x));
    obj_w(0x1C, PeekLong16(0xC5D8B4 + x));
    uint16_t nc = obj_r(0xC0) | 1;
    obj_w(0xC0, nc);
    g_cpu->x = x; g_cpu->y = 0xC0; c1b_lda(nc);
    Ret_RTL();
}

/* C1:ABAA/ABD6/AC02  Count the exits ($C8..$CE) equal to 3 / 2 / 1: none: C clear; one: go there (AC77, $50 = that
 * value); then C set. */
static void c1b_exits(uint16_t v)
{
    ram16_set(0x42, 0);
    for (uint16_t y = 0xC8, n = 4; n; n--, y += 2)
        if (ind16(0x6A, y) == v) ram16_set(0x42, ram16(0x42) + 1);
    uint16_t c = ram16(0x42);
    g_cpu->x = 0; g_cpu->y = 0xD0; c1b_lda(c);
    if (c == 0) { SetFlag(FC, 0); return; }
    c1b_cmp(c, 2);
    if (c < 2) { ram16_set(0x50, v); c1b_lda(v); CallLong(0xC1AC77); }
    SetFlag(FC, 1);
}
static void sub_C1ABAA(void) { c1b_exits(3); Ret_RTL(); }
static void sub_C1ABD6(void) { c1b_exits(2); Ret_RTL(); }
static void sub_C1AC02(void) { c1b_exits(1); Ret_RTL(); }

/* C1:ACD7  First time at a junction: all four exit slots empty? No: C clear (counted in $40). Yes: robot mode
 * (+$D0 = $40, +$D2 = 0, +$C0 bit 15), its cell marked $40, C set. */
static void sub_C1ACD7(void)
{
    ram16_set(0x40, 0);
    uint16_t y = 0xC8;
    uint16_t last = 0;
    for (int n = 4; n; n--, y += 2) {
        last = ind16(0x6A, y);
        if (last == 0) {
            obj_w(0xD0, ram16(0x40));
            obj_w(0xD2, 0);
            obj_w(0xC0, obj_r(0xC0) | 0x8000);
            uint16_t x = obj_r(0xA8), t = ram16(TileMap + x) | 0x40;
            ram16_set(TileMap + x, t);
            g_cpu->x = x; g_cpu->y = 0xA8; c1b_lda(t);
            SetFlag(FC, 1);
            Ret_RTL();
            return;
        }
        ram16_set(0x40, ram16(0x40) + 1);
    }
    g_cpu->a = last; g_cpu->x = 0; g_cpu->y = 0xD0; SetNZ16(0);
    SetFlag(FC, 0);
    Ret_RTL();
}

/* C1:AD18 (and AD4B/AD76/ADA1/ADCC)  Scripted slide by table C5:D880 / D88E, +$D2 index; $8000 ends (+$C0 bit 14);
 * +$D0 selects: 0 -> y by D880, 1 -> x by D880, 2 -> y by D88E, else x by D88E. */
static void c1b_slide(uint32_t table, uint16_t field)
{
    uint16_t i = obj_r(0xD2);
    ram16_set(0x5E, i);
    obj_w(0xD2, i + 1);
    uint16_t v = PeekLong16(table + (uint16_t)(i << 1));
    g_cpu->x = (uint16_t)(i << 1); g_cpu->a = v;
    c1b_cmp(v, 0x8000);
    if (v == 0x8000) {
        uint16_t c = obj_r(0xC0) | 0x4000;
        obj_w(0xC0, c);
        g_cpu->y = 0xC0; c1b_lda(c);
        return;
    }
    uint16_t s = c1b_adc(v, obj_r(field), 0);
    obj_w(field, s);
    g_cpu->y = field; c1b_lda(s);
}
static void sub_C1AD4B(void) { c1b_slide(0xC5D880, 0x10); Ret_RTL(); }
static void sub_C1AD76(void) { c1b_slide(0xC5D88E, 0x18); Ret_RTL(); }
static void sub_C1ADA1(void) { c1b_slide(0xC5D88E, 0x10); Ret_RTL(); }
static void sub_C1AD18(void)
{
    uint16_t c0 = obj_r(0xC0);
    g_cpu->y = 0xC0; c1b_lda(c0);
    if (c0 & 0x4000) { Ret_RTL(); return; }
    uint16_t d = obj_r(0xD0);
    g_cpu->a = d; g_cpu->y = 0xD0;
    c1b_cmp(d, 0);
    if (d == 0) c1b_slide(0xC5D880, 0x18);
    else {
        c1b_cmp(d, 1);
        if (d == 1) c1b_slide(0xC5D880, 0x10);
        else {
            c1b_cmp(d, 2);
            if (d == 2) c1b_slide(0xC5D88E, 0x18); else c1b_slide(0xC5D88E, 0x10);
        }
    }
    Ret_RTL();
}

/* C1:AB87  Robot at a junction: sliding mode (+$C0 bit 15) -> AD18; else look for exits (ACD7, AC02, ABD6, ABAA). */
static void sub_C1AB87(void)
{
    if (obj_r(0xC0) & 0x8000) { CallLong(0xC1AD18); Ret_RTL(); return; }
    CallLong(0xC1ACD7); if (GetFlag(FC)) { Ret_RTL(); return; }
    CallLong(0xC1AC02); if (GetFlag(FC)) { Ret_RTL(); return; }
    CallLong(0xC1ABD6); if (GetFlag(FC)) { Ret_RTL(); return; }
    CallLong(0xC1ABAA);
    Ret_RTL();
}

/* C1:AB6B  At a cell centre (AF56): look in the four directions, then AB87. */
static void sub_C1AB6B(void)
{
    CallLong(0xC1AF56);
    if (!GetFlag(FC)) { Ret_RTL(); return; }
    CallLong(0xC1AECF); CallLong(0xC1AE87); CallLong(0xC1AE3F); CallLong(0xC1ADF7);
    CallLong(0xC1AB87);
    Ret_RTL();
}

/* C1:B18A  The bomb [+$BC] ends: bit 8, graphics cell (C16631), C08CA3/C08C14; C set. */
static void k_C1B18A(void)
{
    ram8_set(0x7E, 0x7F);
    ram16_set(0x7C, obj_r(0xBC));
    ind16_set(0x7C, 0, ind16(0x7C, 0) | 0x100);
    CallLong(0xC16631);
    CallLong(0xC08CA3);
    CallLong(0xC08C14);
    SetFlag(FC, 1);
}

/* C1:B15B  Every other frame (NmiFrames bit 0 clear): fuse byte [+$BC]+4 counts down (a word write); 0 or 1: B18A. */
static void sub_C1B15B(void)
{
    ram8_set(0x7E, 0x7F);
    ram16_set(0x7C, obj_r(0xBC));
    uint16_t nf = ram16(C1B_NMIFRAMES);
    g_cpu->y = 0xBC; c1b_lda(nf);
    if (nf & 1) { SetFlag(FC, 0); Ret_RTL(); return; }
    uint16_t a = ind8(0x7C, 4);
    g_cpu->y = 4; c1b_lda(a);
    if (a != 0) {
        a--;
        c1b_lda(a);
        if (a != 0) { ind16_set(0x7C, 4, a); SetFlag(FC, 0); Ret_RTL(); return; }
    }
    k_C1B18A();
    Ret_RTL();
}

/* C1:B0FD  Does any enemy (cells $7E26A0 / $7E2720) occupy cell $46? C set = yes. */
static void sub_C1B0FD(void)
{
    for (uint16_t x = 0;; x += 2) {
        uint16_t a = C1B_W(0x26A0 + x);
        g_cpu->x = x; g_cpu->a = a;
        if (a & 0x8000) { SetNZ16(a); SetFlag(FC, 0); break; }
        c1b_cmp(a, ram16(0x46));
        if (a == ram16(0x46)) { SetFlag(FC, 1); break; }
        a = C1B_W(0x2720 + x);
        g_cpu->a = a;
        c1b_cmp(a, ram16(0x46));
        if (a == ram16(0x46)) { SetFlag(FC, 1); break; }
    }
    Ret_RTL();
}

/* C1:B11A  On tile 1: fuse = 1 and end; else the next cell ahead ($46 = cell + +$4A) is wall / bomb / has an enemy: end. */
static void sub_C1B11A(void)
{
    uint16_t t = ram16(TileMap + obj_r(0xA8));
    c1b_cmp(t, 1);
    if (t == 1) { ind8_set(0x7C, 4, 1); k_C1B18A(); Ret_RTL(); return; }
    uint16_t x = c1b_adc(obj_r(0x4A), obj_r(0xA8), 0);
    ram16_set(0x46, x);
    t = ram16(TileMap + x);
    if (t & 0x80) { k_C1B18A(); Ret_RTL(); return; }
    c1b_cmp(t, 0x43);
    if (t == 0x43) { k_C1B18A(); Ret_RTL(); return; }
    CallLong(0xC1B0FD);
    if (GetFlag(FC)) k_C1B18A();
    Ret_RTL();
}

/* C1:B0E0  Bomb-carrying robot: common tick, note the tile under it ($7E5C7E), fuse (B15B), end (B11A). */
static void sub_C1B0E0(void)
{
    CallLong(0xC165D2);
    uint16_t cell = obj_r(0xA8), t0 = ram16(TileMap + cell);
    C1B_WSET(0x5C7E, t0);
    g_cpu->x = cell; g_cpu->y = 0xA8; c1b_lda(t0);
    CallLong(0xC1B15B);
    if (!GetFlag(FC)) CallLong(0xC1B11A);
    Ret_RTL();
}

/* C1:AF90  The robot's bomb ([+$C4] = $7C): fuse counts down on odd frames; on tile 1 or tile 4 end it. */
static void sub_C1AF90(void)
{
    ram16_set(0x7C, obj_r(0xC4));
    ram8_set(0x7E, 0x7F);
    if ((ram16(C1B_NMIFRAMES) & 1) && !(ram16(0xB9) & 0x4000)) {
        uint8_t b = ind8(0x7C, 4);
        cmp8(b, 1); SetFlag(FC, fc);
        if (b != 1) ind8_set(0x7C, 4, b - 1);
    }
    uint16_t x = obj_r(0xA8);
    C1B_WSET(0x5C0E, x);
    g_cpu->x = x; g_cpu->y = 0xA8;
    uint16_t t = ram16(TileMap + x) & 0x3F;
    g_cpu->a = t;
    c1b_cmp(t, 1);
    if (t == 1) {
        ind8_set(0x7C, 4, 1);
        CallLong(0xC08CA3);
        CallLong(0xC08C14);
        Ret_RTL();
        return;
    }
    c1b_cmp(t, 4);
    if (t == 4) {
        uint16_t g = obj_r(0xAA);
        C1B_WSET(0x5C10, g);
        g_cpu->x = g; g_cpu->y = 0xAA;
        uint16_t gm = ram16(TileGfxMap + g);
        g_cpu->a = gm;
        c1b_cmp(gm, 0x160A);
        if (gm == 0x160A) {
            C1B_WSET(0x5C86, ram16(0x7C));
            ram8_set(0x7E5C88, ram8(0x7E));
            CallLong(0xC0EE71);
            ram16_set(0x7C, C1B_W(0x5C86));
            ram8_set(0x7E, ram8(0x7E5C88));
        } else {
            ram16_set(0x42, obj_r(0xA8));
            ram16_set(0x44, obj_r(0xAA));
            CallLong(0xC0DDF7);
        }
    }
    uint16_t f = ind16(0x7C, 0);
    c1b_lda(f);
    if (!(f & 0x80) && (f & 1)) { Ret_RTL(); return; }
    uint16_t b = ind8(0x7C, 4);
    g_cpu->y = 4; c1b_lda(b);
    c1b_cmp(b, 1);
    if (b == 1) { CallLong(0xC08CA3); CallLong(0xC08C14); }
    Ret_RTL();
}

/* C1:AB52  Robot / bomb carrier: move, drift, tile, graphics cell, junction logic, bomb upkeep. */
static void sub_C1AB52(void)
{
    CallLong(C1B_MOVE);
    CallLong(C1B_DRIFT);
    CallLong(C1B_TILEUPD);
    CallLong(0xC16631);
    CallLong(0xC1AB6B);
    CallLong(0xC1AF90);
    Ret_RTL();
}

/* C1:6631  Graphics cell of the object's x/y (TileGfxIndexAtXY) -> +$AA; A = the cell. */
static void sub_C16631(void)
{
    ram16_set(0x4C, obj_r(0x18));
    ram16_set(0x4A, obj_r(0x10));
    CallLong(C1B_GFXIDX);
    obj_w(0xAA, ram16(0x46));
    g_cpu->a = ram16(0x46); g_cpu->y = 0xAA; SetNZ16(0xAA);
    Ret_RTL();
}

/* C1:B23B/B2D4/B1CA/B1AE  Scripted walker (script pointer +$AC, 3 bytes; records of 6: +0 flags, +2/+4 velocities;
 * $FFFF ends). */
static void sub_C1B2D4(void)
{
    obj_w(0, 0);
    CallLong(0xC16631);
    uint16_t a = obj_r(0xBC);
    g_cpu->y = 0xBC; c1b_lda(a);
    if (a == 0) { Ret_RTL(); return; }
    ram16_set(0x7C, a);
    ram8_set(0x7E, 0x7F);
    uint16_t x = obj_r(0xA8);
    ind16_set(0x7C, 0x0A, x);
    ram16_set(TileMap + x, 0x43);
    ind16_set(0x7C, 2, obj_r(0xAA));
    ind16_set(0x7C, 0, ind16(0x7C, 0) & 0xEFFF);
    g_cpu->x = x;
    CallLong(0xC0323F); CallLong(0xC032E5); CallLong(0xC03386); CallLong(0xC03423);
    x = obj_r(0xA8);
    uint16_t t = ram16(TileMap + x) & 0x3F;
    g_cpu->x = x; g_cpu->y = 0xA8; g_cpu->a = t;
    c1b_cmp(t, 1);
    if (t != 1) { Ret_RTL(); return; }
    ind16_set(0x7C, 0, ind16(0x7C, 0) | 0x80);
    ind8_set(0x7C, 4, 1);
    g_cpu->y = 4; c1b_lda(1);
    Ret_RTL();
}

static void sub_C1B23B(void)
{
    obj_w(0xC0, obj_r(0xC0) | 1);
    CallLong(C1B_TILEUPD);
    uint16_t x = obj_r(0xA8);
    ram16_set(0x40, x);
    if (!(ram16(TileMap + x) & 0x40)) {
        uint16_t p = ram16(C1B_P1CELL);
        c1b_cmp(p, x);
        if (p != x) { CallLong(0xC1B2D4); Ret_RTL(); return; }
        CallLong(0xC08D6A);
    }
    obj_w(0xC0, obj_r(0xC0) & 0xFFFE);
    CallLong(0xC08D3A);
    CallLong(0xC08D52);
    ram8_set(0x40, PeekLong8(0xC5C0B6));
    ram8_set(0x41, PeekLong8(0xC5C0B7));
    ram8_set(0x42, PeekLong8(0xC5C0B8));
    uint16_t y = (uint16_t)(obj_r(0x6C) << 2);
    uint8_t v0 = ind8(0x40, y), v1 = ind8(0x40, y + 1), v2 = ind8(0x40, y + 2);
    ram8_set(0x7E5C08, v0); ram8_set(0x7E5C0A, v1); ram8_set(0x7E5C0C, v2);
    ind8_set(0x6A, 0xAC, v0); ind8_set(0x6A, 0xAD, v1); ind8_set(0x6A, 0xAE, v2);
    {
        uint16_t dd = obj_r(0x6C);
        g_cpu->a = (uint16_t)(((dd << 2) & 0xFF00) | v2);
        g_cpu->x = 2; g_cpu->y = 0xAE;
        SetNZ16(0xAE);
        SetFlag(FC, (dd >> 14) & 1);
    }
    Ret_RTL();
}

static void sub_C1B1CA(void)
{
    uint16_t c0 = obj_r(0xC0);
    g_cpu->y = 0xC0; c1b_lda(c0);
    if (c0 & 1) { Ret_RTL(); return; }
    ram8_set(0x94, ind8(0x6A, 0xAC));
    ram8_set(0x95, ind8(0x6A, 0xAD));
    ram8_set(0x96, ind8(0x6A, 0xAE));
    obj_w(4, obj_r(4) & 0xFFBF);
    uint16_t a = ind16(0x94, 0);
    c1b_cmp(a, 0xFFFF);
    if (a == 0xFFFF) { CallLong(0xC1B23B); Ret_RTL(); return; }
    obj_w(0, (ind16(0x6A, 0) & 0xFFF0) | ind16(0x94, 0));
    obj_w(0x14, ind16(0x94, 2));
    obj_w(0x1C, ind16(0x94, 4));
    uint16_t s94 = c1b_adc(ram16(0x94), 6, 0);
    ram16_set(0x94, s94);
    ind8_set(0x6A, 0xAC, ram8(0x94));
    ind8_set(0x6A, 0xAD, ram8(0x95));
    ind8_set(0x6A, 0xAE, ram8(0x96));
    g_cpu->a = (uint16_t)((s94 & 0xFF00) | ram8(0x96)); g_cpu->y = 0xAE; SetNZ8(ram8(0x96));
    Ret_RTL();
}

static void sub_C1B1AE(void)
{
    uint16_t w = ind16(0x6A, 0);
    c1b_lda(w);
    if (w & 0x8000) {
        CallLong(0xC1B1CA);
        CallLong(0xC165D2);
        uint16_t cell = obj_r(0xA8), t = ram16(TileMap + cell);
        C1B_WSET(0x5C7E, t);
        g_cpu->x = cell; g_cpu->y = 0xA8; c1b_lda(t);
    }
    Ret_RTL();
}

/* ===== C1:64xx-72xx: enemy list, type $24, shooters ===== */

/* C1:C6D6 / C6CE  Snap to the centre of the cell (+$A8) / stop first. */
static void sub_C1C6D6(void)
{
    g_cpu->y = 0xA8; g_cpu->a = obj_r(0xA8);
    CallLong(0xC0EE1C);
    obj_w(0x10, ram16(0x42));
    obj_w(0x18, ram16(0x44));
    g_cpu->y = 0x18; c1b_lda(ram16(0x44));
    Ret_RTL();
}
static void sub_C1C6CE(void)
{
    CallLong(0xC08D52);
    CallLong(0xC08D3A);
    CallLong(0xC1C6D6);
    Ret_RTL();
}

/* C1:64D6  Enemy lists: stop at the end ($FFFF) or at a cell entry equal to $46 (C set);
 * at the entry of this object ($6A) clear its two cells. */
static void sub_C164D6(void)
{
    for (uint16_t x = 8;; x += 2) {
        uint16_t a = C1B_W(0x2620 + x);
        g_cpu->x = x; g_cpu->a = a;
        c1b_cmp(a, 0xFFFF);
        if (a == 0xFFFF) break;
        c1b_cmp(a, ram16(0x6A));
        if (a == ram16(0x6A)) {
            C1B_WSET(0x26A0 + x, 0);
            C1B_WSET(0x2720 + x, 0);
            c1b_lda(0);
            break;
        }
        a = C1B_W(0x2720 + x);
        g_cpu->a = a;
        c1b_cmp(a, ram16(0x46));
        if (a == ram16(0x46)) break;
    }
    Ret_RTL();
}

/* C1:6E9F  Face the direction +$6C: animation $1A/$1E/$1C/$18, +$0C = 0, +$68 bit 15 off. */
static void sub_C16E9F(void)
{
    uint16_t b = obj_r(0x6C);
    uint16_t xv = (b & 1) ? 0x1A : (b & 2) ? 0x1E : (b & 4) ? 0x1C : 0x18;
    obj_w(0x6A, xv);
    obj_w(0x0C, 0);
    uint16_t v = obj_r(0x68) & 0x7FFF;
    obj_w(0x68, v);
    g_cpu->x = xv; g_cpu->y = 0x68; c1b_lda(v);
    Ret_RTL();
}

/* C1:70E6  Shooter's script pointer for the new shot [$85]: +$6C = $58, +$BC = own +$BC, and the 3 bytes
 * at +$AC from the table at C5:C0B6 (3 bytes per entry, entry = $56 clamped to 3..5; [entry] + $58 * 4). */
static void sub_C170E6(void)
{
    ind16_set(0x85, 0x6C, ram16(0x58));
    ind16_set(0x85, 0xBC, obj_r(0xBC));
    uint16_t x = 3, a = ram16(0x56);
    c1b_cmp(a, 6);
    if (a < 6) { c1b_cmp(a, 3); if (a >= 3) x = a; }
    x = (uint16_t)(x << 2);
    ram8_set(0x40, PeekLong8(0xC5C0B6 + x));
    ram8_set(0x41, PeekLong8(0xC5C0B6 + x + 1));
    ram8_set(0x42, PeekLong8(0xC5C0B6 + x + 2));
    uint16_t y = (uint16_t)(ram16(0x58) << 2);
    uint8_t v0 = ind8(0x40, y), v1 = ind8(0x40, y + 1), v2 = ind8(0x40, y + 2);
    ram8_set(0x7E5C08, v0); ram8_set(0x7E5C0A, v1); ram8_set(0x7E5C0C, v2);
    ind8_set(0x85, 0xAC, v0); ind8_set(0x85, 0xAD, v1); ind8_set(0x85, 0xAE, v2);
    {
        uint16_t r58 = ram16(0x58);
        g_cpu->a = (uint16_t)(((r58 << 2) & 0xFF00) | v2);
        g_cpu->x = (uint16_t)(x + 2); g_cpu->y = 0xAE; SetNZ16(0xAE);
        SetFlag(FC, (r58 >> 14) & 1);
    }
    Ret_RTL();
}

/* C1:7011  Spawn a shot object ($F1, $9000/$0C00) at the cell above (+$A8 - $80), from direction $58 and distance $56. */
static void sub_C17011(void)
{
    CallLong(0xC12EC4);
    if (GetFlag(FC)) { Ret_RTL(); return; }
    CallLong(0xC17000);
    obj_w(0xC0, obj_r(0xC0) | 2);
    o85w(0, 0x9000); o85w(4, 0x0C00);
    g_cpu->a = c1b_adc(obj_r(0xA8), 0xFF80, 0);
    CallLong(0xC0EE1C);
    o85w(0x10, obj_r(0x10));
    o85w(0x18, c1b_sbc(obj_r(0x18), 0x10, 1) & C1B_W(0x5D3C));
    CallLong(0xC170E6);
    o85w(0x2A, obj_r(0x2A)); o85w(6, obj_r(0x2A));
    o85w(0x7E, 0xF1);
    o85w(0x88, obj_r(0x88));
    static const uint8_t zeros[] = { 0x50, 0x0C, 0x0E, 0x52, 0x68, 0x14, 0x16, 0x1C, 0x1E, 0x24, 0x26, 0x2C, 0x2E };
    for (unsigned i = 0; i < sizeof zeros; i++) o85w(zeros[i], 0);
    o85w(8, 1);
    o85w(0x6A, 0x14);
    for (int i = 0; i < 3; i++) ind8_set(0x85, 0x90 + i, ind8(0x6A, 0x90 + i));
    o85w(0xBC, obj_r(0xBC));
    g_cpu->y = 0xBC; c1b_lda(obj_r(0xBC));
    Ret_RTL();
}

/* C1:6FB6 / 6F6C / 6F22 / 6ED8  The shooter looks right / left / up / down along its row (cells with item $C6 stop the
 * look) for P1: found -> animation, $58 = direction, shoot (7011); C set. */
static void c1b_shoot_look(uint16_t delta, uint16_t anim, uint16_t code)
{
    ram16_set(0x40, obj_r(0xA8));
    ram16_set(0x56, 0);
    g_cpu->y = 0xA8;
    for (;;) {
        uint16_t a = ram16(0x40);
        g_cpu->a = a;
        c1b_cmp(a, ram16(C1B_P1CELL));
        if (a == ram16(C1B_P1CELL)) break;
        ram16_set(0x56, ram16(0x56) + 1);
        a = c1b_adc(a, delta, 0);
        ram16_set(0x40, a);
        g_cpu->x = a;
        uint16_t it = ram16(CellItems + a);
        g_cpu->a = it;
        c1b_cmp(it, 0xC6);
        if (it == 0xC6) { SetFlag(FC, 0); return; }
    }
    obj_w(0x0C, 0);
    obj_w(0x68, obj_r(0x68) & 0x7FFF);
    obj_w(0x6A, anim);
    ram16_set(0x58, code);
    CallLong(0xC17011);
    SetFlag(FC, 1);
}
static void sub_C16FB6(void) { c1b_shoot_look(0x0002, 0x1A, 1); Ret_RTL(); }
static void sub_C16F6C(void) { c1b_shoot_look(0xFFFE, 0x1E, 2); Ret_RTL(); }
static void sub_C16F22(void) { c1b_shoot_look(0xFF80, 0x18, 8); Ret_RTL(); }
static void sub_C16ED8(void) { c1b_shoot_look(0x0080, 0x1C, 4); Ret_RTL(); }

/* C1:6E72  Look in the four directions (right, left, up, down); none: wait with the facing animation (6E9F), shoot
 * forward ($56 = 3). */
static void sub_C16E72(void)
{
    CallLong(0xC16FB6); if (GetFlag(FC)) { Ret_RTL(); return; }
    CallLong(0xC16F6C); if (GetFlag(FC)) { Ret_RTL(); return; }
    CallLong(0xC16F22); if (GetFlag(FC)) { Ret_RTL(); return; }
    CallLong(0xC16ED8); if (GetFlag(FC)) { Ret_RTL(); return; }
    CallLong(0xC16E9F);
    ram16_set(0x56, 3);
    ram16_set(0x58, obj_r(0x6C));
    CallLong(0xC17011);
    Ret_RTL();
}

/* C1:6E46  Shooter: +$C0 bit 0 -> EnemyType24Recover; else when the animation is over (+$0C = $0FFF) enter state 1 and look. */
static void sub_C16E46(void)
{
    if (obj_r(0xC0) & 1) { CallLong(0xC16E0E); Ret_RTL(); return; }
    uint16_t a = obj_r(0x0C);
    g_cpu->a = a; g_cpu->y = 0x0C;
    c1b_cmp(a, 0x0FFF);
    if (a != 0x0FFF) { Ret_RTL(); return; }
    obj_w(0xC0, (obj_r(0xC0) & 0xFFF0) | 1);
    CallLong(0xC16E72);
    Ret_RTL();
}

/* C1:71C9  A bomb [$97] is taken: bit 12, cell restored, the object records it (+$BC), C0:E303 with [$97]. */
static void sub_C171C9(void)
{
    ind16_set(0x97, 0, ind16(0x97, 0) | 0x1000);
    ram16_set(0x42, ind16(0x97, 0x0A));
    ram16_set(0x44, ind16(0x97, 2));
    CallLong(0xC0DDF7);
    obj_w(0xBC, ram16(0x97));
    ram16_set(0x82, ram16(0x97));
    ram8_set(0x84, ram8(0x99));
    CallLong(0xC0E303);
    Ret_RTL();
}

/* C1:715A  The shooter turns: stop and snap (C6CE), +$50 = 1, remember the animation (+$BA, +$66), animation by direction
 * $10/$12/$14/$16, +$0C = 0, +$68 bit 15 off, velocities 0, then 71C9. */
static void sub_C1715A(void)
{
    CallLong(0xC1C6CE);
    obj_w(0x50, 1);
    uint16_t a = obj_r(0x6A);
    obj_w(0xBA, a); obj_w(0x66, a);
    a = obj_r(0x6C);
    uint16_t x = (a & 8) ? 0x10 : (a & 1) ? 0x12 : (a & 4) ? 0x14 : 0x16;
    obj_w(0x6A, x);
    obj_w(0x0C, 0);
    obj_w(0x68, obj_r(0x68) & 0x7FFF);
    obj_w(0x14, 0); obj_w(0x16, 0); obj_w(0x1C, 0); obj_w(0x1E, 0);
    CallLong(0xC171C9);
    Ret_RTL();
}

/* ===== C1:6813-6AEC: type $24 (the rising block) ===== */
#define C1B_T24 0x5E4A

/* C1:6AEC  Start: $5E4A bit 0, tiny bookkeeping on P1/object, snap, side = x >= $90 -> $5E4C; y >= $88 -> bit 1. */
static void sub_C16AEC(void)
{
    C1B_WSET(C1B_T24, C1B_W(C1B_T24) | 1);
    obj_w(4, obj_r(4) & 0xFFDF);
    obj_w(6, obj_r(0x2A));
    C1B_WSET(0x8004, C1B_W(0x8004) & 0xFFDF);
    C1B_WSET(0x8006, C1B_W(0x802A));
    CallLong(0xC1C6CE);
    uint16_t a = obj_r(0x10), x = 0;
    c1b_cmp(a, 0x90);
    if (a >= 0x90) x = 1;
    C1B_WSET(0x5E4C, x);
    g_cpu->x = x;
    a = obj_r(0x18);
    g_cpu->y = 0x18; g_cpu->a = a;
    c1b_cmp(a, 0x88);
    if (a >= 0x88) { uint16_t v = C1B_W(0x5E4C) | 2; C1B_WSET(0x5E4C, v); c1b_lda(v); }
    Ret_RTL();
}

/* the "side wall" reaction shared by 68FE / 694F / 69A0: cell + delta is $C2 or free of bit 7 -> done ($5E4A bit 1, C6CE),
 * else once $5E4A bit 10 + animation, y +- 1. */
static void c1b_t24_side(uint16_t delta, uint16_t anim, int up)
{
    uint16_t x = c1b_adc(obj_r(0xA8), delta, 0);
    uint16_t t = ram16(TileMap + x);
    g_cpu->x = x; g_cpu->a = t;
    c1b_cmp(t, 0xC2);
    if (t == 0xC2 || !(t & 0x80)) {
        C1B_WSET(C1B_T24, C1B_W(C1B_T24) | 2);
        CallLong(0xC1C6CE);
        return;
    }
    uint16_t v = C1B_W(C1B_T24);
    if (!(v & 0x400)) {
        C1B_WSET(C1B_T24, v | 0x400);
        obj_w(0x68, 0);
        obj_w(0x6A, anim);
    }
    uint16_t ny = obj_r(0x18) + (up ? 0xFFFF : 1);
    obj_w(0x18, ny);
    g_cpu->y = 0x18; c1b_lda(ny);
}
static void sub_C168FE(void) { c1b_t24_side(0x0002, 0x08, 1); Ret_RTL(); }
static void sub_C1694F(void) { c1b_t24_side(0x0002, 0x0C, 0); Ret_RTL(); }
static void sub_C169A0(void) { c1b_t24_side(0xFFFE, 0x0C, 0); Ret_RTL(); }

/* C1:689A / 6A58  Slide right / left in x until x >= $82 / < $83 ($5E4A bit 2, C6CE); bit 9 + animation $A/$E once. */
static void sub_C1689A(void)
{
    uint16_t a = obj_r(0x10);
    c1b_cmp(a, 0x82);
    if (a >= 0x82) {
        C1B_WSET(C1B_T24, C1B_W(C1B_T24) | 4);
        CallLong(0xC1C6CE);
        Ret_RTL();
        return;
    }
    uint16_t v = C1B_W(C1B_T24);
    if (!(v & 0x200)) { C1B_WSET(C1B_T24, v | 0x200); obj_w(0x68, 0); obj_w(0x6A, 0x0A); }
    uint16_t nx = obj_r(0x10) + 1;
    obj_w(0x10, nx);
    g_cpu->y = 0x10; c1b_lda(nx);
    Ret_RTL();
}
static void sub_C16A58(void)
{
    uint16_t a = obj_r(0x10);
    c1b_cmp(a, 0x83);
    if (a < 0x83) {
        C1B_WSET(C1B_T24, C1B_W(C1B_T24) | 4);
        CallLong(0xC1C6CE);
        Ret_RTL();
        return;
    }
    uint16_t v = C1B_W(C1B_T24);
    if (!(v & 0x200)) { C1B_WSET(C1B_T24, v | 0x200); obj_w(0x68, 0); obj_w(0x6A, 0x0E); }
    uint16_t nx = obj_r(0x10) - 1;
    obj_w(0x10, nx);
    g_cpu->y = 0x10; c1b_lda(nx);
    Ret_RTL();
}

/* C1:6A12  Final climb: bit 11 + animation 8 once, y - 1; on tile 9 the object ends ($8500, $5E48 = 0). */
static void sub_C16A12(void)
{
    uint16_t v = C1B_W(C1B_T24);
    if (!(v & 0x800)) { C1B_WSET(C1B_T24, v | 0x800); obj_w(0x68, 0); obj_w(0x6A, 8); }
    obj_w(0x18, obj_r(0x18) - 1);
    uint16_t cell = obj_r(0xA8);
    uint16_t t = ram16(TileMap + cell) & 0x3F;
    g_cpu->x = cell; g_cpu->y = 0xA8; g_cpu->a = t;
    c1b_cmp(t, 9);
    if (t == 9) { C1B_WSET(0x8500, 0); C1B_WSET(0x5E48, 0); c1b_lda(0); }
    Ret_RTL();
}

/* C1:6858 / 6879 / 68DD  By the bits of $5E4A: bit 1 clear -> the side routine; else bit 2 clear -> 689A / 6A58; else 6A12. */
static void sub_C16858(void)
{
    if (!(C1B_W(C1B_T24) & 2)) CallLong(0xC1694F);
    else if (!(C1B_W(C1B_T24) & 4)) CallLong(0xC1689A);
    else CallLong(0xC16A12);
    Ret_RTL();
}
static void sub_C16879(void)
{
    if (!(C1B_W(C1B_T24) & 2)) CallLong(0xC168FE);
    else if (!(C1B_W(C1B_T24) & 4)) CallLong(0xC1689A);
    else CallLong(0xC16A12);
    Ret_RTL();
}
static void sub_C168DD(void)
{
    if (!(C1B_W(C1B_T24) & 2)) CallLong(0xC169A0);
    else if (!(C1B_W(C1B_T24) & 4)) CallLong(0xC16A58);
    else CallLong(0xC16A12);
    Ret_RTL();
}

/* C1:6813  type $24 per frame: start once ($5E4A bit 0), then by the side $5E4C. */
static void sub_C16813(void)
{
    if (!(C1B_W(C1B_T24) & 1)) CallLong(0xC16AEC);
    uint16_t x = C1B_W(0x84A8), t0 = ram16(TileMap + x);
    g_cpu->x = x; g_cpu->y = 0xA8; c1b_lda(t0);
    if (t0 & 0x80) { Ret_RTL(); return; }
    uint16_t a = C1B_W(0x5E4C);
    g_cpu->a = a;
    c1b_cmp(a, 0);
    if (a == 0) { CallLong(0xC16858); Ret_RTL(); return; }
    c1b_cmp(a, 1);
    if (a == 1) { CallLong(0xC168DD); Ret_RTL(); return; }
    c1b_cmp(a, 2);
    if (a == 2) { CallLong(0xC16879); Ret_RTL(); return; }
    CallLong(0xC169F1);
    Ret_RTL();
}

/* C1:AA39  ObjectInitFields (the shared helper in game.c) as a routine; A9E7 falls into it. */
static void c1b_initfields(void)
{
    ObjectInitFields();
    g_cpu->a = 0; g_cpu->x = 0; g_cpu->y = 0xD0; SetNZ16(0);
}
static void sub_C1AA39(void) { c1b_initfields(); Ret_RTL(); }

/* C1:A9E7  Furnace: new carrier object ($9002/$0C00, type $E3) one cell below ($C2 = furnace cell, $A8/$4C = cell + $80),
 * moving down (+$1C = 1), no slot: nothing. */
static void sub_C1A9E7(void)
{
    CallLong(0xC12EC4);
    if (GetFlag(FC)) { Ret_RTL(); return; }
    CallLong(0xC17000);
    o85w(0, 0x9002); o85w(4, 0x0C00);
    o85w(0xC2, obj_r(0xA8));
    uint16_t c = c1b_adc(obj_r(0xA8), 0x80, 0);
    o85w(0xA8, c); o85w(0x4C, c);
    g_cpu->a = c;
    CallLong(0xC0EE1C);
    o85w(0x10, ram16(0x42));
    o85w(0x18, ram16(0x44));
    o85w(0x7E, 0xE3);
    o85w(0x1C, 1);
    c1b_initfields();
    Ret_RTL();
}

/* C1:A90C  X = a cell: is there a live bomb (state bits 12/14 clear) on it in BombList? C clear = yes ([$97] = it). */
static void sub_C1A90C(void)
{
    ram16_set(0x58, g_cpu->x);
    ram8_set(0x99, 0x7F);
    ram16_set(0x40, 0);
    uint16_t yy = g_cpu->y;
    for (;;) {
        uint16_t b = ram16(C1B_BOMBLIST + ram16(0x40));
        g_cpu->x = ram16(0x40); g_cpu->a = b;
        c1b_cmp(b, 0xFFFF);
        if (b == 0xFFFF) { g_cpu->y = yy; SetFlag(FC, 1); break; }
        ram16_set(0x97, b);
        yy = 0x0A;
        uint16_t a = ind16(0x97, 0x0A);
        g_cpu->a = a;
        c1b_cmp(a, ram16(0x58));
        if (a == ram16(0x58)) {
            uint16_t f = ind16(0x97, 0);
            g_cpu->a = f; SetNZ16(f);
            SetFlag(FZ, !(f & 0x5000));
            if (!(f & 0x5000)) { g_cpu->y = yy; SetFlag(FC, 0); break; }
        }
        ram16_set(0x40, ram16(0x40) + 2);
    }
    Ret_RTL();
}

/* C1:A986  The furnace takes the bomb on cell +$C2: $85 object's +$C4 = bomb, bomb bit 12, cell restored, tile bit 6. */
static void sub_C1A986(void)
{
    ram8_set(0x99, 0x7F);
    ram16_set(0x40, 0);
    uint16_t yy = g_cpu->y;
    for (;;) {
        uint16_t b = ram16(C1B_BOMBLIST + ram16(0x40));
        g_cpu->x = ram16(0x40); g_cpu->a = b;
        c1b_cmp(b, 0xFFFF);
        if (b == 0xFFFF) { g_cpu->y = yy; break; }
        ram16_set(0x97, b);
        o85w(0xC4, b);
        yy = 0xC4;
        uint16_t f = ind16(0x97, 0);
        if (!(f & 0x5000)) {
            uint16_t a = ind16(0x97, 0x0A);
            yy = 0xC2;
            g_cpu->a = a;
            c1b_cmp(a, obj_r(0xC2));
            if (a == obj_r(0xC2)) {
                ind16_set(0x97, 0, f | 0x1000);
                ram16_set(0x42, ind16(0x97, 0x0A));
                ram16_set(0x44, ind16(0x97, 2));
                CallLong(0xC0DDF7);
                uint16_t x = ind16(0x97, 0x0A);
                uint16_t t = ram16(TileMap + x) | 0x40;
                ram16_set(TileMap + x, t);
                g_cpu->x = x; g_cpu->y = 0x0A; g_cpu->a = t; SetNZ16(t);
                break;
            }
        }
        ram16_set(0x40, ram16(0x40) + 2);
    }
    Ret_RTL();
}

/* C1:A93F  X = a cell with a bomb: the furnace swallows it: carrier (A9E7), bomb (A986), carrier type from
 * C5:FC29[bomb type], timer $10; the furnace shows animation 2. */
static void sub_C1A93F(void)
{
    CallLong(0xC1A90C);
    if (GetFlag(FC)) { Ret_RTL(); return; }
    CallLong(0xC1A9E7);
    CallLong(0xC1A986);
    uint16_t t = ind16(0x97, 0) & 0x1F;
    o85w(0xC6, t);
    o85w(0x6A, PeekLong16(0xC5FC29 + (uint16_t)(t << 1)));
    o85w(0xC8, 0x10);
    obj_w(0x6A, 2);
    obj_w(0x68, 0);
    g_cpu->x = (uint16_t)(t << 1); g_cpu->y = 0x68; c1b_lda(0);
    SetFlag(FC, 0);
    Ret_RTL();
}

/*@@MORE@@*/
/*@@TABLE@@*/
#define HOOKS_C1B \
    { 0xC1739A, "BombPushCellFree", sub_C1739A, FM | FX, 0, 0 }, \
    { 0xC1755F, "PushedBombSetDir", sub_C1755F, FM | FX, 0, 0 }, \
    { 0xC17473, "BombPushStart", sub_C17473, FM | FX, 0, 0 }, \
    { 0xC173B7, "BombPushScanRight", sub_C173B7, FM | FX, 0, 0 }, \
    { 0xC173E6, "BombPushScanLeft", sub_C173E6, FM | FX, 0, 0 }, \
    { 0xC17415, "BombPushScanDown", sub_C17415, FM | FX, 0, 0 }, \
    { 0xC17444, "BombPushScanUp", sub_C17444, FM | FX, 0, 0 }, \
    { 0xC17372, "World1BombPushCheck", sub_C17372, FM | FX, 0, 0 }, \
    { 0xC1722A, "WorldBombCheck", sub_C1722A, FM | FX, 0, 0 }, \
    { 0xC171FA, "BombListWorldCheck", sub_C171FA, FM | FX, 0, 0 }, \
    { 0xC17F62, "ChaserFreeCount", sub_C17F62, FM | FX, 0, 0 }, \
    { 0xC17FB8, "ChaserRunLeft", sub_C17FB8, FM | FX, 0, 0 }, \
    { 0xC17FE7, "ChaserRunUp", sub_C17FE7, FM | FX, 0, 0 }, \
    { 0xC18016, "ChaserRunDown", sub_C18016, FM | FX, 0, 0 }, \
    { 0xC18045, "ChaserRunRight", sub_C18045, FM | FX, 0, 0 }, \
    { 0xC17FA0, "ChaserRunAll", sub_C17FA0, FM | FX, 0, 0 }, \
    { 0xC17850, "ChaserAim", sub_C17850, FM | FX, 0, 0 }, \
    { 0xC179E2, "ChaserTurnRound", sub_C179E2, FM | FX, 0, 0 }, \
    { 0xC178A4, "ChaserPickDir", sub_C178A4, FM | FX, 0, 0 }, \
    { 0xC17973, "ChaserCountWalls", sub_C17973, FM | FX, 0, 0 }, \
    { 0xC17BC9, "ChaserWalkRight", sub_C17BC9, FM | FX, 0, 0 }, \
    { 0xC17C01, "ChaserWalkLeft", sub_C17C01, FM | FX, 0, 0 }, \
    { 0xC17C39, "ChaserWalkDown", sub_C17C39, FM | FX, 0, 0 }, \
    { 0xC17C71, "ChaserWalkUp", sub_C17C71, FM | FX, 0, 0 }, \
    { 0xC17CA9, "CorridorScanUp", sub_C17CA9, FM | FX, 0, 0 }, \
    { 0xC17D5B, "CorridorScanDown", sub_C17D5B, FM | FX, 0, 0 }, \
    { 0xC17E08, "CorridorScanLeft", sub_C17E08, FM | FX, 0, 0 }, \
    { 0xC17EB5, "CorridorScanRight", sub_C17EB5, FM | FX, 0, 0 }, \
    { 0xC17B67, "ChaserCorridorChoose", sub_C17B67, FM | FX, 0, 0 }, \
    { 0xC17B34, "ChaserCorridorGo", sub_C17B34, FM | FX, 0, 0 }, \
    { 0xC17B0D, "ChaserStuck", sub_C17B0D, FM | FX, 0, 0 }, \
    { 0xC17A1F, "ChaserStuckTry", sub_C17A1F, FM | FX, 0, 0 }, \
    { 0xC177D0, "ChaserDecide", sub_C177D0, FM | FX, 0, 0 }, \
    { 0xC18290, "EnemySetDirRight", sub_C18290, FM | FX, 0, 0 }, \
    { 0xC182E1, "EnemySetDirLeft", sub_C182E1, FM | FX, 0, 0 }, \
    { 0xC18310, "EnemySetDirDown", sub_C18310, FM | FX, 0, 0 }, \
    { 0xC1833F, "EnemySetDirUp", sub_C1833F, FM | FX, 0, 0 }, \
    { 0xC182BF, "EnemySnapToCell", sub_C182BF, FM | FX, 0, 0 }, \
    { 0xC17755, "ChaserCellStep", sub_C17755, FM | FX, 0, 0 }, \
    { 0xC18098, "EnemyAheadFree", sub_C18098, FM | FX, 0, 0 }, \
    { 0xC1813D, "CellHasBombObject", sub_C1813D, FM | FX, 0, 0 }, \
    { 0xC181BB, "EnemyBombObjInit", sub_C181BB, FM | FX, 0, 0 }, \
    { 0xC18184, "EnemyLayBomb", sub_C18184, FM | FX, 0, 0 }, \
    { 0xC180F1, "EnemyMaybeLayBomb", sub_C180F1, FM | FX, 0, 0 }, \
    { 0xC180D0, "EnemyBombCountdown", sub_C180D0, FM | FX, 0, 0 }, \
    { 0xC186A6, "ChaseGiveUp", sub_C186A6, FM | FX, 0, 0 }, \
    { 0xC1867B, "ChaseRelease", sub_C1867B, FM | FX, 0, 0 }, \
    { 0xC1861F, "ChaseTrackWords", sub_C1861F, FM | FX, 0, 0 }, \
    { 0xC185D5, "ChaseStart", sub_C185D5, FM | FX, 0, 0 }, \
    { 0xC18559, "ChaseClaim", sub_C18559, FM | FX, 0, 0 }, \
    { 0xC18520, "ChaseLook", sub_C18520, FM | FX, 0, 0 }, \
    { 0xC184F7, "ChaseKeep", sub_C184F7, FM | FX, 0, 0 }, \
    { 0xC184B0, "ChaseTick", sub_C184B0, FM | FX, 0, 0 }, \
    { 0xC18573, "EnemyFaceDir", sub_C18573, FM | FX, 0, 0 }, \
    { 0xC18F11, "EnemyFaceDirB", sub_C18F11, FM | FX, 0, 0 }, \
    { 0xC189CA, "EnemyBlastObjInit", sub_C189CA, FM | FX, 0, 0 }, \
    { 0xC18D99, "DetourTurnVert", sub_C18D99, FM | FX, 0, 0 }, \
    { 0xC18DCF, "DetourTurnHoriz", sub_C18DCF, FM | FX, 0, 0 }, \
    { 0xC18CE8, "DetourSideH", sub_C18CE8, FM | FX, 0, 0 }, \
    { 0xC18CFB, "DetourSideV", sub_C18CFB, FM | FX, 0, 0 }, \
    { 0xC18C2C, "DetourTurnVertWalker", sub_C18C2C, FM | FX, 0, 0 }, \
    { 0xC18C8A, "DetourTurnHorizWalker", sub_C18C8A, FM | FX, 0, 0 }, \
    { 0xC18C18, "ChaseDetourTurn", sub_C18C18, FM | FX, 0, 0 }, \
    { 0xC18E05, "ChaseDetourPrefs", sub_C18E05, FM | FX, 0, 0 }, \
    { 0xC18D29, "ChaseDetourFirst", sub_C18D29, FM | FX, 0, 0 }, \
    { 0xC18D0E, "ChaseDetourInit", sub_C18D0E, FM | FX, 0, 0 }, \
    { 0xC18BC1, "ChaseDetourStep", sub_C18BC1, FM | FX, 0, 0 }, \
    { 0xC18BA2, "ChaseDetour", sub_C18BA2, FM | FX, 0, 0 }, \
    { 0xC18EA9, "ChaseStep", sub_C18EA9, FM | FX, 0, 0 }, \
    { 0xC18FB3, "ChaseStartHoriz", Enemy_StartLegHorizontal, FM | FX, 0, 0 }, \
    { 0xC19010, "ChaseStartVert", Enemy_StartLegVertical, FM | FX, 0, 0 }, \
    { 0xC18F58, "ChaseStartLeg", Enemy_StartLeg, FM | FX, 0, 0 }, \
    { 0xC1A887, "PushBlockMarkCells", sub_C1A887, FM | FX, 0, 0 }, \
    { 0xC1A851, "PushBlockGfx", sub_C1A851, FM | FX, 0, 0 }, \
    { 0xC1A827, "PushBlockVelocity", sub_C1A827, FM | FX, 0, 0 }, \
    { 0xC1A810, "PushBlockStart", sub_C1A810, FM | FX, 0, 0 }, \
    { 0xC1A7E9, "PushBlockEnd", sub_C1A7E9, FM | FX, 0, 0 }, \
    { 0xC1A797, "PushBlockArrive", sub_C1A797, FM | FX, 0, 0 }, \
    { 0xC1A72F, "PushBlockDone", sub_C1A72F, FM | FX, 0, 0 }, \
    { 0xC1A6F3, "PushBlockObject", sub_C1A6F3, FM | FX, 0, 0 }, \
    { 0xC1AAA8, "FurnaceAnimOnce", sub_C1AAA8, FM | FX, 0, 0 }, \
    { 0xC1A8CE, "Furnace9F", sub_C1A8CE, FM | FX, 0, 0 }, \
    { 0xC1AAC0, "BombCarrierE3", sub_C1AAC0, FM | FX, 0, 0 }, \
    { 0xC1AF19, "RobotClc", sub_C1AF19, FM | FX, 0, 0 }, \
    { 0xC1AF56, "RobotAtCentre", sub_C1AF56, FM | FX, 0, 0 }, \
    { 0xC1ADF7, "RobotLookLeft", sub_C1ADF7, FM | FX, 0, 0 }, \
    { 0xC1AE3F, "RobotLookDown", sub_C1AE3F, FM | FX, 0, 0 }, \
    { 0xC1AE87, "RobotLookRight", sub_C1AE87, FM | FX, 0, 0 }, \
    { 0xC1AECF, "RobotLookUp", sub_C1AECF, FM | FX, 0, 0 }, \
    { 0xC1AC2E, "RobotFurnaceRecord", sub_C1AC2E, FM | FX, 0, 0 }, \
    { 0xC1AC77, "RobotGoExit", sub_C1AC77, FM | FX, 0, 0 }, \
    { 0xC1ABAA, "RobotExits3", sub_C1ABAA, FM | FX, 0, 0 }, \
    { 0xC1ABD6, "RobotExits2", sub_C1ABD6, FM | FX, 0, 0 }, \
    { 0xC1AC02, "RobotExits1", sub_C1AC02, FM | FX, 0, 0 }, \
    { 0xC1ACD7, "RobotJunction", sub_C1ACD7, FM | FX, 0, 0 }, \
    { 0xC1AD4B, "RobotSlideX", sub_C1AD4B, FM | FX, 0, 0 }, \
    { 0xC1AD76, "RobotSlideY2", sub_C1AD76, FM | FX, 0, 0 }, \
    { 0xC1ADA1, "RobotSlideX2", sub_C1ADA1, FM | FX, 0, 0 }, \
    { 0xC1AD18, "RobotSlide", sub_C1AD18, FM | FX, 0, 0 }, \
    { 0xC1AB87, "RobotChoose", sub_C1AB87, FM | FX, 0, 0 }, \
    { 0xC1AB6B, "RobotThink", sub_C1AB6B, FM | FX, 0, 0 }, \
    { 0xC1B15B, "RobotBombFuse", sub_C1B15B, FM | FX, 0, 0 }, \
    { 0xC1B0FD, "EnemyOnCell", sub_C1B0FD, FM | FX, 0, 0 }, \
    { 0xC1B11A, "RobotBombEnd", sub_C1B11A, FM | FX, 0, 0 }, \
    { 0xC1B0E0, "RobotE2Tick", sub_C1B0E0, FM | FX, 0, 0 }, \
    { 0xC1AF90, "RobotBombUpkeep", sub_C1AF90, FM | FX, 0, 0 }, \
    { 0xC1AB52, "RobotObject", sub_C1AB52, FM | FX, 0, 0 }, \
    { 0xC16631, "ObjGfxCellUpdate", sub_C16631, FM | FX, 0, 0 }, \
    { 0xC1B2D4, "WalkerDrop", sub_C1B2D4, FM | FX, 0, 0 }, \
    { 0xC1B23B, "WalkerScriptEnd", sub_C1B23B, FM | FX, 0, 0 }, \
    { 0xC1B1CA, "WalkerScriptStep", sub_C1B1CA, FM | FX, 0, 0 }, \
    { 0xC1B1AE, "WalkerObject", sub_C1B1AE, FM | FX, 0, 0 }, \
    { 0xC1C6D6, "ObjSnapToCell", sub_C1C6D6, FM | FX, 0, 0 }, \
    { 0xC1C6CE, "ObjStopAndSnap", sub_C1C6CE, FM | FX, 0, 0 }, \
    { 0xC164D6, "EnemyListRemove", sub_C164D6, FM | FX, 0, 0 }, \
    { 0xC16E9F, "ShooterFaceDir", sub_C16E9F, FM | FX, 0, 0 }, \
    { 0xC170E6, "ShotScriptInit", sub_C170E6, FM | FX, 0, 0 }, \
    { 0xC17011, "ShooterSpawnShot", sub_C17011, FM | FX, 0, 0 }, \
    { 0xC16FB6, "ShooterLookRight", sub_C16FB6, FM | FX, 0, 0 }, \
    { 0xC16F6C, "ShooterLookLeft", sub_C16F6C, FM | FX, 0, 0 }, \
    { 0xC16F22, "ShooterLookUp", sub_C16F22, FM | FX, 0, 0 }, \
    { 0xC16ED8, "ShooterLookDown", sub_C16ED8, FM | FX, 0, 0 }, \
    { 0xC16E72, "ShooterLook", sub_C16E72, FM | FX, 0, 0 }, \
    { 0xC16E46, "ShooterTick", sub_C16E46, FM | FX, 0, 0 }, \
    { 0xC171C9, "ShooterTakeBomb", sub_C171C9, FM | FX, 0, 0 }, \
    { 0xC1715A, "ShooterTurn", sub_C1715A, FM | FX, 0, 0 }, \
    { 0xC16AEC, "Type24Start", sub_C16AEC, FM | FX, 0, 0 }, \
    { 0xC168FE, "Type24SideRightUp", sub_C168FE, FM | FX, 0, 0 }, \
    { 0xC1694F, "Type24SideRightDown", sub_C1694F, FM | FX, 0, 0 }, \
    { 0xC169A0, "Type24SideLeftDown", sub_C169A0, FM | FX, 0, 0 }, \
    { 0xC1689A, "Type24SlideRight", sub_C1689A, FM | FX, 0, 0 }, \
    { 0xC16A58, "Type24SlideLeft", sub_C16A58, FM | FX, 0, 0 }, \
    { 0xC16A12, "Type24Climb", sub_C16A12, FM | FX, 0, 0 }, \
    { 0xC16858, "Type24ModeA", sub_C16858, FM | FX, 0, 0 }, \
    { 0xC16879, "Type24ModeC", sub_C16879, FM | FX, 0, 0 }, \
    { 0xC168DD, "Type24ModeB", sub_C168DD, FM | FX, 0, 0 }, \
    { 0xC16813, "Type24Tick", sub_C16813, FM | FX, 0, 0 }, \
    { 0xC1AA39, "ObjectInitFields", sub_C1AA39, FM | FX, 0, 0 }, \
    { 0xC1A9E7, "FurnaceSpawnCarrier", sub_C1A9E7, FM | FX, 0, 0 }, \
    { 0xC1A90C, "BombOnCell", sub_C1A90C, FM | FX, 0, 0 }, \
    { 0xC1A986, "FurnaceTakeBomb", sub_C1A986, FM | FX, 0, 0 }, \
    { 0xC1A93F, "FurnaceSwallow", sub_C1A93F, FM | FX, 0, 0 },
