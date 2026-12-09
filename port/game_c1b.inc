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

/* ===== helpers for the chaser / path code (C1:7xxx-8Fxx) ===== */
#define C1B_W(a)       ram16(0x7E0000 | (a))
#define C1B_WSET(a, v) ram16_set(0x7E0000 | (a), (v))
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
    { 0xC171FA, "EnemyPlayBombs", Enemy_PlayBombs, FM | FX, 0, 0 }, \
    { 0xC17755, "EnemyHuntStep", Enemy_HuntStep, FM | FX, 0, 0 }, \
    { 0xC186A6, "ChaseGiveUp", Enemy_StopPulling, FM | FX, 0, 0 }, \
    { 0xC1867B, "ChaseRelease", Enemy_LetGoOfPlayer, FM | FX, 0, 0 }, \
    { 0xC1861F, "ChaseTrackWords", Enemy_PullPlayer, FM | FX, 0, 0 }, \
    { 0xC185D5, "ChaseStart", Enemy_StartPulling, FM | FX, 0, 0 }, \
    { 0xC18559, "ChaseClaim", Enemy_ClaimPlayer, FM | FX, 0, 0 }, \
    { 0xC18520, "ChaseLook", Enemy_LookToPull, FM | FX, 0, 0 }, \
    { 0xC184F7, "ChaseKeep", Enemy_KeepPulling, FM | FX, 0, 0 }, \
    { 0xC184B0, "ChaseTick", Enemy_PullTick, FM | FX, 0, 0 }, \
    { 0xC18573, "EnemyFaceDir", Enemy_FaceChase, FM | FX, 0, 0 }, \
    { 0xC18F11, "EnemyFaceDirB", Enemy_FaceHurtChase, FM | FX, 0, 0 }, \
    { 0xC189CA, "EnemyBlastObjInit", sub_C189CA, FM | FX, 0, 0 }, \
    { 0xC18BA2, "ChaseDetour", Enemy_ChaseDetour, FM | FX, 0, 0 }, \
    { 0xC18EA9, "ChaseStep", Enemy_ChaseLeg, FM | FX, 0, 0 }, \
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
    { 0xC16631, "ObjGfxCellUpdate", Enemy_NoteGfxCell, FM | FX, 0, 0 }, \
    { 0xC1B2D4, "WalkerDrop", sub_C1B2D4, FM | FX, 0, 0 }, \
    { 0xC1B23B, "WalkerScriptEnd", sub_C1B23B, FM | FX, 0, 0 }, \
    { 0xC1B1CA, "WalkerScriptStep", sub_C1B1CA, FM | FX, 0, 0 }, \
    { 0xC1B1AE, "WalkerObject", sub_C1B1AE, FM | FX, 0, 0 }, \
    { 0xC1C6D6, "ObjSnapToCell", sub_C1C6D6, FM | FX, 0, 0 }, \
    { 0xC1C6CE, "ObjStopAndSnap", sub_C1C6CE, FM | FX, 0, 0 }, \
    { 0xC164D6, "EnemyListRemove", sub_C164D6, FM | FX, 0, 0 }, \
    { 0xC16E46, "EnemyThrowTick", Enemy_ThrowTick, FM | FX, 0, 0 }, \
    { 0xC1715A, "EnemyPickUp", Enemy_PickUp, FM | FX, 0, 0 }, \
    { 0xC16813, "EnemyWalkIn", Enemy_WalkIn, FM | FX, 0, 0 }, \
    { 0xC1AA39, "ObjectInitFields", sub_C1AA39, FM | FX, 0, 0 }, \
    { 0xC1A9E7, "FurnaceSpawnCarrier", sub_C1A9E7, FM | FX, 0, 0 }, \
    { 0xC1A90C, "BombOnCell", sub_C1A90C, FM | FX, 0, 0 }, \
    { 0xC1A986, "FurnaceTakeBomb", sub_C1A986, FM | FX, 0, 0 }, \
    { 0xC1A93F, "FurnaceSwallow", sub_C1A93F, FM | FX, 0, 0 },
