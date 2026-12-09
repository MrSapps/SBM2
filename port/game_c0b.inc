/* Routines translated by the c0b work item (see docs/port-parallel.md, round 2).
 * Included by game.c after the shared helpers. */

/* C0:FE20  NMI body of the stage screen: VRAM/OAM uploads and scroll registers
 * (skipped while mode $1000 has $C0 set), then HDMA enable $420C from $38. */
static void NmiStageUploads(void)
{
    Cpu *c = g_cpu;
    uint16_t m = ram16(0xB9);
    c->a = m;
    SetFlag(FC, m >= 0x1000);
    SetNZ16((uint16_t)(m - 0x1000));
    if (m == 0x1000) {
        uint16_t k = ram16(0xC0);
        c->a = k;
        SetNZ16(k);
        if (k) { Ret_RTL(); return; }
    }
    static const uint32_t seq[] = { 0xC1581C, 0xC15888, 0xCCE2AF, 0xC1348D,
                                    0xC11D94, 0xC11AAE, 0xC107F1, 0xC0159E };
    for (unsigned i = 0; i < sizeof seq / sizeof *seq; i++) CallLong(seq[i]);
    uint8_t b = ram8(0x38);
    WriteLong8(((uint32_t)c->db << 16) | 0x420C, b);
    c->a = (c->a & 0xFF00) | b;
    SetFlag(FN, b & 0x80);
    SetFlag(FZ, !b);
    Ret_RTL();
}

static void c0b_nz8(uint8_t v) { SetFlag(FN, v & 0x80); SetFlag(FZ, !v); }

/* adc / sbc on the real carry flag; C and V are written back to P. */
static uint16_t c0b_adc(uint16_t a, uint16_t b)
{
    uint16_t r = adc16(a, b, GetFlag(FC) ? 1 : 0);
    SetFlag(FC, fc); SetFlag(FV, fv);
    return r;
}
static uint16_t c0b_sbc(uint16_t a, uint16_t b)
{
    uint16_t r = sbc16(a, b, GetFlag(FC) ? 1 : 0);
    SetFlag(FC, fc); SetFlag(FV, fv);
    return r;
}

/* One axis of the accelerators, as the asm leaves A, Y and the flags: vel (whole vw,
 * fraction vf) += acc (aw, af), or -= when +0 has `mask`; a borrow clears the
 * velocity and flips +0 by `flip`. */
static void accel_axis(uint16_t vw, uint16_t vf, uint16_t aw, uint16_t af, uint16_t mask, uint16_t flip)
{
    Cpu *c = g_cpu;
    uint16_t o = obj_r(0);
    c->a = o; SetNZ16(o); SetFlag(FZ, !(o & mask));
    if (!(o & mask)) {
        SetFlag(FC, 0);
        uint16_t r1 = c0b_adc(obj_r(af), obj_r(vf));
        obj_w(vf, r1); c->a = r1; c->y = vf; SetNZ16(r1);
        uint16_t r2 = c0b_adc(obj_r(aw), obj_r(vw));
        obj_w(vw, r2); c->a = r2; c->y = vw; SetNZ16(r2);
    } else {
        SetFlag(FC, 1);
        uint16_t r1 = c0b_sbc(obj_r(vf), obj_r(af));
        obj_w(vf, r1);
        uint16_t r2 = c0b_sbc(obj_r(vw), obj_r(aw));
        obj_w(vw, r2); c->a = r2; c->y = vw; SetNZ16(r2);
        if (!GetFlag(FC)) {
            obj_w(vw, 0);
            obj_w(vf, 0);
            uint16_t n = o ^ flip;
            obj_w(0, n);
            c->a = n; c->y = vf; SetNZ16(n);
        }
    }
}

/* C0:A329  x velocity (+$14.+$16) accelerates by +$24.+$26 (towards the
 * direction bit +0 &4: decelerates to zero). */
static void ObjAccelX(void)
{
    accel_axis(0x14, 0x16, 0x24, 0x26, 4, 5);
    Ret_RTL();
}

/* C0:A2B8  Applies the x and y accelerations (+$24/+$26, +$2C/+$2E) to the velocity. */
static void ObjAccel(void)
{
    Cpu *c = g_cpu;
    uint16_t o1 = obj_r(0x24) | obj_r(0x26);
    c->a = o1; c->y = 0x26; SetNZ16(o1);
    if (o1) CallLong(0xC0A329);
    uint16_t o2 = obj_r(0x2C) | obj_r(0x2E);
    c->a = o2; c->y = 0x2E; SetNZ16(o2);
    if (o2) accel_axis(0x1C, 0x1E, 0x2C, 0x2E, 8, 0xA);
    Ret_RTL();
}

/* One axis of ObjReachTarget, instruction by instruction (A, Y and the flags as the asm
 * leaves them): true when the position (pw.pf) reached the target (tw.tf) or passed it. */
static void c0b_ldy_a(uint16_t off)
{
    g_cpu->y = off; g_cpu->a = obj_r(off); SetNZ16(g_cpu->a);
}
static uint16_t c0b_cmp_y(uint16_t off)
{
    g_cpu->y = off;
    uint16_t r = cmp16(g_cpu->a, obj_r(off));
    SetFlag(FC, fc); SetNZ16(r);
    return r;
}
static int obj_reached(uint16_t pw, uint16_t pf, uint16_t tw, uint16_t tf)
{
    int eq_word;
    c0b_ldy_a(tf);
    uint16_t r = c0b_cmp_y(pf);
    if (r == 0) eq_word = 1;
    else {
        c0b_ldy_a(tf);
        c0b_cmp_y(pf);
        eq_word = !GetFlag(FC);      /* bcc */
        if (!eq_word) {
            c0b_ldy_a(tw);
            c0b_cmp_y(pw);
            return !GetFlag(FC);     /* bcs: not reached */
        }
    }
    (void)eq_word;
    c0b_ldy_a(pw);
    c0b_cmp_y(tw);
    return GetFlag(FZ);
}

/* C0:A228  An object with +0 bit 6 (bit 7) set that reached target +$34.+$36
 * (+$3C.+$3E) in x (y) clears that bit and toggles direction bit 2 (3). */
static void ObjReachTarget(void)
{
    Cpu *c = g_cpu;
    uint16_t o = obj_r(0);
    c->a = o; SetNZ16(o); SetFlag(FZ, !(o & 0x40));
    if (o & 0x40) {
        if (obj_reached(0x14, 0x16, 0x34, 0x36)) {
            uint16_t n = ((obj_r(0) ^ 4) & 0xFFBF);
            obj_w(0, n);
            c->y = 0; c->a = n; SetNZ16(n);
        }
    }
    c0b_ldy_a(0);
    SetFlag(FZ, !(c->a & 0x80));
    if (c->a & 0x80) {
        if (obj_reached(0x1C, 0x1E, 0x3C, 0x3E)) {
            uint16_t n = ((obj_r(0) ^ 8) & 0xFF7F);
            obj_w(0, n);
            c->y = 0; c->a = n; SetNZ16(n);
        }
    }
    Ret_RTL();
}

/* C0:D8E8  Stage-specific random block/item respawn ticker (7F0B00 = active record). */
static void StageRespawnTick(void)
{
    Cpu *c = g_cpu;
    uint16_t stage = ram16(0x1A);
    uint16_t x2 = (uint16_t)(stage << 1);
    SetFlag(FC, stage >> 15);   /* asl A */
    c->x = x2;
    uint16_t v = PeekLong16(0xC5E2A6 + x2);
    c->a = v;
    SetNZ16(v);
    if (!v) { Ret_RTL(); return; }
    uint16_t w = ram16(0x7F0B00);
    c->a = w;
    SetNZ16(w);
    if (w) {
        CallLong(0xC0D88F);
        Ret_RTL();
        return;
    }
    uint16_t a = ram16(0x7E5D7E);
    c->a = a;
    SetNZ16(a);
    if (!(a & 0x8000)) {
        uint16_t t = ram16(0x7E5D0A);
        c->a = t;
        SetNZ16(t);
        if (t) {
            t--;
            c->a = t;
            SetNZ16(t);
            if (t) { ram16_set(0x7E5D0A, t); Ret_RTL(); return; }
        }
    } 
    a = c->a;
    a = stage & 0xF0;
    c->a = a;
    {
        uint16_t r = (uint16_t)(a - 0x20);
        SetFlag(FC, a >= 0x20);
        SetFlag(FZ, a == 0x20);
        SetFlag(FN, r & 0x8000);
    }
    if (a == 0x20) {
        CallLong(0xC0D98D);
        Ret_RTL();
        return;
    }
    uint16_t idx = adc16(ram16(0x402) & 0x1E, ram16(0x7E5D0C), 0);
    SetFlag(FC, fc);
    SetFlag(FV, fv);
    c->a = idx;
    SetNZ16(idx);
    ram16_set(0x7E5D0C, idx);
    c->x = idx;
    uint16_t cell = ram16(0x7F0300 + idx);
    c->a = cell;
    SetNZ16(cell);
    if (!cell) {
        ram16_set(0x7E5D0A, 0);
        ram16_set(0x7E5D0C, 0);
        c->a = 0;
        SetNZ16(0);
        Ret_RTL();
        return;
    }
    c->x = cell;
    ram16_set(0x52, cell);
    uint16_t tile = ram16(TileMap + cell);
    c->a = tile;
    SetNZ16(tile);
    if (tile) { Ret_RTL(); return; }
    CallLong(0xC0D9F0);
    if (GetFlag(FC)) { Ret_RTL(); return; }
    uint16_t m = ram16(0x400) & 0x1E;
    uint16_t nt = PeekLong16(0xC5E366 + m);
    ram16_set(0x7E5D0A, nt);
    uint16_t i = ram16(0x7E5D0C);
    ram16_set(0x7F0B00, ram16(0x7F0700 + i));
    ram16_set(0x7F0B02, ram16(0x7F0300 + i));
    ram16_set(0x7F0B04, 0);
    ram16_set(0x7F0B06, 4);
    c->x = i;
    c->a = 4;
    SetNZ16(4);
    Ret_RTL();
}

/* --- the mover cluster (an object sliding on the tile map; probes of the four
 * corners are kept in the object at +$B0..$B8 and the scratch words $7E5BF4..
 * $7E5C02, the snap targets in $7E5C2A..$7E5C30) --- */
#define W_FLAGS  0x7E5BF4
#define W_SCAN   0x7E5BF6
#define W_X      0x7E5BF8
#define W_Y      0x7E5BFA
#define W_PROBE1 0x7E5BFE
#define W_PROBE2 0x7E5C00
#define W_PROBE3 0x7E5C02

/* Tile at pixel (x4a, y4c) as the probes see it: $C2 with +$FB set counts as
 * $40; the byte goes to +outoff.  save 1/2: also $7E5BF6 = y/x, $7E5C02 = tile. */
static void tile_probe(uint16_t y4c, uint16_t x4a, int save, uint16_t outoff)
{
    ram16_set(dp_TileY, y4c);
    ram16_set(dp_TileX, x4a);
    if (save == 1) ram16_set(W_SCAN, y4c);
    if (save == 2) ram16_set(W_SCAN, x4a);
    StageTile found = Stage_TileUnder(x4a, y4c);
    dead_scratch_poison(DEAD_TILE_LOOKUP);
    fc = found.carry; fv = 0;
    uint16_t t = found.tile;
    cmp16(t, 0xC2);
    uint16_t x = t;
    if (t == 0xC2 && ind8(0x6A, 0xFB)) x = 0x40;
    if (save) ram16_set(W_PROBE3, x);
    ind8_set(0x6A, outoff, (uint8_t)x);
    g_cpu->a = x; g_cpu->x = x; g_cpu->y = outoff;
    SetNZ16(outoff);   /* the last flag-setting instruction is ldy #outoff */
}

/* The corner probes of the object into +$B0..+$B3 (bottom right, top right,
 * top left, bottom left). */
static uint16_t adcv(uint16_t a, uint16_t b) { SetFlag(FC, 0); return c0b_adc(a, b); }
static void corner_probe(uint16_t dy, uint16_t dx, uint16_t outoff)
{
    uint16_t y = adcv(obj_r(0x18), dy);
    uint16_t x = adcv(obj_r(0x10), dx);
    tile_probe(y, x, 0, outoff);
}
static void cornerBR(void) { corner_probe(8, 7, 0xB0); }
static void cornerTR(void) { corner_probe(0xFFF9, 7, 0xB1); }
static void cornerTL(void) { corner_probe(0xFFF9, 0xFFF8, 0xB2); }
static void cornerBL(void) { corner_probe(8, 0xFFF8, 0xB3); }

#define PROBE_HOOK(name, comment, call) \
    comment static void name(void) { load_cv(); call; store_cv(); Ret_RTL(); }

/* C0:B819 / AE99 / B2A3 / B3D1  probes around the point ($7E5BF8, $7E5BFA):
 * up (y-7), right (x+7), left (x-8), down (y+8). */
static void probe_pt(int dy_adc, uint16_t dy, int dx_adc, uint16_t dx, int save, uint16_t outoff)
{
    uint16_t y = dy_adc ? adcv(ram16(W_Y), dy) : ram16(W_Y);
    uint16_t x = dx_adc ? adcv(ram16(W_X), dx) : ram16(W_X);
    tile_probe(y, x, save, outoff);
}
PROBE_HOOK(ProbeUp, , probe_pt(1, 0xFFF9, 0, 0, 1, 0xB7))
PROBE_HOOK(ProbeRight, , probe_pt(0, 0, 1, 7, 2, 0xB5))
PROBE_HOOK(ProbeLeft, , probe_pt(0, 0, 1, 0xFFF8, 2, 0xB6))
PROBE_HOOK(ProbeDown, , probe_pt(1, 8, 0, 0, 1, 0xB8))
/* C0:BEFE / BF37 / BF70 / BFA9  the corner probes as routines. */
PROBE_HOOK(ProbeCornerBR, , cornerBR())
PROBE_HOOK(ProbeCornerTR, , cornerTR())
PROBE_HOOK(ProbeCornerTL, , cornerTL())
PROBE_HOOK(ProbeCornerBL, , cornerBL())

/* Scans from `first` while the tile is solid (bit 7, but a $C2 with +$FB
 * clear is passable): ($7E5BF6 and the moving coordinate step by dir); the
 * result goes to +off.  axis_x: moves in x ($5BF8), else in y ($5BFA). */
static void tile_scan(int axis_x, uint16_t first, int dir, uint16_t off)
{
    ram16_set(W_SCAN, first);
    for (;;) {
        ram16_set(dp_TileY, axis_x ? ram16(W_Y) : ram16(W_SCAN));
        ram16_set(dp_TileX, axis_x ? ram16(W_SCAN) : ram16(W_X));
        StageTile found = Stage_TileUnder(ram16(dp_TileX), ram16(dp_TileY));
        dead_scratch_poison(DEAD_TILE_LOOKUP);
        fc = found.carry; fv = 0;
        g_cpu->a = found.tile; g_cpu->x = found.cell; SetNZ16(found.tile);   /* what C0:BFE2 leaves */
        uint16_t t = found.tile;
        if (!(t & 0x80)) break;
        cmp16(t, 0xC2);
        if (t == 0xC2 && ind8(0x6A, 0xFB)) break;
        ram16_set(W_SCAN, ram16(W_SCAN) + dir);
        uint32_t m = axis_x ? W_X : W_Y;
        ram16_set(m, ram16(m) + dir);
    }
    obj_w(off, ram16(axis_x ? W_X : W_Y));
    g_cpu->a = ram16(axis_x ? W_X : W_Y); g_cpu->y = off;
    SetNZ16(off);   /* ldy #off is the last flag-setting instruction */
}

/* C0:B8FE up / B4B6 down / B252 left / B380 right. */
static void ScanUp(void)    { load_cv(); tile_scan(0, adc16(ram16(W_Y), 0xFFF9, 0), +1, 0x18); store_cv(); Ret_RTL(); }
static void ScanDown(void)  { load_cv(); tile_scan(0, adc16(ram16(W_Y), 8, 0),      -1, 0x18); store_cv(); Ret_RTL(); }
static void ScanLeft(void)  { load_cv(); tile_scan(1, adc16(ram16(W_X), 7, 0),      -1, 0x10); store_cv(); Ret_RTL(); }
static void ScanRight(void) { load_cv(); tile_scan(1, adc16(ram16(W_X), 0xFFF8, 0), +1, 0x10); store_cv(); Ret_RTL(); }

/* C0:B951 / B968  snap the x (+$10/+$12) or y (+$18/+$1A) to $7E5C2C.2A / 30.2E. */
static void SnapX(void) { obj_w(0x12, ram16(0x7E5C2A)); obj_w(0x10, ram16(0x7E5C2C)); }
static void SnapY(void) { obj_w(0x1A, ram16(0x7E5C2E)); obj_w(0x18, ram16(0x7E5C30)); }

typedef struct {
    uint16_t head, set1, flag1, set2, flag2;
    int y_axis, first_is_p2;
    void (*probe1)(void), (*probe2)(void);
    uint16_t off1, off2;
} SlideDesc;

/* The four "slide until blocked" handlers: with probe words $5BFE/$5C00 (bit 7
 * = solid), push the object back along the free axis until the corner probe
 * is no longer solid; $43 under the corner ends it with the object stopped. */
static void slide_run(const SlideDesc *d)
{
    Cpu *c = g_cpu;
    load_cv();
    c->a = d->head; c->y = 0x5C; SetNZ16(d->head);
    ind16_set(0x6A, 0x5C, d->head);
    uint16_t pa = ram16(W_PROBE1), pb = ram16(W_PROBE2);
    uint16_t ab = pa & pb;
    c->a = ab; SetNZ16(ab); SetFlag(FZ, !(ab & 0x80));
    if (ab & 0x80) goto done;
    {
        uint16_t fa = d->first_is_p2 ? pb : pa;
        uint16_t sa = d->first_is_p2 ? pa : pb;
        int second;
        c->a = fa; SetNZ16(fa); SetFlag(FZ, !(fa & 0x80));
        if (fa & 0x80) second = 0;
        else {
            c->a = sa; SetNZ16(sa); SetFlag(FZ, !(sa & 0x80));
            if (sa & 0x80) second = 1; else goto done;
        }
        uint16_t woff = d->y_axis ? 0x18 : 0x10, foff = woff + 2;
        uint32_t sw = d->y_axis ? 0x7E5C30 : 0x7E5C2C, sf = sw - 2;
        uint16_t bw = d->y_axis ? 0xA0 : 0xA4, bf = bw + 2;
        uint16_t p3 = ram16(W_PROBE3);
        c->a = p3; SetNZ16(p3); SetFlag(FZ, !(p3 & 0x80));
        if (p3 & 0x80) {
            if (d->y_axis) { SnapX(); c->a = ram16(0x7E5C2C); c->y = 0x10; }
            else { SnapY(); c->a = ram16(0x7E5C30); c->y = 0x18; }
            SetNZ16(c->a);
            uint16_t sv = second ? d->set2 : d->set1;
            ind16_set(0x6A, 0x5C, sv);
            c->a = sv; c->y = 0x5C; SetNZ16(sv);
        } else {
            uint16_t fl = (second ? d->flag2 : d->flag1) | ram16(W_FLAGS);
            ram16_set(W_FLAGS, fl);
            c->a = fl; SetNZ16(fl);
        }
        uint16_t r1, r2;
        if (!second) {
            r1 = sbc16(ram16(sf), obj_r(bf), 1);
            obj_w(foff, r1);
            c->a = r1; c->y = foff; SetNZ16(r1);
            r2 = sbc16(ram16(sw), obj_r(bw), fc);
        } else {
            r1 = adc16(obj_r(bf), ram16(sf), 0);
            obj_w(foff, r1);
            c->a = r1; c->y = foff; SetNZ16(r1);
            r2 = adc16(obj_r(bw), ram16(sw), fc);
        }
        obj_w(woff, r2);
        c->a = r2; c->y = woff; SetNZ16(r2);
        for (;;) {
            (second ? d->probe2 : d->probe1)();
            uint16_t off = second ? d->off2 : d->off1;
            uint16_t v = ind8(0x6A, off);
            c->a = v; c->y = off;
            uint16_t r = cmp16(v, 0x43);
            SetNZ16(r);
            if (v == 0x43) {
                uint8_t fb = ind8(0x6A, 0xFA);
                c->a = fb; c->y = 0xFA; SetNZ16(fb);
                if (fb) goto done;
                ind16_set(0x6A, 0x5C, d->head);
                c->a = d->head; c->y = 0x5C; SetNZ16(d->head);
                store_cv();
                CallLong(0xC1C6CE);
                Ret_RTL();
                return;
            }
            SetFlag(FZ, !(v & 0x80));
            if (!(v & 0x80)) goto done;
            uint16_t nv = obj_r(woff) + (second ? -1 : 1);
            obj_w(woff, nv);
            c->a = nv; c->y = woff; SetNZ16(nv);
        }
    }
done:
    store_cv();
    Ret_RTL();
}

/* C0:B97B (x axis, left/right corners top), BAA4 (bottom), BBCD, BCF6 (y axis). */
static void SlideTop(void)
{
    static const SlideDesc d = { 0x10, 4, 0x200, 2, 0x100, 0, 0, cornerTL, cornerTR, 0xB2, 0xB1 };
    slide_run(&d);
}
static void SlideBottom(void)
{
    static const SlideDesc d = { 8, 4, 0x200, 2, 0x100, 0, 0, cornerBL, cornerBR, 0xB3, 0xB0 };
    slide_run(&d);
}
static void SlideRight(void)
{
    static const SlideDesc d = { 2, 0x10, 0x800, 8, 0x400, 1, 0, cornerTR, cornerBR, 0xB1, 0xB0 };
    slide_run(&d);
}
static void SlideLeft(void)
{
    static const SlideDesc d = { 4, 0x10, 0x800, 8, 0x400, 1, 1, cornerTL, cornerBL, 0xB2, 0xB3 };
    slide_run(&d);
}

/* --- animated block objects (list $7E2860: +0 cell word, +2 cell, +4 type/cell2,
 * +6 delay, +8 frame, +$A/+$B/+$C frame table pointer) --- */

/* C0:DA60  One tick of an animation object on odd NmiFrames: wait out the delay,
 * then read the next frame record (gfx, delay, tile) from the table at [+$A],
 * run the stage's tile-change handler (DB1D) and write the cell. $FFFF ends it
 * (loops when +0 bit 14 is set). */
static void AnimBlockTick(void)
{
    if (!(ram16(0x32) & 1)) { Ret_RTL(); return; }
    uint16_t stage = ram16(0x1A);
    SetFlag(FC, stage >= 2);
    if (stage != 2) {
        uint16_t it = ram16(CellItems + obj_r(4));
        SetFlag(FC, it >= 0xC1);
        if (it == 0xC1) { obj_w(0, 0xFFFF); Ret_RTL(); return; }
    }
    uint16_t t = obj_r(6) & 0xFF;
    if (t && --t) { obj_w(6, t); Ret_RTL(); return; }
    for (;;) {
        ram8_set(0x6D, ind8(0x6A, 0xA));
        ram8_set(0x6E, ind8(0x6A, 0xB));
        ram8_set(0x6F, ind8(0x6A, 0xC));
        uint16_t y = (uint16_t)(obj_r(8) << 3);
        uint32_t tab = ram16(0x6D) | (uint32_t)ram8(0x6F) << 16;
        uint16_t v = PeekLong16(tab + y);
        SetFlag(FC, v == 0xFFFF);
        if (v != 0xFFFF) {
            ram16_set(0x7E5CD8, v);
            ram16_set(0x7E5CDA, PeekLong16(tab + y + 2));
            ram16_set(0x7E5CDC, PeekLong16(tab + y + 4));
            CallLong(0xC0DB1D);
            uint16_t c2 = obj_r(2), c4 = obj_r(4);
            ram16_set(TileGfxMap + c2, ram16(0x7E5CD8));
            ram16_set(TileGfxMap2 + c2, ram16(0x7E5CD8));
            ram16_set(TileMap + c4, ram16(0x7E5CDC));
            ram16_set(CellItems + c4, ram16(0x7E5CDC));
            obj_w(6, ram16(0x7E5CDA));
            obj_w(8, obj_r(8) + 1);
            Ret_RTL();
            return;
        }
        if (!(obj_r(0) & 0x4000)) { obj_w(0, 0xFFFF); Ret_RTL(); return; }
        obj_w(6, 0);
        obj_w(8, 0);
    }
}

/* C0:DA42  Runs AnimBlockTick for every object of list $7E2860 (after FreeSlotsA). */
static void AnimBlocksTick(void)
{
    CallLong(0xC0DE63);
    ram16_set(0x1C, 0);
    for (;;) {
        uint16_t x = ram16(0x1C);
        uint16_t o = ram16(0x7E2860 + x);
        g_cpu->x = x;
        if (o == 0xFFFF) { g_cpu->a = o; SetFlag(FC, 1); SetNZ16(0); break; }
        g_cpu->a = o;
        ram16_set(0x6A, o);
        CallLong(0xC0DA60);
        ram16_set(0x1C, ram16(0x1C) + 2);
        if (!ram16(0x1C)) { SetNZ16(0); break; }
        SetNZ16(ram16(0x1C));
    }
    Ret_RTL();
}

/* C0:DCDA  Block that is being destroyed: puts the cell's tile ($C2, or $41
 * for type 4), counts the delay in +7, then steps the frame table at
 * C5:[C5F3ED + type*2] (offsets in +5) into TileGfxMap; at the end (or when
 * the item is $C1) calls DD76. */
static void BlockDestroyTick(void)
{
    Cpu *c = g_cpu;
    uint16_t r;
    ram16_set(0x5E, 0xC2);
    uint16_t ty = ind8(0x6A, 4);
    c->y = 4; c->a = ty;
    r = cmp16(ty, 4); SetFlag(FC, fc); SetNZ16(r);
    uint16_t t5e = 0xC2;
    if (ty == 4) { t5e = 0x41; ram16_set(0x5E, 0x41); c->a = 0x41; SetNZ16(0x41); }
    uint16_t cell = obj_r(2);
    c->y = 2; c->x = cell; c->a = cell; SetNZ16(cell);
    c->a = t5e; SetNZ16(t5e);
    ram16_set(TileMap + cell, t5e);
    uint16_t it = ram16(CellItems + cell);
    c->a = it; SetNZ16(it);
    r = cmp16(it, 0xC1); SetFlag(FC, fc); SetNZ16(r);
    if (it != 0xC1) {
        uint8_t d = ind8(0x6A, 7);
        c->a = d; c->y = 7; c0b_nz8(d);
        if (d) {
            d--;
            c->a = d; c0b_nz8(d);
            if (d) { ind8_set(0x6A, 7, d); Ret_RTL(); return; }
        }
        uint8_t b6 = ind8(0x6A, 6);
        ind8_set(0x6A, 7, b6);
        ram8_set(0x6F, 0xC5);
        c->a = 0xC5; c->y = 7; c0b_nz8(0xC5);
        uint8_t type = ind8(0x6A, 4);
        uint8_t a8 = (uint8_t)(type << 1);
        SetFlag(FC, type & 0x80);
        c->a = a8; c->y = 4; c0b_nz8(a8);
        uint16_t x = a8;
        c->x = x; SetNZ16(x);
        uint16_t w = PeekLong16(0xC5F3ED + x);
        c->a = w; SetNZ16(w);
        ram16_set(0x6D, w);
        uint8_t b5 = ind8(0x6A, 5);
        c->a = b5; c->y = 5; c0b_nz8(b5);
        c->x = b5; SetNZ16(b5);
        uint8_t n5 = (uint8_t)(b5 + 2);
        ind8_set(0x6A, 5, n5);
        c->a = n5; c0b_nz8(n5);
        c->y = b5; SetNZ16(b5);
        uint16_t v = PeekLong16(0xC50000 + w + b5);
        c->a = v; SetNZ16(v);
        r = cmp16(v, 0xFFFF); SetFlag(FC, fc); SetNZ16(r);
        if (v != 0xFFFF) {
            ram16_set(0x50, v);
            uint16_t o8 = obj_r(8);
            c->y = 8; c->a = o8; SetNZ16(o8);
            uint16_t sw = (uint16_t)(o8 << 8 | o8 >> 8);
            c->a = sw; c0b_nz8((uint8_t)sw);
            uint16_t res = sw | v;
            c->a = res; SetNZ16(res);
            ram16_set(0x50, res);
            uint16_t o0 = obj_r(0);
            c->a = o0; c->x = o0; SetNZ16(o0);
            c->a = res; SetNZ16(res);
            ram16_set(TileGfxMap + o0, res);
            Ret_RTL();
            return;
        }
    }
    CallLong(0xC0DD76);
    Ret_RTL();
}

/* C0:DCB4  Runs BlockDestroyTick for every object of list $7E2860 (after
 * FreeSlotsB) on odd NmiFrames. */
static void BlocksDestroyTick(void)
{
    if (g_cpu->p & FM) {
        /* M=8: `bit #$01` is two bytes, so the next two decode as BRK #$D0. Its vector is an RTI (00:FD83), which
         * changes nothing (the pushed bytes sit below SP), and the next two, ORA ($6B,X), fold a byte read through
         * a pointer in the direct page into A. Then JSL C0DEA5 (which leaves M and X 16 bit) and the loop below. */
        uint8_t b = ram8(0x32);
        uint8_t v = ReadLong8((uint32_t)g_cpu->db << 16 | ram16((uint16_t)(0x6B + g_cpu->x)));
        b |= v;
        g_cpu->a = (g_cpu->a & 0xFF00) | b;
        SetNZ8(b);
        CallLong(0xC0DEA5);
    } else {
        uint16_t f = ram16(0x32);
        g_cpu->a = f;
        SetFlag(FN, f & 0x8000);
        SetFlag(FZ, !(f & 1));
        if (!(f & 1)) { Ret_RTL(); return; }
        CallLong(0xC0DEA5);
    }
    ram16_set(0x1C, 0);
    for (;;) {
        uint16_t x = ram16(0x1C);
        uint16_t o = ram16(0x7E2860 + x);
        g_cpu->x = x;
        g_cpu->a = o;
        if (o == 0xFFFF) { SetFlag(FC, 1); SetNZ16(0); break; }
        ram16_set(0x6A, o);
        CallLong(0xC0DCDA);
        ram16_set(0x1C, ram16(0x1C) + 2);
        if (!ram16(0x1C)) { SetNZ16(0); break; }
        SetNZ16(ram16(0x1C));
    }
    Ret_RTL();
}

/* C0:A7FA  Object whose +$C is $0FFF: freezes (+$60 bit 11), parks it at x 0, y $F0. */
static void ObjFreeze(void)
{
    Cpu *c = g_cpu;
    uint16_t v = obj_r(0xC);
    c->y = 0xC; c->a = v;
    SetNZ16(cmp16(v, 0xFFF));
    SetFlag(FC, fc);
    if (v != 0xFFF) { Ret_RTL(); return; }
    uint16_t f = obj_r(0x60);
    c->y = 0x60; c->a = f; SetNZ16(f);
    SetFlag(FZ, !(f & 0x800));
    if (f & 0x800) { Ret_RTL(); return; }
    obj_w(0x60, f | 0x800);
    obj_w(0x10, 0);
    obj_w(0x18, 0xF0);
    obj_w(0xA8, 0);
    uint16_t m = ram16(0xB9);
    c->a = m; c->y = 0xA8; SetNZ16(m);
    if (m & 0x8000) CallLong(0xC097A0);
    Ret_RTL();
}

/* C0:A474  One update of a live object (bit 15 of +0): freeze check, hit check,
 * motion, acceleration, move, target check, flash, wish/control. */
static void ObjUpdate(void)
{
    uint16_t f = obj_r(0);
    if (!(f & 0x8000)) { Ret_RTL(); return; }
    if (f & 0x800) { CallLong(0xC0A7FA); Ret_RTL(); return; }
    if (obj_r(0x52) & 1) {
        if (obj_r(2) & 0x80) {
            CallLong(0xC0A5C9);   /* PlayerHitCheck */
            CallLong(0xC0C055);   /* PlayerSaveMotion */
        } else {
            if (!(obj_r(0x52) & 0x800)) {
                CallLong(0xC0A834);
                CallLong(0xC0A5C9);
                CallLong(0xC0A570);   /* ObjFlashTick */
                Ret_RTL();
                return;
            }
        }
    } else {
        CallLong(0xC0A5C9);
        CallLong(0xC0C01C);   /* PlayerMotionUpdate */
    }
    CallLong(0xC0A2B8);
    CallLong(0xC0A380);   /* ObjMove */
    CallLong(0xC0A228);
    CallLong(0xC0A570);
    CallLong(0xC0A6FD);
    CallLong(0xC0A4F7);   /* ObjCellGfx */
    if (!(obj_r(0x7E) & 0xFF00) && !(obj_r(0x52) & 0x800)) {
        CallLong(0xC0A98E);   /* ObjControl */
        CallLong(0xC0986A);
    }
    Ret_RTL();
}

/* C0:D9F0  Carry set when cell $52 is the cell of an object of list $7E2620
 * (+$A8) or the one beside it (+-2, +-$80); $54 = the last cell looked at. */
static void CellNearObject(void)
{
    Cpu *c = g_cpu;
    ram8_set(0x99, 0x7E);
    c->a = (c->a & 0xFF00) | 0x7E;
    ram16_set(0x40, 0);
    for (;;) {
        uint16_t x = ram16(0x40);
        uint16_t o = ram16(0x7E2620 + x);
        c->x = x; c->a = o; SetNZ16(o);
        uint16_t r = cmp16(o, 0xFFFF);
        SetFlag(FC, fc); SetNZ16(r);
        if (o == 0xFFFF) { SetFlag(FC, 0); Ret_RTL(); return; }
        ram16_set(0x97, o);
        uint16_t pos = ind16(0x97, 0xA8), t = ram16(0x52);
        c->y = 0xA8; c->a = pos; SetNZ16(pos);
        ram16_set(0x54, pos);
        r = cmp16(pos, t); SetFlag(FC, fc); SetNZ16(r);
        if (pos == t) goto hit;
        SetFlag(FC, 0);
        c->a = c0b_adc(pos, 2); SetNZ16(c->a);
        r = cmp16(c->a, t); SetFlag(FC, fc); SetNZ16(r);
        if (c->a == t) goto hit;
        c->a = pos; SetNZ16(pos);
        SetFlag(FC, 1);
        c->a = c0b_sbc(pos, 2); SetNZ16(c->a);
        r = cmp16(c->a, t); SetFlag(FC, fc); SetNZ16(r);
        if (c->a == t) goto hit;
        c->a = pos; SetNZ16(pos);
        SetFlag(FC, 0);
        c->a = c0b_adc(pos, 0x80); SetNZ16(c->a);
        r = cmp16(c->a, t); SetFlag(FC, fc); SetNZ16(r);
        if (c->a == t) goto hit;
        c->a = pos; SetNZ16(pos);
        SetFlag(FC, 1);
        c->a = c0b_sbc(pos, 0x80); SetNZ16(c->a);
        r = cmp16(c->a, t); SetFlag(FC, fc); SetNZ16(r);
        if (c->a == t) goto hit;
        ram16_set(0x40, x + 2);
    }
hit:
    SetFlag(FC, 1);
    Ret_RTL();
}

/* C0:D88F  Steps the block-respawn animation record at $7F0B00: after its
 * delay, the next graphics word of C5:E386 goes to the cell's gfx; $8000 ends
 * it, else the cell becomes tile $C2. */
static void RespawnAnimStep(void)
{
    Cpu *c = g_cpu;
    uint8_t t = ram8(0x7F0B07);
    c->a = (c->a & 0xFF00) | t; c0b_nz8(t);
    if (t) {
        t--;
        c->a = (c->a & 0xFF00) | t; c0b_nz8(t);
        if (t) { ram8_set(0x7F0B07, t); Ret_RTL(); return; }
    }
    ram8_set(0x7F0B07, ram8(0x7F0B06));
    uint16_t x = ram16(0x7F0B04);
    uint16_t v = PeekLong16(0xC5E386 + x);
    ram16_set(0x40, v);
    ram16_set(0x7F0B04, (uint16_t)(x + 2));
    c->x = (uint16_t)(x + 2);
    c->a = v; SetNZ16(v);
    if (v & 0x8000) {
        ram16_set(0x7F0B00, 0);
        c->a = 0; SetNZ16(0);
    } else {
        uint16_t g = ram16(0x7F0B00);
        ram16_set(TileGfxMap + g, v);
        uint16_t cl = ram16(0x7F0B02);
        ram16_set(TileMap + cl, 0xC2);
        ram16_set(BlastMap + cl, 0);
        c->x = cl; c->a = 0; SetNZ16(0);
    }
    Ret_RTL();
}

/* C0:D98D  Stage 2x: picks the first free listed cell ($7F0300) that is empty
 * and not near an object, and starts a respawn animation there. */
static void RespawnPick(void)
{
    Cpu *c = g_cpu;
    ram16_set(0x7E5D0A, 0x140);
    ram16_set(0x42, 0);
    c->a = 0; SetNZ16(0x140);
    for (;;) {
        uint16_t i = ram16(0x42);
        ram16_set(0x7E5D0C, i);
        uint16_t cell = ram16(0x7F0300 + i);
        c->x = i; c->a = cell; SetNZ16(cell);
        if (!cell) {
            ram16_set(0x7E5D7E, 0);
            c->a = 0; SetNZ16(0);
            Ret_RTL();
            return;
        }
        uint16_t tile = ram16(TileMap + cell);
        c->x = cell; c->a = tile; SetNZ16(tile);
        ram16_set(0x52, cell);
        if (!tile) {
            CallLong(0xC0D9F0);
            if (!GetFlag(FC)) {
                c->a = 0x8000; SetNZ16(0x8000);
                ram16_set(0x7E5D7E, 0x8000);
                uint16_t k = ram16(0x7E5D0C);
                ram16_set(0x7F0B00, ram16(0x7F0700 + k));
                ram16_set(0x7F0B02, ram16(0x7F0300 + k));
                ram16_set(0x7F0B04, 0);
                ram16_set(0x7F0B06, 4);
                c->x = k; c->a = 4; SetNZ16(4);
                Ret_RTL();
                return;
            }
        }
        ram16_set(0x42, (uint16_t)(i + 2));
    }
}

/* ===== round 3 ===== */

/* C0:F60E  DMA 640 bytes from $7FA0C0 to VRAM $4060 (skipped with mode bit 11). */
static void DmaStageGfx(void)
{
    if (!(ram16(0xB9) & 0x800)) {
        ppu_w(0x2116, 0x60); ppu_w(0x2117, 0x40);
        ppu_w(0x4320, 1); ppu_w(0x4321, 0x18);
        ppu_w(0x4322, 0xC0); ppu_w(0x4323, 0xA0); ppu_w(0x4324, 0x7F);
        ppu_w(0x4325, 0x40); ppu_w(0x4326, 3);
        ppu_w(0x420B, 4);
        g_cpu->a = (g_cpu->a & 0xFF00) | 4;
    }
    Ret_RTL();
}

/* C0:F354  Clears 2048 words of VRAM from $5800. */
static void VramClear5800(void)
{
    ppu_w(0x2116, 0);
    ppu_w(0x2117, 0x58);
    for (int i = 0; i < 0x800; i++) { ppu_w(0x2118, 0); ppu_w(0x2119, 0); }
    g_cpu->a &= 0xFF00;
    g_cpu->y = 0;
    SetNZ16(0);
    Ret_RTL();
}

/* C0:F415  Clears the 2 KB table $7F0300. */
static void ClearCellList(void)
{
    for (int i = 0; i < 0x800; i++) ram16_set(0x7F0300 + i * 2, 0);
    g_cpu->a = 0; g_cpu->x = 0x1000; g_cpu->y = 0;
    SetNZ16(0);
    Ret_RTL();
}

/* C0:F428  On stages with a respawn table, lists every empty (tile $C2, no item)
 * cell of the 32x32 map into $7F0300 (cell) / $7F0700 (graphics index). */
static void BuildRespawnList(void)
{
    uint16_t stage = ram16(0x1A);
    if (!PeekLong16(0xC5E2A6 + stage * 2)) { SetFlag(FC, 0); Ret_RTL(); return; }
    CallLong(0xC0F415);
    ram16_set(0x5E, 0x20); ram16_set(0x58, 0x20);
    ram16_set(0x5C, 0); ram16_set(0x5A, 0); ram16_set(0x50, 0);
    load_cv();
    for (;;) {
        ram16_set(dp_TileY, ram16(0x5C));
        ram16_set(dp_TileX, ram16(0x5A));
        StageTile found = Stage_TileUnder(ram16(dp_TileX), ram16(dp_TileY));
        dead_scratch_poison(DEAD_TILE_LOOKUP);
        fc = found.carry; fv = 0;
        g_cpu->a = found.tile; g_cpu->x = found.cell; SetNZ16(found.tile);   /* what C0:BFE2 leaves */
        uint16_t x = found.cell;
        ram16_set(0x48, x);
        uint16_t t = ram16(TileMap + x);
        cmp16(t, 0xC2);
        if (t == 0xC2 && ram16(CellItems + x) == 0) {
            uint16_t o = ram16(0x50);
            ram16_set(0x7F0300 + o, ram16(0x48));
            ram16_set(dp_TileY, ram16(0x5C));
            ram16_set(dp_TileX, ram16(0x5A));
            store_cv();
            CallLong(0xC0A515);   /* TileGfxIndexAtXY */
            load_cv();
            ram16_set(0x7F0700 + o, ram16(0x46));
            ram16_set(0x50, o + 2);
        }
        ram16_set(0x5A, adc16(ram16(0x5A), 0x10, 0));
        ram16_set(0x58, ram16(0x58) - 1);
        if (ram16(0x58)) continue;
        ram16_set(0x58, 0x20);
        ram16_set(0x5C, adc16(ram16(0x5C), 0x10, 0));
        ram16_set(0x5A, 0);
        ram16_set(0x5E, ram16(0x5E) - 1);
        if (!ram16(0x5E)) break;
    }
    store_cv();
    Ret_RTL();
}

/* The four BlastMap clearers: for the up-to-(+7 byte of [$82]) + 1 cell records
 * (6 bytes each) of the list at [$82]+off, clear BlastMap at their cell (+2).
 * kind 0: stop at $FFFF first word (E318: off $C4, E355: $88, E394: $4C; the
 * last two keep the cell in $5E); kind 1 (E3E7, off $10): stop at cell >= $2000
 * or first word $FFFF. */
static void blast_clear(uint16_t off, int keep5e, int kind)
{
    Cpu *c = g_cpu;
    uint16_t r;
    c->y = 7;
    uint8_t n = (uint8_t)(ind8(0x82, 7) + 1);
    ram16_set(0x4E, n);
    uint8_t b84 = ram8(0x84);
    ram8_set(0x72, b84);
    uint16_t base = ram16(0x82);
    c->a = base; SetNZ16(base);
    SetFlag(FC, 0);
    uint16_t p = c0b_adc(base, off);
    c->a = p; SetNZ16(p);
    ram16_set(0x70, p);
    for (;;) {
        if (kind == 1) {
            uint16_t cl = ind16(0x70, 2);
            c->y = 2; c->a = cl; SetNZ16(cl);
            r = cmp16(cl, 0x2000); SetFlag(FC, fc); SetNZ16(r);
            if (cl >= 0x2000) break;
        }
        uint16_t v = ind16(0x70, 0);
        c->a = v; SetNZ16(v);
        r = cmp16(v, 0xFFFF); SetFlag(FC, fc); SetNZ16(r);
        if (v == 0xFFFF) break;
        uint16_t cell = ind16(0x70, 2);
        c->y = 2; c->a = cell; SetNZ16(cell);
        if (keep5e) ram16_set(0x5E, cell);
        c->x = cell;
        ram16_set(BlastMap + cell, 0);
        c->a = 0; SetNZ16(0);
        uint16_t k = (uint16_t)(ram16(0x4E) - 1);
        ram16_set(0x4E, k);
        SetNZ16(k);
        if (!k) break;
        SetFlag(FC, 0);
        p = c0b_adc(ram16(0x70), 6);
        c->a = p; SetNZ16(p);
        ram16_set(0x70, p);
    }
    Ret_RTL();
}
static void BlastClearC4(void) { blast_clear(0xC4, 0, 0); }
static void BlastClear88(void) { blast_clear(0x88, 1, 0); }
static void BlastClear4C(void) { blast_clear(0x4C, 1, 0); }
static void BlastClear10(void) { blast_clear(0x10, 0, 1); }

/* C0:CD2C  +$DA = the cell step of the direction bits in +$6E ($200 -2, $100 +2,
 * $800 -$80, else +$80). */
static void ObjDirStep(void)
{
    uint16_t v = obj_r(0x6E), x = 0x80;
    if (v & 0x200) x = 0xFFFE;
    else if (v & 0x100) x = 2;
    else if (v & 0x800) x = 0xFF80;
    g_cpu->x = x; g_cpu->a = x; g_cpu->y = 0xDA;
    obj_w(0xDA, x);
    Ret_RTL();
}

/* C0:FDEF  NMI body of the battle screen (like NmiStageUploads). */
static void NmiBattleUploads(void)
{
    Cpu *c = g_cpu;
    uint16_t m = ram16(0xB9);
    SetFlag(FC, m >= 0x1000);
    if (!(m == 0x1000 && ram16(0xC0))) {
        static const uint32_t seq[] = { 0xC0211A, 0xC0F60E, 0xC1348D, 0xC11D41,
                                        0xC11356, 0xC107F1, 0xC0159E };
        c->a = m;
        for (unsigned i = 0; i < sizeof seq / sizeof *seq; i++) CallLong(seq[i]);
        WriteLong8(((uint32_t)c->db << 16) | 0x420C, ram8(0x38));
        c->a = (c->a & 0xFF00) | ram8(0x38);
    }
    Ret_RTL();
}

/* C0:C628  Marks the object (+$6E bit 14) and clears +$0E bit 8. */
static void ObjMarkStop(void)
{
    obj_w(0x6E, obj_r(0x6E) | 0x4000);
    obj_w(0x0E, obj_r(0x0E) & 0xFEFF);
    Ret_RTL();
}

/* C0:CBF2  Looks at the four neighbour cells for tile $55/$49/$50; writes the
 * direction ($100.. in [$97]) and flags the object; carry set when found. */
static void ObjFindExit(void)
{
    static const int16_t step[4] = { 2, -2, -0x80, 0x80 };
    static const uint16_t dirv[4] = { 0x100, 0x200, 0x800, 0x400 };
    load_cv();
    uint16_t base = obj_r(0xA8);
    ram16_set(0x40, base);
    for (int i = 0; i < 4; i++) {
        uint16_t x = adc16(base, (uint16_t)step[i], 0);
        uint16_t t = ram16(TileMap + x);
        int hit = 0;
        uint16_t d = dirv[i];
        if (t == 0x55) { hit = 1; d = 0x100; }
        else if (t == 0x49 || t == 0x50) { hit = 1; if (i == 0) d = 0x100; }
        if (hit) {
            ind16_set(0x97, 0, d);
            ind16_set(0x97, 2, 1);
            ind16_set(0x97, 4, 0xFFFF);
            obj_w(0xBE, obj_r(0xBE) | 0xC000);
            fc = 1;
            store_cv();
            Ret_RTL();
            return;
        }
    }
    fc = 0;
    store_cv();
    Ret_RTL();
}

/* C0:CBCC  Exit search: when none found, mark the object and clear [$97]. */
static void ObjExitCheck(void)
{
    CallLong(0xC0CBF2);
    if (GetFlag(FC)) { Ret_RTL(); return; }
    CallLong(0xC0C628);
    obj_w(0xBE, obj_r(0xBE) | 0xC000);
    if (ind16(0x97, 0)) {
        ind16_set(0x97, 0, 0);
        ind16_set(0x97, 2, 0xFFF);
    }
    Ret_RTL();
}

/* C0:D504  [$97] = the 3-byte pointer C5:D5B6 + 3 * ((+$6A >> 8) & $F). */
static void ObjListPtr(void)
{
    uint16_t n = (ram16(0x6A) & 0x0F00) >> 8;
    uint16_t x = 0;
    if (n) {
        ram16_set(0x40, n);
        x = n * 3;
        SetFlag(FC, 0); SetFlag(FV, 0);
    }
    ram8_set(0x97, PeekLong8(0xC5D5B6 + x));
    ram8_set(0x98, PeekLong8(0xC5D5B6 + x + 1));
    ram8_set(0x99, PeekLong8(0xC5D5B6 + x + 2));
    g_cpu->x = x + 2; g_cpu->y = x;
    g_cpu->a = PeekLong8(0xC5D5B6 + x + 2);
    Ret_RTL();
}

/* C0:D4BB  Random neighbour cell ($C1CE34 table) of the object: carry clear when
 * not solid; when solid clears direction/flag bits and ends the list at [$97]. */
static void ObjRandomNeighbour(void)
{
    uint16_t x = adc16(PeekLong16(0xC1CE34 + (ram16(0x400) & 0x1E)), obj_r(0xA8), 0);
    uint16_t t = ram16(TileMap + x);
    if (!(t & 0x80)) { fc = 0; store_cv(); Ret_RTL(); return; }
    obj_w(0x6E, obj_r(0x6E) & 0xF0FF);
    obj_w(0xBE, obj_r(0xBE) & 0x3FFF);
    ind16_set(0x97, 0, 0);
    ind16_set(0x97, 2, 0x10);
    ind16_set(0x97, 4, 0xFFFF);
    fc = 1;
    store_cv();
    Ret_RTL();
}

/* C0:D441  Every 4th frame: fills the object's list at [$97] with up to one
 * random direction/time pair (ends at a random solid neighbour). */
static void ObjMakeWanderList(void)
{
    Cpu *c = g_cpu;
    if ((ram16(0x32) & 3) == 0) { Ret_RTL(); return; }
    if (obj_r(0xBE) & 0x8000) { Ret_RTL(); return; }
    CallLong(0xC0D504);
    ram16_set(0x5E, 1);
    for (;;) {
        CallLong(0xC00CAA);   /* RandomPerFrame */
        CallLong(0xC0D4BB);
        if (GetFlag(FC)) break;
        ind16_set(0x97, 0, PeekLong16(0xC1CE14 + (ram16(0x400) & 0x1E)));
        ram16_set(0x97, ram16(0x97) + 2);
        uint16_t stage = ram16(0x1A);
        SetFlag(FC, stage >= 5);
        uint32_t tab = stage == 5 ? 0xC1CE74 : 0xC1CE54;
        ind16_set(0x97, 0, PeekLong16(tab + (ram16(0x402) & 0x1E)));
        ram16_set(0x97, ram16(0x97) + 2);
        ind16_set(0x97, 0, 0xFFFF);
        ram16_set(0x5E, ram16(0x5E) - 1);
        if (!ram16(0x5E)) break;
    }
    obj_w(0xBE, obj_r(0xBE) | 0x8000);
    obj_w(0xDC, 0);
    (void)c;
    Ret_RTL();
}

/* C0:CCE6 (tail of CCCC and of the near-player checks)  Not exact, kept in the interpreter. */

/* C0:CCCC  Looks at the cell ahead (+$DA); tile $C2 there runs the CCE6 tail. */
static void ObjAheadCheck(void)
{
    CallLong(0xC0CD2C);
    uint16_t x = adc16(obj_r(0xDA), obj_r(0xA8), 0);
    SetFlag(FC, fc); SetFlag(FV, fv);
    uint16_t t = ram16(TileMap + x);
    cmp16(t, 0xC2);
    SetFlag(FC, fc);
    if (t == 0xC2) JumpLong(0xC0CCE6);
    else Ret_RTL();
}

/* C0:C88B / C8C8 / C905 / C942  Object (+$6A != base) is within $5A of player n
 * in x and y (and that player is not frozen): runs the CCE6 tail. */
static void near_player(uint16_t self_base, uint32_t player)
{
    uint16_t me = ram16(0x6A);
    SetFlag(FC, me >= self_base);
    if (me == self_base) { Ret_RTL(); return; }
    if (ram16(player) & 0x800) { Ret_RTL(); return; }
    load_cv();
    static const uint16_t off[2] = { 0x10, 0x18 };
    for (int i = 0; i < 2; i++) {
        uint16_t d = sbc16(obj_r(off[i]), ram16(player + off[i]), 1);
        if (d & 0x8000) d = (uint16_t)(~d + 1);
        cmp16(d, ram16(0x5A));
        if (fc) { store_cv(); Ret_RTL(); return; }
    }
    store_cv();
    JumpLong(0xC0CCE6);
}
static void NearPlayer1(void) { near_player(0x8000, 0x7E8000); }
static void NearPlayer2(void) { near_player(0x8100, 0x7E8100); }
static void NearPlayer3(void) { near_player(0x8200, 0x7E8200); }
static void NearPlayer4(void) { near_player(0x8300, 0x7E8300); }

/* C0:C86D  $5A = distance table[+$D2], then the four player checks. */
static void ObjNearPlayers(void)
{
    ram16_set(0x5A, PeekLong16(0xC1CEA6 + obj_r(0xD2) * 2));
    CallLong(0xC0C88B);
    CallLong(0xC0C8C8);
    CallLong(0xC0C905);
    CallLong(0xC0C942);
    Ret_RTL();
}

/* C0:C63D  Counts +$D6 up to the limit C1:CDF0[+$D2]; then C66E, reset. */
static void ObjCountdown(void)
{
    obj_w(0xD6, obj_r(0xD6) + 1);
    uint16_t lim = PeekLong16(0xC1CDF0 + (obj_r(0xD2) << 1));
    cmp16(lim, obj_r(0xD6));
    SetFlag(FC, fc);
    if (fc) { Ret_RTL(); return; }
    CallLong(0xC0C66E);
    obj_w(0x6E, obj_r(0x6E) & 0x0F00);
    obj_w(0xD6, 0);
    Ret_RTL();
}

/* C0:C843  Near-player timer: +$52 bit 1 runs ObjCountdown, else counts +$D8 to $80
 * then runs ObjNearPlayers. */
static void ObjNearTimer(void)
{
    if (obj_r(0x52) & 2) { CallLong(0xC0C63D); Ret_RTL(); return; }
    obj_w(0xD6, 0);
    uint16_t v = obj_r(0xD8);
    cmp16(v, 0x80);
    SetFlag(FC, fc);
    if (!fc) { obj_w(0xD8, v + 1); Ret_RTL(); return; }
    CallLong(0xC0C86D);
    Ret_RTL();
}

/* C0:C5DB  Counts +$EE (byte) to $40; then checks the cell ahead for a solid tile. */
static void ObjStuckTick(void)
{
    uint8_t v = ind8(0x6A, 0xEE) + 1;
    ind8_set(0x6A, 0xEE, v);
    cmp16(v, 0x40);
    SetFlag(FC, fc);
    if (!fc) {
        obj_w(0x6E, obj_r(0x6E) & 0xBFFF);
        Ret_RTL();
        return;
    }
    ind8_set(0x6A, 0xEE, 0);
    CallLong(0xC0CD2C);
    uint16_t x = adc16(obj_r(0xDA), obj_r(0xA8), 0);
    SetFlag(FC, fc); SetFlag(FV, fv);
    if (!(ram16(TileMap + x) & 0x80)) { Ret_RTL(); return; }
    if (obj_r(0x52) & 2) { Ret_RTL(); return; }
    CallLong(0xC0C628);
    Ret_RTL();
}

/* C0:C54B  Per-object tick of the chasing walkers: runs the sub-steps in order. */
static void ObjWalkerTick(void)
{
    if (!(obj_r(0) & 0x8000)) { Ret_RTL(); return; }
    if (obj_r(0) & 0x800) { Ret_RTL(); return; }
    if (obj_r(0x52) & 1) { Ret_RTL(); return; }
    if (!(obj_r(4) & 1)) { Ret_RTL(); return; }
    static const uint32_t seq[] = { 0xC106D8, 0xC0CE32, 0xC0C990, 0xC0CC97,
                                    0xC0CD53, 0xC0C843, 0xC0C5DB };
    for (unsigned i = 0; i < sizeof seq / sizeof *seq; i++) CallLong(seq[i]);
    Ret_RTL();
}

/* C0:CC97  Without direction bits ($F00 in +$6E) runs C97F; else after +$DC >= $10
 * clears the list head and runs CCCC / D441. */
static void ObjDirCheck(void)
{
    if (!(obj_r(0x6E) & 0x0F00)) { CallLong(0xC0C97F); Ret_RTL(); return; }
    uint16_t d = obj_r(0xDC);
    cmp16(d, 0x10);
    SetFlag(FC, fc);
    if (!fc) { Ret_RTL(); return; }
    CallLong(0xC0D504);
    obj_w(0xBE, obj_r(0xBE) & 0x3FFF);
    ind16_set(0x97, 0, 0xFFFF);
    CallLong(0xC0CCCC);
    CallLong(0xC0D441);
    Ret_RTL();
}

/* C0:C97F  Runs the blast-reaction C9A8 when the object's cell is in a blast. */
static void ObjBlastCheck(void)
{
    if (!ram16(BlastMap + obj_r(0xA8))) { Ret_RTL(); return; }
    JumpLong(0xC0C9A8);
}

/* C0:C990  Blast reaction: scans for the escape direction and picks the handler. */
static void ObjBlastReact(void)
{
    if (obj_r(0xBE) & 0x4000) { Ret_RTL(); return; }
    if (!ram16(BlastMap + obj_r(0xA8))) { Ret_RTL(); return; }
    JumpLong(0xC0C9A8);
}

/* C0:C9A8  See ObjBlastReact. */
static void ObjBlastReact2(void)
{
    static const uint32_t seq[] = { 0xC17EB5, 0xC17E08, 0xC17CA9, 0xC17D5B, 0xC0D504 };
    for (unsigned i = 0; i < sizeof seq / sizeof *seq; i++) CallLong(seq[i]);
    uint16_t v = ram16(0x7E5DB8) | ram16(0x7E5DBC) | ram16(0x7E5DC4) | ram16(0x7E5DC0);
    if (!(v & 0x8000)) { CallLong(0xC0CBCC); Ret_RTL(); return; }
    obj_w(0xBE, obj_r(0xBE) | 0xC000);
    obj_w(0xDC, 0);
    CallLong(0xC0CA11);
    uint16_t m = ram16(0x58);
    if (m & 8) CallLong(0xC0CB8A);
    else if (m & 4) CallLong(0xC0CB48);
    else if (m & 2) CallLong(0xC0CB06);
    else CallLong(0xC0CAC4);
    Ret_RTL();
}

/* C0:CA11  Picks the nearer of two candidates ($52 or $58 by $54 vs $56) into $58. */
static void PickNearer(void)
{
    CallLong(0xC0CA75);
    CallLong(0xC0CA26);
    uint16_t x = ram16(0x52);
    cmp16(ram16(0x54), ram16(0x56));
    SetFlag(FC, fc);
    if (fc) x = ram16(0x58);
    ram16_set(0x58, x);
    g_cpu->x = x;
    Ret_RTL();
}

/* C0:F05B  Merges the 8 pairs of cell bit maps (CellMapsA/B) at $4C = $2000 + n*$400,
 * $4A = $4C + $200. */
static void CellMapsAll(void)
{
    ram16_set(0x4E, 8);
    ram16_set(0x4C, 0x2000);
    ram16_set(0x4A, 0x2200);
    for (;;) {
        g_cpu->a = ram16(0x4A);
        CallLong(0xC0F085);
        CallLong(0xC0F14E);
        uint16_t c4 = adc16(ram16(0x4C), 0x400, 0);
        ram16_set(0x4C, c4);
        ram16_set(0x4A, adc16(c4, 0x200, 0));
        ram16_set(0x4E, ram16(0x4E) - 1);
        if (!ram16(0x4E)) break;
    }
    store_cv();
    Ret_RTL();
}

/* C0:CE32  Per-object upkeep of the walkers (unless +$BE bit 15): tile update,
 * remember the cell in +$DE, then D112, D0E7, CE59, D441. */
static void ObjWalkerUpkeep(void)
{
    if (obj_r(0xBE) & 0x8000) { Ret_RTL(); return; }
    CallLong(0xC0BEA6);
    obj_w(0xDE, obj_r(0xA8));
    static const uint32_t seq[] = { 0xC0D112, 0xC0D0E7, 0xC0CE59, 0xC0D441 };
    for (unsigned i = 0; i < sizeof seq / sizeof *seq; i++) CallLong(seq[i]);
    Ret_RTL();
}

/* C0:E076  With the bomb list empty ($7E2960 bit 15), walks the table C5:D46A:
 * clears BlastMap at the next listed cell, or restarts at its end. */
static void BlastTableStep(void)
{
    if (!(ram16(0x7E2960) & 0x8000)) { Ret_RTL(); return; }
    ram16_set(0x7E5DE6, 0);
    uint16_t x = ram16(0x7E5DDC);
    uint16_t v = PeekLong16(0xC5D46A + x);
    if (v & 0x8000) {
        ram16_set(0x7E5DDC, 0);
    } else {
        ram16_set(BlastMap + v, 0);
        ram16_set(0x7E5DDC, x + 2);
    }
    Ret_RTL();
}

/* C0:F4A1  Battle mode: records cell and graphics index of the 11x13 map window
 * (start x $20, y $30) into $7F0B10 / $7F0D10. */
static void RecordBattleCells(void)
{
    if (!(ram16(0xB9) & 0x8000)) { Ret_RTL(); return; }
    ram16_set(0x5E, 0xB); ram16_set(0x58, 0xD);
    ram16_set(0x5C, 0x30); ram16_set(0x5A, 0x20);
    ram16_set(0x50, 0);
    load_cv();
    for (;;) {
        ram16_set(dp_TileY, ram16(0x5C));
        ram16_set(dp_TileX, ram16(0x5A));
        StageTile found = Stage_TileUnder(ram16(dp_TileX), ram16(dp_TileY));
        dead_scratch_poison(DEAD_TILE_LOOKUP);
        fc = found.carry; fv = 0;
        g_cpu->a = found.tile; g_cpu->x = found.cell; SetNZ16(found.tile);   /* what C0:BFE2 leaves */
        ram16_set(0x48, found.cell);
        uint16_t o = ram16(0x50);
        ram16_set(0x7F0B10 + o, ram16(0x48));
        ram16_set(dp_TileY, ram16(0x5C));
        ram16_set(dp_TileX, ram16(0x5A));
        store_cv();
        CallLong(0xC0A515);
        ram16_set(0x7F0D10 + o, ram16(0x46));
        ram16_set(0x50, o + 2);
        load_cv();
        ram16_set(0x5A, adc16(ram16(0x5A), 0x10, 0));
        ram16_set(0x58, ram16(0x58) - 1);
        if (ram16(0x58)) continue;
        ram16_set(0x58, 0xD);
        ram16_set(0x5C, adc16(ram16(0x5C), 0x10, 0));
        ram16_set(0x5A, 0x20);
        ram16_set(0x5E, ram16(0x5E) - 1);
        if (!ram16(0x5E)) break;
    }
    store_cv();
    Ret_RTL();
}

/* Reads the 3-byte pointer at tab + x into $7F..$81 (the common head of F23B/F36F). */
static void c0b_load_ptr7f(uint32_t tab, uint16_t x)
{
    ram8_set(0x7F, PeekLong8(tab + x));
    ram8_set(0x80, PeekLong8(tab + x + 1));
    ram8_set(0x81, PeekLong8(tab + x + 2));
    g_cpu->x = x + 2;
}

/* C0:F23B  Decodes the 5 cell-run rows of the stage ([$7F] from C5:F86B, battle
 * C5:F793 by stage) into the scratch buffer; BlastCellType steps by $2000. */
static void DecodeStageRows(void)
{
    ram16_set(0x7E5BEE, 0);
    g_cpu->a = ram16(0x1A);
    CallLong(0xC01DCB);
    c0b_load_ptr7f((ram16(0xB9) & 0x8000) ? 0xC5F793 : 0xC5F86B, g_cpu->x);
    ram16_set(0x4E, 0);
    ram16_set(0x4A, 5);
    for (;;) {
        CallLong(0xC0F2A0);
        ram16_set(0x4E, ram16(0x4E) + 3);
        ram16_set(0x7E5BEE, adc16(ram16(0x7E5BEE), 0x2000, 0));
        SetFlag(FC, fc); SetFlag(FV, fv);
        ram16_set(0x4A, ram16(0x4A) - 1);
        if (!ram16(0x4A)) break;
    }
    Ret_RTL();
}

/* C0:F36F  Loads the stage's 3-byte pointer ($7F, C5:DF41 / battle C5:F9E5) and
 * copies the first 3 bytes it points to into $76..$78. */
static void LoadStageHeader(void)
{
    g_cpu->a = ram16(0x1A);
    CallLong(0xC01DCB);
    c0b_load_ptr7f((ram16(0xB9) & 0x8000) ? 0xC5F9E5 : 0xC5DF41, g_cpu->x);
    uint32_t p = dp_ptr(0x7F);
    ram8_set(0x76, PeekLong8(p));
    ram8_set(0x77, PeekLong8(p + 1));
    ram8_set(0x78, PeekLong8(p + 2));
    g_cpu->y = 3;
    Ret_RTL();
}


/* C0:DDF7 CellRestore  Cell $42: tile back from CellItems, BlastMap cleared;
 * cell $44: graphics back from TileGfxMap2. */
static void CellRestore_c0b(void)
{
    uint16_t x = ram16(0x42);
    ram16_set(TileMap + x, ram16(CellItems + x));
    ram16_set(BlastMap + x, 0);
    uint16_t y = ram16(0x44);
    uint16_t g = ram16(TileGfxMap2 + y);
    ram16_set(TileGfxMap + y, g);
    g_cpu->a = g; g_cpu->x = y;
    Ret_RTL();
}

/* C0:DD76  Block gone: cell +2 -> $42, +0 -> $44; battle mode asks DE13, else C1:2200. */
static void BlockGone(void)
{
    ram16_set(0x42, obj_r(2));
    ram16_set(0x44, obj_r(0));
    if (ram16(0xB9) & 0x8000) {
        CallLong(0xC0DE13);
        if (GetFlag(FC)) { Ret_RTL(); return; }
        CallLong(0xC0DDF7);
        obj_w(0, 0xFFFF);
    } else {
        CallLong(0xC12200);
    }
    Ret_RTL();
}

/* C0:DD9B  Finds the object of list $7E2620 whose +$38 is cell $42 and has +4 bit 14:
 * turns it into the thrown state and puts it at the cell centre. */
static void FindThrownObj(void)
{
    ram8_set(0x99, 0x7E);
    ram16_set(0x22, 0);
    for (;;) {
        uint16_t o = ram16(0x7E2620 + ram16(0x22));
        SetFlag(FC, 1);
        if (o == 0xFFFF) break;
        ram16_set(0x97, o);
        uint16_t v = ind16(0x97, 0x38), t = ram16(0x42);
        SetFlag(FC, v >= t);
        if (v == t && (ind16(0x97, 4) & 0x4000)) {
            ind16_set(0x97, 4, (ind16(0x97, 4) & 0x1FFF) | 0x20);
            ind8_set(0x97, 0xB9, 0x80);
            g_cpu->a = ind16(0x97, 0x38);
            CallLong(0xC0EE1C);
            ind16_set(0x97, 0x10, ram16(0x42));
            ind16_set(0x97, 0x18, ram16(0x44));
            break;
        }
        ram16_set(0x22, ram16(0x22) + 2);
    }
    Ret_RTL();
}

/* C0:D008 / CF7C / CFC2 / D04E  Object at $8x00 picks the first living player (in a
 * fixed order) as target +$D4, or 0. */
static void pick_target(uint16_t base, uint16_t a, uint16_t b, uint16_t c)
{
    uint16_t me = ram16(0x6A);
    SetFlag(FC, me >= base);
    if (me != base) { Ret_RTL(); return; }
    obj_w(0xD4, 0);
    uint16_t cand[3] = { a, b, c };
    for (int i = 0; i < 3; i++) {
        if (!(ram16(0x7E0000 | cand[i]) & 0x800)) { obj_w(0xD4, cand[i]); break; }
    }
    Ret_RTL();
}
static void PickTarget1(void) { pick_target(0x8000, 0x8200, 0x8100, 0x8300); }
static void PickTarget2(void) { pick_target(0x8100, 0x8300, 0x8000, 0x8200); }
static void PickTarget3(void) { pick_target(0x8200, 0x8000, 0x8300, 0x8100); }
static void PickTarget4(void) { pick_target(0x8300, 0x8100, 0x8200, 0x8000); }

/* Frame-phase gates: run seq when NmiFrames & 3 == phase and +$BE bit 15 is clear. */
static int phase_gate(uint16_t phase)
{
    uint16_t f = ram16(0x32) & 3;
    SetFlag(FC, f >= phase);
    if (f != phase) return 0;
    if (obj_r(0xBE) & 0x8000) return 0;
    return 1;
}
static void ObjSenseA(void)   /* C0:D0E7 */
{
    static const uint32_t s[] = { 0xC0D504, 0xC0D13D, 0xC0D17B, 0xC0D1B9, 0xC0D1FC, 0xC0D23A };
    if (phase_gate(2)) for (int i = 0; i < 6; i++) CallLong(s[i]);
    Ret_RTL();
}
static void ObjSenseB(void)   /* C0:D112 */
{
    static const uint32_t s[] = { 0xC0D504, 0xC0D344, 0xC0D382, 0xC0D3C0, 0xC0D403, 0xC0D2BC };
    if (phase_gate(3)) for (int i = 0; i < 6; i++) CallLong(s[i]);
    Ret_RTL();
}
static void ObjSenseC(void)   /* C0:CE59 */
{
    static const uint32_t s[] = { 0xC0D504, 0xC0D008, 0xC0CF7C, 0xC0CFC2, 0xC0D04E };
    if (phase_gate(1)) {
        for (int i = 0; i < 5; i++) CallLong(s[i]);
        ram16_set(0x5A, PeekLong16(0xC1CE94 + (obj_r(0xD2) << 1)));
        CallLong(0xC0CE91);
    }
    Ret_RTL();
}

/* The eight ray scans: from the object's cell step by `step` until the target tile
 * (count of free cells | mask goes to `out`) or a blocker ($43 / solid: $FFFF). */
static void ray_scan(uint16_t step, int limit, uint16_t target, uint16_t mask, uint32_t out)
{
    load_cv();
    ram16_set(0x5E, obj_r(0xA8));
    ram16_set(0x5C, 0);
    for (;;) {
        uint16_t s = adc16(ram16(0x5E), step, 0);
        if (limit) {
            cmp16(s, 0x2000);
            if (fc) { ram16_set(out, 0xFFFF); break; }
        }
        ram16_set(0x5E, s);
        uint16_t t = ram16(TileMap + s);
        cmp16(t, target);
        if (t == target) { ram16_set(out, ram16(0x5C) | mask); break; }
        cmp16(t, 0x43);
        if (t == 0x43 || (t & 0x80)) { ram16_set(out, 0xFFFF); break; }
        ram16_set(0x5C, ram16(0x5C) + 1);
    }
    store_cv();
    Ret_RTL();
}
static void RayD13D(void) { ray_scan(2, 0, 0x44, 0x100, 0x7E5DD4); }
static void RayD17B(void) { ray_scan(0xFFFE, 0, 0x44, 0x200, 0x7E5DD2); }
static void RayD1B9(void) { ray_scan(0xFF80, 1, 0x44, 0x800, 0x7E5DD0); }
static void RayD1FC(void) { ray_scan(0x80, 0, 0x44, 0x400, 0x7E5DCE); }
static void RayD344(void) { ray_scan(2, 0, 0xC2, 0x100, 0x7E5DD4); }
static void RayD382(void) { ray_scan(0xFFFE, 0, 0xC2, 0x200, 0x7E5DD2); }
static void RayD3C0(void) { ray_scan(0xFF80, 1, 0xC2, 0x800, 0x7E5DD0); }
static void RayD403(void) { ray_scan(0x80, 0, 0xC2, 0x400, 0x7E5DCE); }

/* C0:D23A / D2BC  From the four ray results (order $5DCE, $5DD0, $5DD2, $5DD4) takes the
 * first non-negative: [$97] = direction, [$97+2] = distance + 1; marks the object. */
static void ray_pick(int is_d2bc)
{
    static const uint32_t res[4] = { 0x7E5DCE, 0x7E5DD0, 0x7E5DD2, 0x7E5DD4 };
    static const uint16_t dir[4] = { 0x400, 0x800, 0x200, 0x100 };
    for (int i = 0; i < 4; i++) {
        uint16_t v = ram16(res[i]);
        if (v & 0x8000) continue;
        ind16_set(0x97, 0, dir[i]);
        uint16_t d = v & 0xFF;
        if (is_d2bc && d == 0) { Ret_RTL(); return; }
        ind16_set(0x97, 2, d + 1);
        obj_w(0xBE, 0x8000);
        obj_w(0xDC, 0);
        if (!is_d2bc) ind16_set(0x97, 4, 0xFFFF);
        else { g_cpu->y = 4; g_cpu->a = 0xFFFF; }
        Ret_RTL();
        return;
    }
    Ret_RTL();
}
static void RayPickD23A(void) { ray_pick(0); }
static void RayPickD2BC(void) { ray_pick(1); }

/* C0:A834  A frozen ($0FFF) object: zeroes its velocities (or takes input), copies
 * the cell/speed state back and clears the control flag. */
static void ObjThaw(void)
{
    uint16_t v = obj_r(0xC);
    cmp16(v, 0xFFF);
    SetFlag(FC, fc);
    if (v != 0xFFF) { Ret_RTL(); return; }
    if (obj_r(0x6E) & 0x0F00) {
        CallLong(0xC0C2CE);
    } else {
        static const uint16_t z[8] = { 0x14, 0x16, 0x24, 0x26, 0x1C, 0x1E, 0x2C, 0x2E };
        for (int i = 0; i < 8; i++) obj_w(z[i], 0);
    }
    obj_w(0x6A, obj_r(0x5E));
    obj_w(0x50, obj_r(0x56));
    uint16_t t = obj_r(0x52) & 0xFF7A;
    if (t & 2) t |= 4;
    obj_w(0x52, t);
    obj_w(0x0E, (obj_r(0x0E) | 0x3000) & 0x3FFF);
    if (obj_r(4) & 1) {
        obj_w(0x6E, obj_r(0x6E) & 0xF0FF);
        CallLong(0xC05F25);
        obj_w(0x6E, obj_r(0x6E) | g_cpu->a);
        obj_w(0xBE, obj_r(0xBE) & 0x7FFF);
    }
    Ret_RTL();
}

/* C0:F3C2  Copies 6 bytes from [$7F]+Y to $70..$75. */
static void CopyHeader70(void)
{
    uint32_t p = dp_ptr(0x7F);
    uint16_t y = g_cpu->y;
    for (int i = 0; i < 6; i++) ram8_set(0x70 + i, PeekLong8(p + (uint16_t)(y + i)));
    g_cpu->y = y + 5;
    Ret_RTL();
}

/* C0:F7EE  Copies [$70]+2..5 and bank $72 into $79..$7E, then continues at F708. */
static void SetupRunPtrs(void)
{
    ram8_set(0x79, ind8(0x70, 2)); ram8_set(0x7A, ind8(0x70, 3)); ram8_set(0x7B, ram8(0x72));
    ram8_set(0x7C, ind8(0x70, 4)); ram8_set(0x7D, ind8(0x70, 5)); ram8_set(0x7E, ram8(0x72));
    SetM8(0);
    g_cpu->y = 6;
    JumpLong(0xC0F708);
}

/* DMA-setup helpers: $6A/$6B source, $6D-$6F, $40/$41 length, then C0:150B (called with 8-bit A). */
static void dma150b(uint8_t a6, uint8_t b6, uint8_t d6, uint8_t e6, uint8_t f6, uint8_t l0, uint8_t l1)
{
    SetM8(1);
    ram8_set(0x6A, a6); ram8_set(0x6B, b6);
    ram8_set(0x6D, d6); ram8_set(0x6E, e6); ram8_set(0x6F, f6);
    ram8_set(0x40, l0); ram8_set(0x41, l1);
    g_cpu->a = (g_cpu->a & 0xFF00) | l1;
    CallLong(0xC0150B);
    SetM8(0);
}
static void DmaSetupF64D(void) { dma150b(0, 0x40, 0, 0xA0, 0x7F, 0x40, 0x1F); Ret_RTL(); }
static void DmaSetupF314(void) { dma150b(0, 0x50, 0, 0, 0xC9, 0, 0x10); Ret_RTL(); }
static void DmaSetupF2F5(void) { ram16_set(0x6A, 0); dma150b(0, 0, 0, 0x60, 0x7F, 0, 0x80); Ret_RTL(); }
static void DmaSetupF815(void)
{
    CallLong(0xC0F840);
    CallLong(0xC0F7EE);
    dma150b(0, 0x58, 0, 0xA0, 0x7F, 0, 8);
    Ret_RTL();
}
/* C0:F8B3  Clears VRAM $5800.., then selects the layer pointer (stage / battle) and DMAs. */
static void DmaSetupF8B3(void)
{
    CallLong(0xC0F354);
    uint16_t m = ram16(0xB9);
    uint8_t d, e;
    if (!(m & 0x8000)) { d = 0x99; e = 0x3C; }
    else if (m & 0x2000) { d = 0x19; e = 0x3E; }
    else { d = 0x59; e = 0x3D; }
    dma150b(0, 0x5C, d, e, 0xC3, 0xC0, 0);
    Ret_RTL();
}

static void seq_run(const uint32_t *s, int n) { for (int i = 0; i < n; i++) CallLong(s[i]); Ret_RTL(); }
/* C0:F601, F1E0, E303, F3E4: plain call sequences of stage setup. */
static void SetupMaps76(void) { static const uint32_t s[] = { 0xC0F672, 0xC0F6E5, 0xC0F64D }; seq_run(s, 3); }
static void SetupCellBitmaps(void) { static const uint32_t s[] = { 0xC0F23B, 0xC0F05B, 0xC0F1F5, 0xC0F2F5, 0xC0F314 }; seq_run(s, 5); }
static void BlastClearAll(void) { static const uint32_t s[] = { 0xC0E3D3, 0xC0E3E7, 0xC0E394, 0xC0E355, 0xC0E318 }; seq_run(s, 5); }
static void StageSetupAll(void)
{
    static const uint32_t s[] = { 0xC0F36F, 0xC0F3C2, 0xC0F8B3, 0xC0F815, 0xC0F601, 0xC0F5D3,
                                  0xC0F5AF, 0xC0F50D, 0xC0F5AF, 0xC01CEA, 0xC0F428, 0xC0F4A1 };
    seq_run(s, 12);
}

/* C0:E3D3  Clears BlastMap at the cell in [$82]+$A. */
static void BlastClearCellA(void)
{
    Cpu *c = g_cpu;
    uint16_t x = ind16(0x82, 0xA);
    ram16_set(BlastMap + x, 0);
    c->x = x; c->a = 0; c->y = 0xA;
    SetNZ16(0);
    Ret_RTL();
}

/* C0:F5D3  Scroll defaults: $7E5EFD/$5F03, and the battle origin. */
static void ScrollDefaults(void)
{
    Cpu *c = g_cpu;
    ram16_set(0x7E5EFD, 0x3FE);
    ram16_set(0x7E5F03, 0);
    uint16_t m = ram16(0xB9);
    c->a = m; SetNZ16(m);
    if (m & 0x8000) {
        ram16_set(StageOriginY, 0x17); ram16_set(0x7E5EF9, 0x17);
        ram16_set(StageOriginX, 8);    ram16_set(0x7E5EFF, 8);
        c->a = 8; SetNZ16(8);
        Ret_RTL();
        return;
    }
    CallLong(0xC13978);
    Ret_RTL();
}

/* C0:F50D  Battle mode: for each cell of the field with tile type 2, with probability 1/2
 * restore it (CellRestore) until the count at C5:EA4D[stage] is used up. */
static void BattleCellRestoreRandom(void)
{
    if (!(ram16(0xB9) & 0x8000)) { Ret_RTL(); return; }
    ram16_set(0x7E5BEE, 0);
    ram16_set(0x7E5BF0, 0);
    uint16_t n = PeekLong16(0xC5EA4D + ram16(0x1A) * 2);
    SetFlag(FC, ram16(0x1A) >> 15);
    if (!n) { Ret_RTL(); return; }
    ram16_set(0x7E5BF2, n);
    for (;;) {
        ram16_set(dp_TileX, ram16(0x7E5BEE));
        ram16_set(dp_TileY, ram16(0x7E5BF0));
        load_cv();
        StageTile found = Stage_TileUnder(ram16(dp_TileX), ram16(dp_TileY));
        dead_scratch_poison(DEAD_TILE_LOOKUP);
        fc = found.carry; fv = 0;
        g_cpu->a = found.tile; g_cpu->x = found.cell; SetNZ16(found.tile);   /* what C0:BFE2 leaves */
        uint16_t t = found.tile;
        store_cv();
        ram16_set(0x7E5BFC, found.cell);
        int pick = 0;
        if ((t & 0x3F) == 2) {
            ram16_set(dp_TileX, ram16(0x7E5BEE));
            ram16_set(dp_TileY, ram16(0x7E5BF0));
            CallLong(0xC0A515);
            ram16_set(0x7E5BFA, ram16(0x46));
            CallLong(0xC00CAA);
            pick = ram16(0x400) >= 0x80;
        }
        if (pick) {
            ram16_set(0x42, ram16(0x7E5BFC));
            ram16_set(0x44, ram16(0x7E5BFA));
            CallLong(0xC0DDF7);
            uint16_t r = ram16(0x7E5BF2) - 1;
            if (!r) { Ret_RTL(); return; }
            ram16_set(0x7E5BF2, r);
            continue;
        }
        load_cv();
        uint16_t b = adc16(ram16(0x7E5BEE), 0x10, 0) & 0xF0;
        ram16_set(0x7E5BEE, b);
        if (!b) {
            uint16_t c = adc16(ram16(0x7E5BF0), 0x10, 0) & 0xF0;
            ram16_set(0x7E5BF0, c);
        }
        store_cv();
    }
}


/* C0:CA26  Vertical candidates ($7E5DC0..C6): $52 = 4/8 (the direction), $54 = its length. */
static void PickVertical(void)
{
    ram16_set(0x52, 0);
    ram16_set(0x54, 0xFFFF);
    uint16_t a4 = ram16(0x7E5DC4), a0 = ram16(0x7E5DC0);
    if (a4 & 0x8000) {
        if (a0 & 0x8000) {
            uint16_t x = 4, v = ram16(0x7E5DC6);
            ram16_set(0x54, v);
            cmp16(v, ram16(0x7E5DC2));
            SetFlag(FC, fc);
            if (!fc) { x = 8; ram16_set(0x54, ram16(0x7E5DC2)); }
            ram16_set(0x52, x);
        } else {
            ram16_set(0x52, 4);
            ram16_set(0x54, ram16(0x7E5DC6));
        }
    } else if (a0 & 0x8000) {
        ram16_set(0x52, 8);
        ram16_set(0x54, ram16(0x7E5DC2));
    }
    Ret_RTL();
}

/* C0:CA75  Horizontal candidates ($7E5DB8..BE): $58 = 1/2, $56 = its length. */
static void PickHorizontal(void)
{
    ram16_set(0x58, 0);
    ram16_set(0x56, 0xFFFF);
    uint16_t a8 = ram16(0x7E5DB8), ac = ram16(0x7E5DBC);
    if (a8 & 0x8000) {
        if (ac & 0x8000) {
            uint16_t x = 1, v = ram16(0x7E5DBA);
            ram16_set(0x56, v);
            cmp16(v, ram16(0x7E5DBE));
            SetFlag(FC, fc);
            if (!fc) { x = 2; ram16_set(0x56, ram16(0x7E5DBE)); }
            ram16_set(0x58, x);
        } else {
            ram16_set(0x58, 1);
            ram16_set(0x56, ram16(0x7E5DBA));
        }
    } else if (ac & 0x8000) {
        ram16_set(0x58, 2);
        ram16_set(0x56, ram16(0x7E5DBE));
    }
    Ret_RTL();
}

/* C0:CAC4 / CB06 / CB48 / CB8A  Writes the chosen escape move into the list at [$97]:
 * direction, length, then a turn word (when the side flags in `src` have bit 1) and 1. */
static void escape_move(uint16_t dir, uint32_t len, uint16_t xdef, uint16_t xalt, uint32_t src)
{
    ind16_set(0x97, 0, dir);
    ind16_set(0x97, 2, ram16(len));
    uint16_t f = ram16(src);
    if (!(f & 2)) {
        ind16_set(0x97, 4, 0xFFFF);
    } else {
        ind16_set(0x97, 4, (f & 1) ? xalt : xdef);
        ind16_set(0x97, 6, 1);
        ind16_set(0x97, 8, 0xFFFF);
    }
    Ret_RTL();
}
static void EscapeMoveCAC4(void) { escape_move(0x100, 0x7E5DBA, 0x800, 0x400, 0x7E5DB8); }
static void EscapeMoveCB06(void) { escape_move(0x200, 0x7E5DBE, 0x800, 0x400, 0x7E5DBC); }
static void EscapeMoveCB48(void) { escape_move(0x400, 0x7E5DC6, 0x200, 0x100, 0x7E5DC4); }
static void EscapeMoveCB8A(void) { escape_move(0x800, 0x7E5DC2, 0x200, 0x100, 0x7E5DC0); }

/* C0:E651  $70 = pointer 7E:(0x80|+7).. : low 0, high [+6]|$80, bank $7E. */
static void ObjPtr70(void)
{
    ram8_set(0x70, 0);
    ram8_set(0x72, 0x7E);
    ram8_set(0x71, ind8(0x6A, 6) | 0x80);
    SetM8(0);
    Ret_RTL();
}

static void e432_core(void)
{
    uint8_t b = ind8(0x70, 0xF8);
    if (b) { b--; ind8_set(0x70, 0xF8, b); }
    uint8_t m = ind8(0x70, 0xF5), r;
    cmp8(m, 3);
    if (m == 3) r = 0;
    else {
        cmp8(m, 6);
        if (m == 6) {
            fc = 1;
            r = b ? 0 : 1;
        } else {
            uint8_t e1 = ind8(0x70, 0xE1), f8 = ind8(0x70, 0xF8);
            uint16_t d = (uint16_t)e1 - f8;
            r = (uint8_t)d;
            fc = e1 >= f8;
            fv = ((e1 ^ f8) & (e1 ^ r) & 0x80) != 0;
            SetFlag(FV, fv);
        }
    }
    SetFlag(FC, fc);
    ind8_set(0x70, 0xF1, r);
    g_cpu->a = (g_cpu->a & 0xFF00) | r;
}

/* C0:E432  Countdown byte +$F8 of the object at [$70] and the result byte +$F1. */
static void ObjCountByte(void) { e432_core(); Ret_RTL(); }
/* C0:E42E  E651 then E432. */
static void ObjPtr70Count(void) { ram8_set(0x70, 0); ram8_set(0x72, 0x7E); ram8_set(0x71, ind8(0x6A, 6) | 0x80); e432_core(); Ret_RTL(); }

/* C0:D843  Battle: when the timer shows 0:3x with 5E06/5E08 == 3, sets flag $7E5D0E bit 0;
 * with it set runs the arena shrink (D5BB) until bit 1. */
static void ArenaShrinkGate(void)
{
    uint16_t m = ram16(0xB9);
    if (!(m & 0x8000) || (m & 0x4000)) { Ret_RTL(); return; }
    uint16_t v = ram16(0x7E5D0E);
    if (v & 1) {
        if (v & 2) { Ret_RTL(); return; }
        CallLong(0xC0D5BB);
        Ret_RTL();
        return;
    }
    uint16_t c = ram16(0x7E5C54);
    SetFlag(FC, c >= 4);
    if (c == 4) { Ret_RTL(); return; }
    if (ram16(0x7E5E04)) { Ret_RTL(); return; }
    uint16_t t = ram16(0x7E5E06);
    SetFlag(FC, t >= 3);
    if (t != 3) { Ret_RTL(); return; }
    t = ram16(0x7E5E08);
    SetFlag(FC, t >= 3);
    if (t != 3) { Ret_RTL(); return; }
    ram16_set(0x7E5D0E, ram16(0x7E5D0E) | 1);
    Ret_RTL();
}

/* C0:D5BB  Arena shrink step (every 3rd call): takes the next cell of the script
 * C5:E1C9 / the cell list C5:E25A, turns it into a solid block ($C1) and plays a sound. */
static void ArenaShrinkStep(void)
{
    CallLong(0xC0D52B);
    uint16_t t = ram16(0x7E5D10);
    if (t && --t) { ram16_set(0x7E5D10, t); Ret_RTL(); return; }
    ram16_set(0x7E5D10, 3);
    uint16_t v = ram16(0x7E5D0E);
    if (!(v & 4)) {
        ram16_set(0x7E5D0E, v | 4);
        for (;;) {
            uint16_t x = ram16(0x7E5D12);
            ram16_set(0x7E5D12, x + 1);
            uint16_t b = PeekLong8(0xC5E1C9 + x);
            ram16_set(0x40, b);
            SetFlag(FC, b >= 0xFF);
            if (b == 0xFF) goto done_script;
            SetFlag(FC, b >= 0xFE);
            if (b == 0xFE) {
                if (ram16(0x1C68) == 0) goto done_script;
                continue;
            }
            SetFlag(FC, (b >> 7) & 1);
            ram16_set(0x7E5D16, ram16(0x7F0B10 + b * 2));
            ram16_set(0x7E5D18, ram16(0x7F0D10 + b * 2));
            break;
        }
    }
    {
        uint16_t n = ram16(0x7E5D14);
        SetFlag(FC, n >> 15);
        uint16_t a = PeekLong16(0xC5E25A + n * 2);
        if (a & 0x8000) {
            ram16_set(0x7E5D14, 0);
            ram16_set(0x7E5D0E, ram16(0x7E5D0E) & 0xFFFB);
            Ret_RTL();
            return;
        }
        ram16_set(0x42, a);
        CallLong(0xC0D7F3);
        CallLong(0xC0D7CC);
        uint16_t cell = ram16(0x7E5D16);
        uint16_t tile = ram16(TileMap + cell);
        SetFlag(FC, tile >= 0x4C);
        if (tile != 0x4C) {
            ram16_set(TileMap + cell, 0xC1);
            ram16_set(CellItems + cell, 0xC1);
            ram16_set(BlastMap + cell, 0);
            uint16_t g = ram16(0x7E5D18);
            ram16_set(TileGfxMap + g, ram16(0x42));
            ram16_set(TileGfxMap2 + g, ram16(0x42));
            CallLong(0xC0D6A8);
            if (ram16(0x7E5D14) == 0) {
                ram16_set(0x40, 0x72);
                ram16_set(0x42, 0);
                CallLong(0xC3A4B5);
            }
            CallLong(0xC10761);
        }
        ram16_set(0x7E5D14, ram16(0x7E5D14) + 1);
        Ret_RTL();
        return;
    }
done_script:
    ram16_set(0x7E5D0E, ram16(0x7E5D0E) | 2);
    Ret_RTL();
}


/* C0:AF76  Stops the object: ObjStopX then ObjStopY. */
static void ObjStopAll(void)
{
    CallLong(0xC0AF7F);
    CallLong(0xC0AF97);
    Ret_RTL();
}

/* C0:B951 / B968  (see SnapX / SnapY above) as routines. */
static void SnapXHook(void) { SnapX(); g_cpu->a = ram16(0x7E5C2C); g_cpu->y = 0x10; Ret_RTL(); }
static void SnapYHook(void) { SnapY(); g_cpu->a = ram16(0x7E5C30); g_cpu->y = 0x18; Ret_RTL(); }
/* C0:B94D / B964  Stop (x / y) then snap. */
static void StopSnapX(void) { CallLong(0xC0AF7F); SnapX(); g_cpu->a = ram16(0x7E5C2C); g_cpu->y = 0x10; Ret_RTL(); }
static void StopSnapY(void) { CallLong(0xC0AF97); SnapY(); g_cpu->a = ram16(0x7E5C30); g_cpu->y = 0x18; Ret_RTL(); }

/* C0:DE13  Battle: takes the next queued graphics word of $7E3C48 for the block at +0:
 * carry set when the block was replaced (tile $44, object freed). */
static void BlockReplaceQueue(void)
{
    uint16_t x = obj_r(0);
    if ((ram16(TileGfxMap + x) & 0x100) == 0x100) { SetFlag(FC, 0); Ret_RTL(); return; }
    uint16_t q = 0;
    for (;;) {
        uint16_t v = ram16(0x7E3C48 + q);
        if (v == 0xFFFF) { SetFlag(FC, 0); Ret_RTL(); return; }
        if (v == 0) { q += 2; continue; }
        ram16_set(0x7E3C48 + q, 0);
        if (v & 0x8000) { SetFlag(FC, 0); Ret_RTL(); return; }
        ram16_set(TileGfxMap + obj_r(0), v);
        ram16_set(TileMap + obj_r(2), 0x44);
        obj_w(0, 0xFFFF);
        SetFlag(FC, 1);
        Ret_RTL();
        return;
    }
}

/* C0:F02A  A = palette set: writes the PPU registers listed in C5:FC8D from the 16-byte
 * block C5:FC97 + A * 16. */
static void PpuRegsFromTable(void)
{
    Cpu *c = g_cpu;
    uint16_t a = c->a;
    ram16_set(0x10, a);
    uint16_t sh = (uint16_t)(a << 4);
    uint8_t x = (uint8_t)sh;
    uint8_t y = 0;
    ram8_set(0x73, 0x8D); ram8_set(0x74, 0xFC); ram8_set(0x75, 0xC5);
    for (;; y++) {
        uint8_t b = PeekLong8(0xC5FC8D + y);
        if (b == 0xFF) break;
        ram8_set(0x40, b);
        uint8_t v = PeekLong8(0xC5FC97 + x);
        WriteLong8(((uint32_t)c->db << 16) | (uint16_t)(0x2100 + b), v);
        x++;
    }
    c->p = (c->p & ~(FN | FZ | FC)) | FZ | FC;
    c->x = x; c->y = y; c->a = (sh & 0xFF00) | 0xFF;
    Ret_RTL();
}

/* C0:A6FD  Object upkeep: timer-up objects ($7E5C56 clear) with +$7E high byte 4 reset to
 * the start position; else with +$60 bit 15 run the C1 hooks; continues at A675. */
static void ObjTimerUpkeep(void)
{
    if (ram16(0x7E5C56)) { Ret_RTL(); return; }
    uint16_t a = obj_r(0x7E) & 0xFF00;
    if (a) {
        cmp16(a, 0x400);
        SetFlag(FC, fc);
        if (a != 0x400) { Ret_RTL(); return; }
        obj_w(0, 0);
        obj_w(0x10, 0x1FF);
        obj_w(0x18, 0xF0);
        JumpLong(0xC0A675);
        return;
    }
    if (!(ram16(0xB9) & 0x8000) && (obj_r(0x60) & 0x8000)) {
        CallLong(0xC129E0);
        CallLong(0xC12A3F);
    }
    JumpLong(0xC0A675);
}

/* C0:CE91  Chasing walker: with a target ($D4 bit 15) in $88, compares the x then the y
 * distance with $5A; within range queues a move toward it in the list [$97]. */
static void ObjChaseTarget(void)
{
    uint16_t t = obj_r(0xD4);
    if (!(t & 0x8000)) { Ret_RTL(); return; }
    load_cv();
    ram16_set(0x88, t);
    ram8_set(0x8A, 0x7E);
    uint16_t x = 0x200;
    ram16_set(0x52, 0xFFFE);
    uint16_t d = sbc16(obj_r(0x10), ind16(0x88, 0x10), 1);
    if (d & 0x8000) { d = (uint16_t)(~d + 1); x = 0x100; ram16_set(0x52, 2); }
    cmp16(d, ram16(0x5A));
    if (!fc) {
        x = 0x800;
        ram16_set(0x52, 0xFF80);
        d = sbc16(obj_r(0x18), ind16(0x88, 0x18), 1);
        if (d & 0x8000) { d = (uint16_t)(~d + 1); x = 0x400; ram16_set(0x52, 0x80); }
        cmp16(d, ram16(0x5A));
        if (!fc) { store_cv(); Ret_RTL(); return; }
    }
    ram16_set(0x50, x);
    ind16_set(0x97, 0, x);
    ind16_set(0x97, 2, 4);
    ind16_set(0x97, 4, 0xFFFF);
    obj_w(0xBE, 0x8000);
    g_cpu->a = 0x8000; g_cpu->x = x; g_cpu->y = 0xBE;
    store_cv();
    Ret_RTL();
}

/* C0:CDF1  Looks at the cell ahead (+$DA): tile 1 / $43 / in a blast makes the walker turn
 * away (NearCellCentre); carry clear when the cell is free. */
static void ObjAheadTurn(void)
{
    CallLong(0xC0CD2C);
    uint16_t x = adc16(obj_r(0xDA), obj_r(0xA8), 0);
    SetFlag(FC, fc); SetFlag(FV, fv);
    uint16_t t = ram16(TileMap + x);
    cmp16(t, 1);
    int hit = (t == 1);
    if (!hit) {
        cmp16(t, 0x43);
        hit = (t == 0x43);
    }
    if (!hit) {
        if (!ram16(BlastMap + x)) { SetFlag(FC, 0); Ret_RTL(); return; }
    }
    ram16_set(0x52, 4);
    g_cpu->a = 4; g_cpu->x = x; g_cpu->y = 0xA8;
    SetFlag(FC, fc);
    CallLong(0xC19BFB);
    if (GetFlag(FC)) {
        uint16_t v = obj_r(0x6E) & 0xF0FF;
        obj_w(0x6E, v);
        ind16_set(0x94, 2, v);
    }
    Ret_RTL();
}

/* C0:CD53  Walker route follower: steps the 4-byte records at [$94] (from the list
 * pointer of D504): direction word | count; at the end clears the flags. */
static void ObjFollowRoute(void)
{
    CallLong(0xC0D504);
    ram16_set(0x94, ram16(0x97));
    ram8_set(0x96, ram8(0x99));
    for (;;) {
        uint16_t v = ind16(0x94, 0);
        if (v & 0x8000) {
            obj_w(0xBE, obj_r(0xBE) & 0x3FFF);
            ind16_set(0x97, 0, 0xFFFF);
            Ret_RTL();
            return;
        }
        if (ind16(0x94, 2)) break;
        uint16_t n = adc16(ram16(0x94), 4, 0);
        SetFlag(FC, fc); SetFlag(FV, fv);
        ram16_set(0x94, n);
    }
    uint16_t v = ind16(0x94, 0);
    obj_w(0x6E, (obj_r(0x6E) & 0xF0FF) | v);
    obj_w(0xDC, obj_r(0xDC) + 1);
    if (!(obj_r(0xBE) & 0x4000)) CallLong(0xC0CDF1);
    uint16_t cur = obj_r(0xA8);
    cmp16(cur, obj_r(0xDE));
    SetFlag(FC, fc);
    if (cur == obj_r(0xDE)) { Ret_RTL(); return; }
    uint16_t idx = (ind8(0x6A, 0xF0) & 7) * 2;
    uint16_t val = PeekLong16(0xC5D900 + idx);
    ram16_set(0x52, val);
    SetFlag(FC, 0);
    g_cpu->a = val; g_cpu->x = idx; g_cpu->y = 0xF0;
    CallLong(0xC19BFB);
    if (!GetFlag(FC)) { Ret_RTL(); return; }
    obj_w(0xDE, obj_r(0xA8));
    obj_w(0xDC, 0);
    uint16_t w = ind16(0x94, 2);
    if (w) ind16_set(0x94, 2, w - 1);
    Ret_RTL();
}


/* C0:ACD4  Stage 1 only: from the wish bits ($7E5BFC) picks a direction (2/4/8/$10), checks
 * the cell (AC4B / AC8D) and spawns a template object ($C2:016D) moving that way. */
static void ObjSpawnByWish(void)
{
    Cpu *c = g_cpu;
    uint16_t stage = ram16(0x1A);
    SetFlag(FC, stage >= 1);
    if (stage != 1) { Ret_RTL(); return; }
    CallLong(0xC0A8D3);   /* ObjWish */
    uint16_t v = ram16(0x7E5BFC);
    SetFlag(FC, v >> 15);
    uint16_t w = (uint16_t)(v << 1);
    w = (uint16_t)(w << 8 | w >> 8);
    ram16_set(0x7E5CA8, w);
    uint16_t s52, s50;
    cmp16(w, 2);
    if (w == 2) { s52 = s50 = 2; }
    else {
        cmp16(w, 4);
        if (w == 4) { s52 = s50 = 0xFFFE; }
        else {
            cmp16(w, 8);
            if (w == 8) { s52 = 0x80; s50 = 0x40; }
            else {
                cmp16(w, 0x10);
                if (w == 0x10) { s52 = 0xFF80; s50 = 0xFFC0; }
                else { SetFlag(FC, fc); Ret_RTL(); return; }
            }
        }
    }
    SetFlag(FC, fc);
    ram16_set(0x52, s52); ram16_set(0x50, s50);
    CallLong(0xC0AC4B);
    if (!GetFlag(FC)) { Ret_RTL(); return; }
    CallLong(0xC0AC8D);
    if (!GetFlag(FC)) { Ret_RTL(); return; }
    uint16_t cell = adc16(obj_r(0xA8), ram16(0x52), 0);
    ram16_set(0x7E5C0E, cell);
    uint16_t row = adc16(obj_r(0xAA), ram16(0x50), 0);
    ram16_set(0x50, row);
    SetFlag(FC, fc); SetFlag(FV, fv);
    ram8_set(0x70, 0x6D); ram8_set(0x71, 1); ram8_set(0x72, 0xC2);
    CallLong(0xC02F1B);
    if (GetFlag(FC)) { Ret_RTL(); return; }
    CallLong(0xC02196);
    CallLong(0xC02F0A);
    ind16_set(0x73, 0x46, ram16(0x52));
    ind16_set(0x73, 0xA8, ram16(0x7E5C0E));
    ind16_set(0x73, 0xAA, ram16(0x50));
    c->a = ram16(0x7E5C0E);
    CallLong(0xC0EE1C);   /* CellCentreXY */
    ind16_set(0x73, 0x10, ram16(0x42));
    ind16_set(0x73, 0x18, ram16(0x44) & ram16(0x7E5D3C));
    static const uint16_t z[8] = { 0x14, 0x16, 0x24, 0x26, 0x1C, 0x1E, 0x2C, 0x2E };
    for (int i = 0; i < 8; i++) ind16_set(0x73, z[i], 0);
    uint16_t wd = ram16(0x7E5CA8);
    ind16_set(0x73, 0x5E, wd);
    ind16_set(0x73, 0, ind16(0x73, 0) | PeekLong16(0xC5FAE7 + wd));
    ind16_set(0x73, 0, ind16(0x73, 0) | (obj_r(0) & 0xF));
    SetFlag(FC, wd >= 6);
    if (wd >= 6) ind16_set(0x73, 0x1C, 2);
    else ind16_set(0x73, 0x14, 2);
    ind16_set(0x73, 0x6A, 0x16);
    ind16_set(0x73, 8, 0);
    ram16_set(0x42, ind16(0x73, 0xA8));
    ram16_set(0x44, ind16(0x73, 0xAA));
    CallLong(0xC0DDF7);
    Ret_RTL();
}

/* C0:AFAF  The object stops and, when it carries a block (+$FF), throws it one cell in its
 * direction: finds the target (B1F8 / B155), starts the block object and the blast reset. */
static void ObjDropBlock(void)
{
    Cpu *c = g_cpu;
    CallLong(0xC0AF76);
    if (!ind8(0x6A, 0xFF)) { SetFlag(FC, 0); Ret_RTL(); return; }
    ram16_set(0x50, obj_r(0xA8));
    uint16_t w = (obj_r(0x6E) >> 8) & 0xF;
    w = (uint16_t)(w << 1);
    SetFlag(FC, 0);
    uint16_t s52;
    cmp16(w, 2);
    if (w == 2) s52 = 2;
    else {
        cmp16(w, 4);
        if (w == 4) s52 = 0xFFFE;
        else {
            cmp16(w, 8);
            if (w == 8) s52 = 0x80;
            else {
                cmp16(w, 0x10);
                if (w == 0x10) s52 = 0xFF80;
                else { SetFlag(FC, 0); Ret_RTL(); return; }
            }
        }
    }
    ram16_set(0x52, s52);
    CallLong(0xC0B1F8);
    if (!GetFlag(FC)) { SetFlag(FC, 0); Ret_RTL(); return; }
    CallLong(0xC0B155);
    if (!GetFlag(FC)) { SetFlag(FC, 0); Ret_RTL(); return; }
    ind16_set(0x82, 0, ind16(0x82, 0) | 0x1000);
    ram16_set(0x7E5C0E, ind16(0x82, 0xA));
    CallLong(0xC0E303);
    ram8_set(0x70, 0x51); ram8_set(0x71, 1); ram8_set(0x72, 0xC2);
    CallLong(0xC02F1B);
    if (GetFlag(FC)) { SetFlag(FC, 0); Ret_RTL(); return; }
    CallLong(0xC02196);
    CallLong(0xC02F0A);
    ind16_set(0x73, 0x46, ram16(0x52));
    ind16_set(0x73, 0xA8, ind16(0x82, 0xA));
    c->a = ram16(0x7E5C0E);
    CallLong(0xC0EE1C);
    ind16_set(0x73, 0x10, ram16(0x42));
    ind16_set(0x73, 0x18, ram16(0x44) & ram16(0x7E5D3C));
    ind16_set(0x73, 0x40, ram16(0x82));
    ind16_set(0x73, 6, ind8(0x82, 6) & 0xF);
    ind16_set(0x73, 0x52, 0x20);
    ind16_set(0x73, 0xC0, 0x8000);
    static const uint16_t z[9] = { 0x14, 0x16, 0x24, 0x26, 0x1C, 0x1E, 0x2C, 0x2E, 2 };
    for (int i = 0; i < 9; i++) ind16_set(0x73, z[i], 0);
    uint16_t wd = ((obj_r(0x6E) >> 8) & 0xF) << 1;
    ind16_set(0x73, 0x5E, wd);
    ind16_set(0x73, 0, ind16(0x73, 0) | PeekLong16(0xC5FAE7 + wd));
    ind16_set(0x73, 0, ind16(0x73, 0) | (obj_r(0) & 0xF));
    if (wd >= 6) ind16_set(0x73, 0x1C, 2);
    else ind16_set(0x73, 0x14, 2);
    uint16_t k = ind16(0x82, 0) & 0x1F;
    ind8_set(0x73, 0x42, (uint8_t)k);
    ind16_set(0x73, 0x6A, PeekLong16(0xC5FC29 + k * 2));
    ind16_set(0x73, 8, 0);
    ram16_set(0x42, ind16(0x82, 0xA));
    ram16_set(0x44, ind16(0x82, 2));
    CallLong(0xC0DDF7);
    ram16_set(0x40, 0x44);
    ram16_set(0x42, 0);
    CallLong(0xC3A4B5);
    SetFlag(FC, 1);
    Ret_RTL();
}


/* ===== runtime of the lifted routines (see the L_C0xxxx functions below): one helper per
 * 65816 instruction, widths given as 8 or 16, flags exactly as the CPU sets them ===== */
static inline uint16_t L_a(int w) { return w == 8 ? (g_cpu->a & 0xFF) : g_cpu->a; }
static inline uint16_t L_x(int w) { return w == 8 ? (g_cpu->x & 0xFF) : g_cpu->x; }
static inline uint16_t L_y(int w) { return w == 8 ? (g_cpu->y & 0xFF) : g_cpu->y; }
static inline void L_nz(int w, uint16_t v) { if (w == 8) SetNZ8((uint8_t)v); else SetNZ16(v); }
static inline void L_acc(int w, uint16_t v)
{
    if (w == 8) g_cpu->a = (g_cpu->a & 0xFF00) | (v & 0xFF); else g_cpu->a = v;
}
static inline void L_lda(int w, uint16_t v) { L_acc(w, v); L_nz(w, w == 8 ? (v & 0xFF) : v); }
static inline void L_ldx(int w, uint16_t v) { g_cpu->x = w == 8 ? (v & 0xFF) : v; L_nz(w, g_cpu->x); }
static inline void L_ldy(int w, uint16_t v) { g_cpu->y = w == 8 ? (v & 0xFF) : v; L_nz(w, g_cpu->y); }
static inline void L_setx(int w, uint16_t v) { g_cpu->x = w == 8 ? (v & 0xFF) : v; }
static inline void L_sety(int w, uint16_t v) { g_cpu->y = w == 8 ? (v & 0xFF) : v; }
static inline uint16_t L_in(int w, uint16_t v) { uint16_t r = (uint16_t)(v + 1); if (w == 8) r &= 0xFF; L_nz(w, r); return r; }
static inline uint16_t L_de(int w, uint16_t v) { uint16_t r = (uint16_t)(v - 1); if (w == 8) r &= 0xFF; L_nz(w, r); return r; }
#define L_inc L_in
#define L_dec L_de
static inline void L_and(int w, uint16_t v) { uint16_t r = L_a(w) & v; L_acc(w, r); L_nz(w, r); }
static inline void L_ora(int w, uint16_t v) { uint16_t r = L_a(w) | v; L_acc(w, r); L_nz(w, r); }
static inline void L_eor(int w, uint16_t v) { uint16_t r = L_a(w) ^ v; L_acc(w, r); L_nz(w, r); }
static inline void L_adc(int w, uint16_t v)
{
    uint32_t a = L_a(w), mask = w == 8 ? 0xFF : 0xFFFF, sign = w == 8 ? 0x80 : 0x8000;
    uint32_t s = a + (v & mask) + (g_cpu->p & FC ? 1 : 0);
    uint32_t r = s & mask;
    SetFlag(FC, s > mask);
    SetFlag(FV, (~(a ^ v) & (a ^ r)) & sign);
    L_acc(w, r); L_nz(w, r);
}
static inline void L_sbc(int w, uint16_t v) { L_adc(w, (uint16_t)~v); }
static inline void L_cmp(int w, uint16_t r, uint16_t v)
{
    uint16_t mask = w == 8 ? 0xFF : 0xFFFF;
    r &= mask; v &= mask;
    SetFlag(FC, r >= v);
    L_nz(w, (uint16_t)(r - v) & mask);
}
static inline void L_bit_imm(int w, uint16_t v) { SetFlag(FZ, !(L_a(w) & v)); }
static inline void L_bit(int w, uint16_t v)
{
    uint16_t sign = w == 8 ? 0x80 : 0x8000;
    SetFlag(FZ, !(L_a(w) & v)); SetFlag(FN, v & sign); SetFlag(FV, v & (sign >> 1));
}
static inline uint16_t L_asl(int w, uint16_t v)
{
    uint16_t sign = w == 8 ? 0x80 : 0x8000, mask = w == 8 ? 0xFF : 0xFFFF;
    SetFlag(FC, v & sign); uint16_t r = (v << 1) & mask; L_nz(w, r); return r;
}
static inline uint16_t L_lsr(int w, uint16_t v) { SetFlag(FC, v & 1); uint16_t r = (v & (w == 8 ? 0xFF : 0xFFFF)) >> 1; L_nz(w, r); return r; }
static inline uint16_t L_rol(int w, uint16_t v)
{
    uint16_t sign = w == 8 ? 0x80 : 0x8000, mask = w == 8 ? 0xFF : 0xFFFF;
    int cin = g_cpu->p & FC ? 1 : 0;
    SetFlag(FC, v & sign); uint16_t r = ((v << 1) | cin) & mask; L_nz(w, r); return r;
}
static inline uint16_t L_ror(int w, uint16_t v)
{
    uint16_t sign = w == 8 ? 0x80 : 0x8000;
    int cin = g_cpu->p & FC ? 1 : 0;
    SetFlag(FC, v & 1); uint16_t r = ((v & (w == 8 ? 0xFF : 0xFFFF)) >> 1) | (cin ? sign : 0); L_nz(w, r); return r;
}
static inline uint16_t L_tsb(int w, uint16_t v) { SetFlag(FZ, !(L_a(w) & v)); return v | L_a(w); }
static inline uint16_t L_trb(int w, uint16_t v) { SetFlag(FZ, !(L_a(w) & v)); return v & ~L_a(w); }
static inline void L_rep(uint8_t m) { g_cpu->p &= ~m; }
static inline void L_sep(uint8_t m)
{
    g_cpu->p |= m;
    if (m & FX) { g_cpu->x &= 0xFF; g_cpu->y &= 0xFF; }
}
static inline void L_tax(int wm, int wx) { (void)wm; g_cpu->x = wx == 8 ? (g_cpu->a & 0xFF) : g_cpu->a; L_nz(wx, g_cpu->x); }
static inline void L_tay(int wm, int wx) { (void)wm; g_cpu->y = wx == 8 ? (g_cpu->a & 0xFF) : g_cpu->a; L_nz(wx, g_cpu->y); }
static inline void L_txa(int wm, int wx) { L_acc(wm, wm == 8 ? (g_cpu->x & 0xFF) : g_cpu->x); (void)wx; L_nz(wm, L_a(wm)); }
static inline void L_tya(int wm, int wx) { L_acc(wm, wm == 8 ? (g_cpu->y & 0xFF) : g_cpu->y); (void)wx; L_nz(wm, L_a(wm)); }
static inline void L_txy(int wx) { g_cpu->y = g_cpu->x; L_nz(wx, g_cpu->y); }
static inline void L_tyx(int wx) { g_cpu->x = g_cpu->y; L_nz(wx, g_cpu->x); }
static inline void L_xba(void)
{
    g_cpu->a = (uint16_t)(g_cpu->a << 8 | g_cpu->a >> 8);
    SetNZ8((uint8_t)g_cpu->a);
}
static inline void L_push(int w, uint16_t v) { if (w == 16) Push8(v >> 8); Push8((uint8_t)v); }
static inline uint16_t L_pull(int w) { uint16_t v = Pull8(); if (w == 16) v |= (uint16_t)Pull8() << 8; return v; }
static inline void L_pla(int w) { uint16_t v = L_pull(w); L_acc(w, v); L_nz(w, v); }
static inline void L_plx(int w) { uint16_t v = L_pull(w); g_cpu->x = v; L_nz(w, v); }
static inline void L_ply(int w) { uint16_t v = L_pull(w); g_cpu->y = v; L_nz(w, v); }

/* ===== round 4: routines lifted from the ROM bytes by a script (instruction by instruction, registers and flags as the CPU leaves them) ===== */
static void L_C0AE98(void)
{
    Cpu *c = g_cpu;
    (void)c;
    /* C0AE98 rtl */
    Ret_RTL(); return;
}

static void L_C0CA26(void)
{
    Cpu *c = g_cpu;
    (void)c;
    /* C0CA26 stz */
    ram16_set(0x0052, 0);
    /* C0CA28 lda */
    L_lda(16, 0xFFFF);
    /* C0CA2B sta */
    ram16_set(0x0054, L_a(16));
    /* C0CA2D lda */
    L_lda(16, ram16(0x7E5DC4));
    /* C0CA31 bpl */
    if (!(c->p & FN)) goto LCA63;
    /* C0CA33 lda */
    L_lda(16, ram16(0x7E5DC0));
    /* C0CA37 bpl */
    if (!(c->p & FN)) goto LCA56;
    /* C0CA39 ldx */
    L_ldx(16, 0x4);
    /* C0CA3C lda */
    L_lda(16, ram16(0x7E5DC6));
    /* C0CA40 sta */
    ram16_set(0x0054, L_a(16));
    /* C0CA42 cmp */
    L_cmp(16, L_a(16), ram16(0x7E5DC2));
    /* C0CA46 bcs */
    if ((c->p & FC)) goto LCA51;
    /* C0CA48 ldx */
    L_ldx(16, 0x8);
    /* C0CA4B lda */
    L_lda(16, ram16(0x7E5DC2));
    /* C0CA4F sta */
    ram16_set(0x0054, L_a(16));
LCA51:;
    /* C0CA51 txa */
    L_txa(16, 16);
    /* C0CA52 sta */
    ram16_set(0x0052, L_a(16));
    /* C0CA54 bra */
    goto LCA74;
LCA56:;
    /* C0CA56 lda */
    L_lda(16, 0x4);
    /* C0CA59 sta */
    ram16_set(0x0052, L_a(16));
    /* C0CA5B lda */
    L_lda(16, ram16(0x7E5DC6));
    /* C0CA5F sta */
    ram16_set(0x0054, L_a(16));
    /* C0CA61 bra */
    goto LCA74;
LCA63:;
    /* C0CA63 lda */
    L_lda(16, ram16(0x7E5DC0));
    /* C0CA67 bpl */
    if (!(c->p & FN)) goto LCA74;
    /* C0CA69 lda */
    L_lda(16, 0x8);
    /* C0CA6C sta */
    ram16_set(0x0052, L_a(16));
    /* C0CA6E lda */
    L_lda(16, ram16(0x7E5DC2));
    /* C0CA72 sta */
    ram16_set(0x0054, L_a(16));
LCA74:;
    /* C0CA74 rtl */
    Ret_RTL(); return;
}

static void L_C0CA75(void)
{
    Cpu *c = g_cpu;
    (void)c;
    /* C0CA75 stz */
    ram16_set(0x0058, 0);
    /* C0CA77 lda */
    L_lda(16, 0xFFFF);
    /* C0CA7A sta */
    ram16_set(0x0056, L_a(16));
    /* C0CA7C lda */
    L_lda(16, ram16(0x7E5DB8));
    /* C0CA80 bpl */
    if (!(c->p & FN)) goto LCAB2;
    /* C0CA82 lda */
    L_lda(16, ram16(0x7E5DBC));
    /* C0CA86 bpl */
    if (!(c->p & FN)) goto LCAA5;
    /* C0CA88 ldx */
    L_ldx(16, 0x1);
    /* C0CA8B lda */
    L_lda(16, ram16(0x7E5DBA));
    /* C0CA8F sta */
    ram16_set(0x0056, L_a(16));
    /* C0CA91 cmp */
    L_cmp(16, L_a(16), ram16(0x7E5DBE));
    /* C0CA95 bcs */
    if ((c->p & FC)) goto LCAA0;
    /* C0CA97 ldx */
    L_ldx(16, 0x2);
    /* C0CA9A lda */
    L_lda(16, ram16(0x7E5DBE));
    /* C0CA9E sta */
    ram16_set(0x0056, L_a(16));
LCAA0:;
    /* C0CAA0 txa */
    L_txa(16, 16);
    /* C0CAA1 sta */
    ram16_set(0x0058, L_a(16));
    /* C0CAA3 bra */
    goto LCAC3;
LCAA5:;
    /* C0CAA5 lda */
    L_lda(16, 0x1);
    /* C0CAA8 sta */
    ram16_set(0x0058, L_a(16));
    /* C0CAAA lda */
    L_lda(16, ram16(0x7E5DBA));
    /* C0CAAE sta */
    ram16_set(0x0056, L_a(16));
    /* C0CAB0 bra */
    goto LCAC3;
LCAB2:;
    /* C0CAB2 lda */
    L_lda(16, ram16(0x7E5DBC));
    /* C0CAB6 bpl */
    if (!(c->p & FN)) goto LCAC3;
    /* C0CAB8 lda */
    L_lda(16, 0x2);
    /* C0CABB sta */
    ram16_set(0x0058, L_a(16));
    /* C0CABD lda */
    L_lda(16, ram16(0x7E5DBE));
    /* C0CAC1 sta */
    ram16_set(0x0056, L_a(16));
LCAC3:;
    /* C0CAC3 rtl */
    Ret_RTL(); return;
}

static void L_C0CE91(void)
{
    Cpu *c = g_cpu;
    (void)c;
    /* C0CE91 ldy */
    L_ldy(16, 0xD4);
    /* C0CE94 lda */
    L_lda(16, ReadLong16((dp_ptr(0x6A) + c->y)));
    /* C0CE96 bmi */
    if ((c->p & FN)) goto LCE99;
    /* C0CE98 rtl */
    Ret_RTL(); return;
LCE99:;
    /* C0CE99 sta */
    ram16_set(0x0088, L_a(16));
    /* C0CE9B sep */
    L_sep(0x20);
    /* C0CE9D lda */
    L_lda(8, 0x7E);
    /* C0CE9F sta */
    ram8_set(0x008A, L_a(8));
    /* C0CEA1 rep */
    L_rep(0x20);
    /* C0CEA3 ldx */
    L_ldx(16, 0x200);
    /* C0CEA6 lda */
    L_lda(16, 0xFFFE);
    /* C0CEA9 sta */
    ram16_set(0x0052, L_a(16));
    /* C0CEAB ldy */
    L_ldy(16, 0x10);
    /* C0CEAE lda */
    L_lda(16, ReadLong16((dp_ptr(0x6A) + c->y)));
    /* C0CEB0 sec */
    c->p |= FC;
    /* C0CEB1 sbc */
    L_sbc(16, ReadLong16((dp_ptr(0x88) + c->y)));
    /* C0CEB3 bpl */
    if (!(c->p & FN)) goto LCEC1;
    /* C0CEB5 eor */
    L_eor(16, 0xFFFF);
    /* C0CEB8 inc */
    L_acc(16, L_inc(16, L_a(16)));
    /* C0CEB9 ldx */
    L_ldx(16, 0x100);
    /* C0CEBC lda */
    L_lda(16, 0x2);
    /* C0CEBF sta */
    ram16_set(0x0052, L_a(16));
LCEC1:;
    /* C0CEC1 cmp */
    L_cmp(16, L_a(16), ram16(0x005A));
    /* C0CEC3 bcc */
    if (!(c->p & FC)) goto LCEE5;
LCEC5:;
    /* C0CEC5 txa */
    L_txa(16, 16);
    /* C0CEC6 stx */
    ram16_set(0x0050, L_x(16));
    /* C0CEC8 lda */
    L_lda(16, ram16(0x0050));
    /* C0CECA sta */
    WriteLong16(dp_ptr(0x97), L_a(16));
    /* C0CECC ldy */
    L_ldy(16, 0x2);
    /* C0CECF lda */
    L_lda(16, 0x4);
    /* C0CED2 sta */
    WriteLong16((dp_ptr(0x97) + c->y), L_a(16));
    /* C0CED4 ldy */
    L_ldy(16, 0x4);
    /* C0CED7 lda */
    L_lda(16, 0xFFFF);
    /* C0CEDA sta */
    WriteLong16((dp_ptr(0x97) + c->y), L_a(16));
    /* C0CEDC ldy */
    L_ldy(16, 0xBE);
    /* C0CEDF lda */
    L_lda(16, 0x8000);
    /* C0CEE2 sta */
    WriteLong16((dp_ptr(0x6A) + c->y), L_a(16));
    /* C0CEE4 rtl */
    Ret_RTL(); return;
LCEE5:;
    /* C0CEE5 ldx */
    L_ldx(16, 0x800);
    /* C0CEE8 lda */
    L_lda(16, 0xFF80);
    /* C0CEEB sta */
    ram16_set(0x0052, L_a(16));
    /* C0CEED ldy */
    L_ldy(16, 0x18);
    /* C0CEF0 lda */
    L_lda(16, ReadLong16((dp_ptr(0x6A) + c->y)));
    /* C0CEF2 sec */
    c->p |= FC;
    /* C0CEF3 sbc */
    L_sbc(16, ReadLong16((dp_ptr(0x88) + c->y)));
    /* C0CEF5 bpl */
    if (!(c->p & FN)) goto LCF03;
    /* C0CEF7 eor */
    L_eor(16, 0xFFFF);
    /* C0CEFA inc */
    L_acc(16, L_inc(16, L_a(16)));
    /* C0CEFB ldx */
    L_ldx(16, 0x400);
    /* C0CEFE lda */
    L_lda(16, 0x80);
    /* C0CF01 sta */
    ram16_set(0x0052, L_a(16));
LCF03:;
    /* C0CF03 cmp */
    L_cmp(16, L_a(16), ram16(0x005A));
    /* C0CF05 bcs */
    if ((c->p & FC)) goto LCEC5;
    /* C0CF07 rtl */
    Ret_RTL(); return;
}

static void L_C0CF7C(void)
{
    Cpu *c = g_cpu;
    (void)c;
    /* C0CF7C lda */
    L_lda(16, ram16(0x006A));
    /* C0CF7E cmp */
    L_cmp(16, L_a(16), 0x8100);
    /* C0CF81 beq */
    if ((c->p & FZ)) goto LCF84;
    /* C0CF83 rtl */
    Ret_RTL(); return;
LCF84:;
    /* C0CF84 ldy */
    L_ldy(16, 0xD4);
    /* C0CF87 lda */
    L_lda(16, 0x0);
    /* C0CF8A sta */
    WriteLong16((dp_ptr(0x6A) + c->y), L_a(16));
    /* C0CF8C lda */
    L_lda(16, ram16(0x7E8300));
    /* C0CF90 bit */
    L_bit_imm(16, 0x800);
    /* C0CF93 bne */
    if (!(c->p & FZ)) goto LCF9E;
    /* C0CF95 ldy */
    L_ldy(16, 0xD4);
    /* C0CF98 lda */
    L_lda(16, 0x8300);
    /* C0CF9B sta */
    WriteLong16((dp_ptr(0x6A) + c->y), L_a(16));
    /* C0CF9D rtl */
    Ret_RTL(); return;
LCF9E:;
    /* C0CF9E lda */
    L_lda(16, ram16(0x7E8000));
    /* C0CFA2 bit */
    L_bit_imm(16, 0x800);
    /* C0CFA5 bne */
    if (!(c->p & FZ)) goto LCFB0;
    /* C0CFA7 ldy */
    L_ldy(16, 0xD4);
    /* C0CFAA lda */
    L_lda(16, 0x8000);
    /* C0CFAD sta */
    WriteLong16((dp_ptr(0x6A) + c->y), L_a(16));
    /* C0CFAF rtl */
    Ret_RTL(); return;
LCFB0:;
    /* C0CFB0 lda */
    L_lda(16, ram16(0x7E8200));
    /* C0CFB4 bit */
    L_bit_imm(16, 0x800);
    /* C0CFB7 bne */
    if (!(c->p & FZ)) goto LCFC1;
    /* C0CFB9 ldy */
    L_ldy(16, 0xD4);
    /* C0CFBC lda */
    L_lda(16, 0x8200);
    /* C0CFBF sta */
    WriteLong16((dp_ptr(0x6A) + c->y), L_a(16));
LCFC1:;
    /* C0CFC1 rtl */
    Ret_RTL(); return;
}

static void L_C0CFC2(void)
{
    Cpu *c = g_cpu;
    (void)c;
    /* C0CFC2 lda */
    L_lda(16, ram16(0x006A));
    /* C0CFC4 cmp */
    L_cmp(16, L_a(16), 0x8200);
    /* C0CFC7 beq */
    if ((c->p & FZ)) goto LCFCA;
    /* C0CFC9 rtl */
    Ret_RTL(); return;
LCFCA:;
    /* C0CFCA ldy */
    L_ldy(16, 0xD4);
    /* C0CFCD lda */
    L_lda(16, 0x0);
    /* C0CFD0 sta */
    WriteLong16((dp_ptr(0x6A) + c->y), L_a(16));
    /* C0CFD2 lda */
    L_lda(16, ram16(0x7E8000));
    /* C0CFD6 bit */
    L_bit_imm(16, 0x800);
    /* C0CFD9 bne */
    if (!(c->p & FZ)) goto LCFE4;
    /* C0CFDB ldy */
    L_ldy(16, 0xD4);
    /* C0CFDE lda */
    L_lda(16, 0x8000);
    /* C0CFE1 sta */
    WriteLong16((dp_ptr(0x6A) + c->y), L_a(16));
    /* C0CFE3 rtl */
    Ret_RTL(); return;
LCFE4:;
    /* C0CFE4 lda */
    L_lda(16, ram16(0x7E8300));
    /* C0CFE8 bit */
    L_bit_imm(16, 0x800);
    /* C0CFEB bne */
    if (!(c->p & FZ)) goto LCFF6;
    /* C0CFED ldy */
    L_ldy(16, 0xD4);
    /* C0CFF0 lda */
    L_lda(16, 0x8300);
    /* C0CFF3 sta */
    WriteLong16((dp_ptr(0x6A) + c->y), L_a(16));
    /* C0CFF5 rtl */
    Ret_RTL(); return;
LCFF6:;
    /* C0CFF6 lda */
    L_lda(16, ram16(0x7E8100));
    /* C0CFFA bit */
    L_bit_imm(16, 0x800);
    /* C0CFFD bne */
    if (!(c->p & FZ)) goto LD007;
    /* C0CFFF ldy */
    L_ldy(16, 0xD4);
    /* C0D002 lda */
    L_lda(16, 0x8100);
    /* C0D005 sta */
    WriteLong16((dp_ptr(0x6A) + c->y), L_a(16));
LD007:;
    /* C0D007 rtl */
    Ret_RTL(); return;
}

static void L_C0D008(void)
{
    Cpu *c = g_cpu;
    (void)c;
    /* C0D008 lda */
    L_lda(16, ram16(0x006A));
    /* C0D00A cmp */
    L_cmp(16, L_a(16), 0x8000);
    /* C0D00D beq */
    if ((c->p & FZ)) goto LD010;
    /* C0D00F rtl */
    Ret_RTL(); return;
LD010:;
    /* C0D010 ldy */
    L_ldy(16, 0xD4);
    /* C0D013 lda */
    L_lda(16, 0x0);
    /* C0D016 sta */
    WriteLong16((dp_ptr(0x6A) + c->y), L_a(16));
    /* C0D018 lda */
    L_lda(16, ram16(0x7E8200));
    /* C0D01C bit */
    L_bit_imm(16, 0x800);
    /* C0D01F bne */
    if (!(c->p & FZ)) goto LD02A;
    /* C0D021 ldy */
    L_ldy(16, 0xD4);
    /* C0D024 lda */
    L_lda(16, 0x8200);
    /* C0D027 sta */
    WriteLong16((dp_ptr(0x6A) + c->y), L_a(16));
    /* C0D029 rtl */
    Ret_RTL(); return;
LD02A:;
    /* C0D02A lda */
    L_lda(16, ram16(0x7E8100));
    /* C0D02E bit */
    L_bit_imm(16, 0x800);
    /* C0D031 bne */
    if (!(c->p & FZ)) goto LD03C;
    /* C0D033 ldy */
    L_ldy(16, 0xD4);
    /* C0D036 lda */
    L_lda(16, 0x8100);
    /* C0D039 sta */
    WriteLong16((dp_ptr(0x6A) + c->y), L_a(16));
    /* C0D03B rtl */
    Ret_RTL(); return;
LD03C:;
    /* C0D03C lda */
    L_lda(16, ram16(0x7E8300));
    /* C0D040 bit */
    L_bit_imm(16, 0x800);
    /* C0D043 bne */
    if (!(c->p & FZ)) goto LD04D;
    /* C0D045 ldy */
    L_ldy(16, 0xD4);
    /* C0D048 lda */
    L_lda(16, 0x8300);
    /* C0D04B sta */
    WriteLong16((dp_ptr(0x6A) + c->y), L_a(16));
LD04D:;
    /* C0D04D rtl */
    Ret_RTL(); return;
}

static void L_C0D04E(void)
{
    Cpu *c = g_cpu;
    (void)c;
    /* C0D04E lda */
    L_lda(16, ram16(0x006A));
    /* C0D050 cmp */
    L_cmp(16, L_a(16), 0x8300);
    /* C0D053 beq */
    if ((c->p & FZ)) goto LD056;
    /* C0D055 rtl */
    Ret_RTL(); return;
LD056:;
    /* C0D056 ldy */
    L_ldy(16, 0xD4);
    /* C0D059 lda */
    L_lda(16, 0x0);
    /* C0D05C sta */
    WriteLong16((dp_ptr(0x6A) + c->y), L_a(16));
    /* C0D05E lda */
    L_lda(16, ram16(0x7E8100));
    /* C0D062 bit */
    L_bit_imm(16, 0x800);
    /* C0D065 bne */
    if (!(c->p & FZ)) goto LD070;
    /* C0D067 ldy */
    L_ldy(16, 0xD4);
    /* C0D06A lda */
    L_lda(16, 0x8100);
    /* C0D06D sta */
    WriteLong16((dp_ptr(0x6A) + c->y), L_a(16));
    /* C0D06F rtl */
    Ret_RTL(); return;
LD070:;
    /* C0D070 lda */
    L_lda(16, ram16(0x7E8200));
    /* C0D074 bit */
    L_bit_imm(16, 0x800);
    /* C0D077 bne */
    if (!(c->p & FZ)) goto LD082;
    /* C0D079 ldy */
    L_ldy(16, 0xD4);
    /* C0D07C lda */
    L_lda(16, 0x8200);
    /* C0D07F sta */
    WriteLong16((dp_ptr(0x6A) + c->y), L_a(16));
    /* C0D081 rtl */
    Ret_RTL(); return;
LD082:;
    /* C0D082 lda */
    L_lda(16, ram16(0x7E8000));
    /* C0D086 bit */
    L_bit_imm(16, 0x800);
    /* C0D089 bne */
    if (!(c->p & FZ)) goto LD093;
    /* C0D08B ldy */
    L_ldy(16, 0xD4);
    /* C0D08E lda */
    L_lda(16, 0x8000);
    /* C0D091 sta */
    WriteLong16((dp_ptr(0x6A) + c->y), L_a(16));
LD093:;
    /* C0D093 rtl */
    Ret_RTL(); return;
}

static void L_C0D52B(void)
{
    Cpu *c = g_cpu;
    (void)c;
    /* C0D52B lda */
    L_lda(16, ram16(0x001A));
    /* C0D52D cmp */
    L_cmp(16, L_a(16), 0x2);
    /* C0D530 beq */
    if ((c->p & FZ)) goto LD533;
LD532:;
    /* C0D532 rtl */
    Ret_RTL(); return;
LD533:;
    /* C0D533 lda */
    L_lda(16, ram16(0x7E5E3C));
    /* C0D537 bmi */
    if ((c->p & FN)) goto LD532;
    /* C0D539 ora */
    L_ora(16, 0x8000);
    /* C0D53C sta */
    ram16_set(0x7E5E3C, L_a(16));
    /* C0D540 lda */
    L_lda(16, 0x8);
    /* C0D543 sta */
    ram16_set(0x005C, L_a(16));
    /* C0D545 stz */
    ram16_set(0x005A, 0);
LD547:;
    /* C0D547 ldx */
    L_ldx(16, 0x0);
    /* C0D54A lda */
    L_lda(16, 0x10);
    /* C0D54D sta */
    ram16_set(0x005E, L_a(16));
LD54F:;
    /* C0D54F lda */
    L_lda(16, ram16((0x7E3D88 + c->x)));
    /* C0D553 bmi */
    if ((c->p & FN)) goto LD560;
    /* C0D555 txa */
    L_txa(16, 16);
    /* C0D556 clc */
    c->p &= ~FC;
    /* C0D557 adc */
    L_adc(16, 0x10);
    /* C0D55A tax */
    L_tax(16, 16);
    /* C0D55B dec */
    { uint16_t t = L_dec(16, ram16(0x005E)); ram16_set(0x005E, t); }
    /* C0D55D bne */
    if (!(c->p & FZ)) goto LD54F;
    /* C0D55F rtl */
    Ret_RTL(); return;
LD560:;
    /* C0D560 stx */
    ram16_set(0x005E, L_x(16));
    /* C0D562 ldx */
    L_ldx(16, ram16(0x005A));
    /* C0D564 lda */
    L_lda(16, ReadLong16((0xC5E286 + c->x)));
    /* C0D568 sta */
    ram16_set(0x0058, L_a(16));
    /* C0D56A lda */
    L_lda(16, ReadLong16((0xC5E296 + c->x)));
    /* C0D56E sta */
    ram16_set(0x0056, L_a(16));
    /* C0D570 ldx */
    L_ldx(16, ram16(0x005E));
    /* C0D572 lda */
    L_lda(16, 0x0);
    /* C0D575 sta */
    ram16_set((0x7E3D88 + c->x), L_a(16));
    /* C0D579 inx */
    L_setx(16, L_in(16, L_x(16)));
    /* C0D57A inx */
    L_setx(16, L_in(16, L_x(16)));
    /* C0D57B lda */
    L_lda(16, ram16(0x0056));
    /* C0D57D sta */
    ram16_set((0x7E3D88 + c->x), L_a(16));
    /* C0D581 inx */
    L_setx(16, L_in(16, L_x(16)));
    /* C0D582 inx */
    L_setx(16, L_in(16, L_x(16)));
    /* C0D583 lda */
    L_lda(16, ram16(0x0058));
    /* C0D585 sta */
    ram16_set((0x7E3D88 + c->x), L_a(16));
    /* C0D589 inx */
    L_setx(16, L_in(16, L_x(16)));
    /* C0D58A inx */
    L_setx(16, L_in(16, L_x(16)));
    /* C0D58B lda */
    L_lda(16, 0x0);
    /* C0D58E sta */
    ram16_set((0x7E3D88 + c->x), L_a(16));
    /* C0D592 inx */
    L_setx(16, L_in(16, L_x(16)));
    /* C0D593 inx */
    L_setx(16, L_in(16, L_x(16)));
    /* C0D594 sta */
    ram16_set((0x7E3D88 + c->x), L_a(16));
    /* C0D598 inx */
    L_setx(16, L_in(16, L_x(16)));
    /* C0D599 inx */
    L_setx(16, L_in(16, L_x(16)));
    /* C0D59A sep */
    L_sep(0x20);
    /* C0D59C lda */
    L_lda(8, 0x64);
    /* C0D59E sta */
    ram8_set((0x7E3D88 + c->x), L_a(8));
    /* C0D5A2 inx */
    L_setx(16, L_in(16, L_x(16)));
    /* C0D5A3 lda */
    L_lda(8, 0xE2);
    /* C0D5A5 sta */
    ram8_set((0x7E3D88 + c->x), L_a(8));
    /* C0D5A9 inx */
    L_setx(16, L_in(16, L_x(16)));
    /* C0D5AA lda */
    L_lda(8, 0xC5);
    /* C0D5AC sta */
    ram8_set((0x7E3D88 + c->x), L_a(8));
    /* C0D5B0 rep */
    L_rep(0x20);
    /* C0D5B2 inc */
    { uint16_t t = L_inc(16, ram16(0x005A)); ram16_set(0x005A, t); }
    /* C0D5B4 inc */
    { uint16_t t = L_inc(16, ram16(0x005A)); ram16_set(0x005A, t); }
    /* C0D5B6 dec */
    { uint16_t t = L_dec(16, ram16(0x005C)); ram16_set(0x005C, t); }
    /* C0D5B8 bne */
    if (!(c->p & FZ)) goto LD547;
    /* C0D5BA rtl */
    Ret_RTL(); return;
}

static void L_C0D6A8(void)
{
    Cpu *c = g_cpu;
    (void)c;
    /* C0D6A8 lda */
    L_lda(16, ram16(0x7E5D16));
    /* C0D6AC cmp */
    L_cmp(16, L_a(16), 0x204);
    /* C0D6AF bne */
    if (!(c->p & FZ)) goto LD6B6;
    /* C0D6B1 jsl */
    CallLong(0xC0D6FC);
    /* C0D6B5 rtl */
    Ret_RTL(); return;
LD6B6:;
    /* C0D6B6 cmp */
    L_cmp(16, L_a(16), 0x21C);
    /* C0D6B9 bne */
    if (!(c->p & FZ)) goto LD6C0;
    /* C0D6BB jsl */
    CallLong(0xC0D716);
    /* C0D6BF rtl */
    Ret_RTL(); return;
LD6C0:;
    /* C0D6C0 cmp */
    L_cmp(16, L_a(16), 0x71C);
    /* C0D6C3 bne */
    if (!(c->p & FZ)) goto LD6CA;
    /* C0D6C5 jsl */
    CallLong(0xC0D730);
    /* C0D6C9 rtl */
    Ret_RTL(); return;
LD6CA:;
    /* C0D6CA cmp */
    L_cmp(16, L_a(16), 0x704);
    /* C0D6CD bne */
    if (!(c->p & FZ)) goto LD6D4;
    /* C0D6CF jsl */
    CallLong(0xC0D74A);
    /* C0D6D3 rtl */
    Ret_RTL(); return;
LD6D4:;
    /* C0D6D4 cmp */
    L_cmp(16, L_a(16), 0x286);
    /* C0D6D7 bne */
    if (!(c->p & FZ)) goto LD6DE;
    /* C0D6D9 jsl */
    CallLong(0xC0D764);
    /* C0D6DD rtl */
    Ret_RTL(); return;
LD6DE:;
    /* C0D6DE cmp */
    L_cmp(16, L_a(16), 0x29A);
    /* C0D6E1 bne */
    if (!(c->p & FZ)) goto LD6E8;
    /* C0D6E3 jsl */
    CallLong(0xC0D77E);
    /* C0D6E7 rtl */
    Ret_RTL(); return;
LD6E8:;
    /* C0D6E8 cmp */
    L_cmp(16, L_a(16), 0x69A);
    /* C0D6EB bne */
    if (!(c->p & FZ)) goto LD6F2;
    /* C0D6ED jsl */
    CallLong(0xC0D798);
    /* C0D6F1 rtl */
    Ret_RTL(); return;
LD6F2:;
    /* C0D6F2 cmp */
    L_cmp(16, L_a(16), 0x1E06);
    /* C0D6F5 bne */
    if (!(c->p & FZ)) goto LD6FB;
    /* C0D6F7 jsl */
    CallLong(0xC0D7B2);
LD6FB:;
    /* C0D6FB rtl */
    Ret_RTL(); return;
}

static void L_C0D6FC(void)
{
    Cpu *c = g_cpu;
    (void)c;
    /* C0D6FC sta */
    ram16_set(0x0050, L_a(16));
    /* C0D6FE ldy */
    L_ldy(16, 0xD);
    /* C0D701 lda */
    L_lda(16, 0xFFFF);
LD704:;
    /* C0D704 ldx */
    L_ldx(16, ram16(0x0050));
    /* C0D706 sta */
    ram16_set((0x7F8000 + c->x), L_a(16));
    /* C0D70A lda */
    L_lda(16, ram16(0x0050));
    /* C0D70C clc */
    c->p &= ~FC;
    /* C0D70D adc */
    L_adc(16, 0x2);
    /* C0D710 sta */
    ram16_set(0x0050, L_a(16));
    /* C0D712 dey */
    L_sety(16, L_de(16, L_y(16)));
    /* C0D713 bne */
    if (!(c->p & FZ)) goto LD704;
    /* C0D715 rtl */
    Ret_RTL(); return;
}

static void L_C0D716(void)
{
    Cpu *c = g_cpu;
    (void)c;
    /* C0D716 sta */
    ram16_set(0x0050, L_a(16));
    /* C0D718 ldy */
    L_ldy(16, 0xB);
    /* C0D71B lda */
    L_lda(16, 0xFFFF);
LD71E:;
    /* C0D71E ldx */
    L_ldx(16, ram16(0x0050));
    /* C0D720 sta */
    ram16_set((0x7F8000 + c->x), L_a(16));
    /* C0D724 lda */
    L_lda(16, ram16(0x0050));
    /* C0D726 clc */
    c->p &= ~FC;
    /* C0D727 adc */
    L_adc(16, 0x80);
    /* C0D72A sta */
    ram16_set(0x0050, L_a(16));
    /* C0D72C dey */
    L_sety(16, L_de(16, L_y(16)));
    /* C0D72D bne */
    if (!(c->p & FZ)) goto LD71E;
    /* C0D72F rtl */
    Ret_RTL(); return;
}

static void L_C0D730(void)
{
    Cpu *c = g_cpu;
    (void)c;
    /* C0D730 sta */
    ram16_set(0x0050, L_a(16));
    /* C0D732 ldy */
    L_ldy(16, 0xD);
    /* C0D735 lda */
    L_lda(16, 0xFFFF);
LD738:;
    /* C0D738 ldx */
    L_ldx(16, ram16(0x0050));
    /* C0D73A sta */
    ram16_set((0x7F8000 + c->x), L_a(16));
    /* C0D73E lda */
    L_lda(16, ram16(0x0050));
    /* C0D740 clc */
    c->p &= ~FC;
    /* C0D741 adc */
    L_adc(16, 0xFFFE);
    /* C0D744 sta */
    ram16_set(0x0050, L_a(16));
    /* C0D746 dey */
    L_sety(16, L_de(16, L_y(16)));
    /* C0D747 bne */
    if (!(c->p & FZ)) goto LD738;
    /* C0D749 rtl */
    Ret_RTL(); return;
}

static void L_C0D74A(void)
{
    Cpu *c = g_cpu;
    (void)c;
    /* C0D74A sta */
    ram16_set(0x0050, L_a(16));
    /* C0D74C ldy */
    L_ldy(16, 0xA);
    /* C0D74F lda */
    L_lda(16, 0xFFFF);
LD752:;
    /* C0D752 ldx */
    L_ldx(16, ram16(0x0050));
    /* C0D754 sta */
    ram16_set((0x7F8000 + c->x), L_a(16));
    /* C0D758 lda */
    L_lda(16, ram16(0x0050));
    /* C0D75A clc */
    c->p &= ~FC;
    /* C0D75B adc */
    L_adc(16, 0xFF80);
    /* C0D75E sta */
    ram16_set(0x0050, L_a(16));
    /* C0D760 dey */
    L_sety(16, L_de(16, L_y(16)));
    /* C0D761 bne */
    if (!(c->p & FZ)) goto LD752;
    /* C0D763 rtl */
    Ret_RTL(); return;
}

static void L_C0D764(void)
{
    Cpu *c = g_cpu;
    (void)c;
    /* C0D764 sta */
    ram16_set(0x0050, L_a(16));
    /* C0D766 ldy */
    L_ldy(16, 0xB);
    /* C0D769 lda */
    L_lda(16, 0xFFFF);
LD76C:;
    /* C0D76C ldx */
    L_ldx(16, ram16(0x0050));
    /* C0D76E sta */
    ram16_set((0x7F8000 + c->x), L_a(16));
    /* C0D772 lda */
    L_lda(16, ram16(0x0050));
    /* C0D774 clc */
    c->p &= ~FC;
    /* C0D775 adc */
    L_adc(16, 0x2);
    /* C0D778 sta */
    ram16_set(0x0050, L_a(16));
    /* C0D77A dey */
    L_sety(16, L_de(16, L_y(16)));
    /* C0D77B bne */
    if (!(c->p & FZ)) goto LD76C;
    /* C0D77D rtl */
    Ret_RTL(); return;
}

static void L_C0D77E(void)
{
    Cpu *c = g_cpu;
    (void)c;
    /* C0D77E sta */
    ram16_set(0x0050, L_a(16));
    /* C0D780 ldy */
    L_ldy(16, 0x9);
    /* C0D783 lda */
    L_lda(16, 0xFFFF);
LD786:;
    /* C0D786 ldx */
    L_ldx(16, ram16(0x0050));
    /* C0D788 sta */
    ram16_set((0x7F8000 + c->x), L_a(16));
    /* C0D78C lda */
    L_lda(16, ram16(0x0050));
    /* C0D78E clc */
    c->p &= ~FC;
    /* C0D78F adc */
    L_adc(16, 0x80);
    /* C0D792 sta */
    ram16_set(0x0050, L_a(16));
    /* C0D794 dey */
    L_sety(16, L_de(16, L_y(16)));
    /* C0D795 bne */
    if (!(c->p & FZ)) goto LD786;
    /* C0D797 rtl */
    Ret_RTL(); return;
}

static void L_C0D798(void)
{
    Cpu *c = g_cpu;
    (void)c;
    /* C0D798 sta */
    ram16_set(0x0050, L_a(16));
    /* C0D79A ldy */
    L_ldy(16, 0xB);
    /* C0D79D lda */
    L_lda(16, 0xFFFF);
LD7A0:;
    /* C0D7A0 ldx */
    L_ldx(16, ram16(0x0050));
    /* C0D7A2 sta */
    ram16_set((0x7F8000 + c->x), L_a(16));
    /* C0D7A6 lda */
    L_lda(16, ram16(0x0050));
    /* C0D7A8 clc */
    c->p &= ~FC;
    /* C0D7A9 adc */
    L_adc(16, 0xFFFE);
    /* C0D7AC sta */
    ram16_set(0x0050, L_a(16));
    /* C0D7AE dey */
    L_sety(16, L_de(16, L_y(16)));
    /* C0D7AF bne */
    if (!(c->p & FZ)) goto LD7A0;
    /* C0D7B1 rtl */
    Ret_RTL(); return;
}

static void L_C0D7CC(void)
{
    Cpu *c = g_cpu;
    (void)c;
    /* C0D7CC lda */
    L_lda(16, ram16(0x7E5D16));
    /* C0D7D0 tax */
    L_tax(16, 16);
    /* C0D7D1 lda */
    L_lda(16, ram16((0x7FC000 + c->x)));
    /* C0D7D5 cmp */
    L_cmp(16, L_a(16), 0xC2);
    /* C0D7D8 beq */
    if ((c->p & FZ)) goto LD7DB;
LD7DA:;
    /* C0D7DA rtl */
    Ret_RTL(); return;
LD7DB:;
    /* C0D7DB lda */
    L_lda(16, ram16(0x7F0B00));
    /* C0D7DF beq */
    if ((c->p & FZ)) goto LD7DA;
    /* C0D7E1 lda */
    L_lda(16, ram16(0x7F0B02));
    /* C0D7E5 cmp */
    L_cmp(16, L_a(16), ram16(0x7E5D16));
    /* C0D7E9 bne */
    if (!(c->p & FZ)) goto LD7DA;
    /* C0D7EB lda */
    L_lda(16, 0x0);
    /* C0D7EE sta */
    ram16_set(0x7F0B00, L_a(16));
    /* C0D7F2 rtl */
    Ret_RTL(); return;
}

static void L_C0D7F3(void)
{
    Cpu *c = g_cpu;
    (void)c;
    /* C0D7F3 lda */
    L_lda(16, ram16(0x7E5D16));
    /* C0D7F7 tax */
    L_tax(16, 16);
    /* C0D7F8 lda */
    L_lda(16, ram16((0x7FC000 + c->x)));
    /* C0D7FC cmp */
    L_cmp(16, L_a(16), 0x43);
    /* C0D7FF beq */
    if ((c->p & FZ)) goto LD802;
LD801:;
    /* C0D801 rtl */
    Ret_RTL(); return;
LD802:;
    /* C0D802 sep */
    L_sep(0x20);
    /* C0D804 lda */
    L_lda(8, 0x0);
    /* C0D806 sta */
    ram8_set(0x006A, L_a(8));
    /* C0D808 lda */
    L_lda(8, 0x20);
    /* C0D80A sta */
    ram8_set(0x006B, L_a(8));
    /* C0D80C lda */
    L_lda(8, 0x7F);
    /* C0D80E sta */
    ram8_set(0x006C, L_a(8));
    /* C0D810 rep */
    L_rep(0x20);
    /* C0D812 stz */
    ram16_set(0x0020, 0);
LD814:;
    /* C0D814 ldx */
    L_ldx(16, ram16(0x0020));
    /* C0D816 lda */
    L_lda(16, ram16((0x7E2960 + c->x)));
    /* C0D81A cmp */
    L_cmp(16, L_a(16), 0xFFFF);
    /* C0D81D beq */
    if ((c->p & FZ)) goto LD801;
    /* C0D81F sta */
    ram16_set(0x006A, L_a(16));
    /* C0D821 ldy */
    L_ldy(16, 0xA);
    /* C0D824 lda */
    L_lda(16, ReadLong16((dp_ptr(0x6A) + c->y)));
    /* C0D826 cmp */
    L_cmp(16, L_a(16), ram16(0x7E5D16));
    /* C0D82A beq */
    if ((c->p & FZ)) goto LD832;
    /* C0D82C inc */
    { uint16_t t = L_inc(16, ram16(0x0020)); ram16_set(0x0020, t); }
    /* C0D82E inc */
    { uint16_t t = L_inc(16, ram16(0x0020)); ram16_set(0x0020, t); }
    /* C0D830 bra */
    goto LD814;
LD832:;
    /* C0D832 lda */
    L_lda(16, ReadLong16(dp_ptr(0x6A)));
    /* C0D834 and */
    L_and(16, 0x5000);
    /* C0D837 bne */
    if (!(c->p & FZ)) goto LD842;
    /* C0D839 lda */
    L_lda(16, 0x0);
    /* C0D83C sta */
    WriteLong16(dp_ptr(0x6A), L_a(16));
    /* C0D83E jsl */
    CallLong(0xC0E42E);
LD842:;
    /* C0D842 rtl */
    Ret_RTL(); return;
}

static void L_C0DD76(void)
{
    Cpu *c = g_cpu;
    (void)c;
    /* C0DD76 ldy */
    L_ldy(16, 0x2);
    /* C0DD79 lda */
    L_lda(16, ReadLong16((dp_ptr(0x6A) + c->y)));
    /* C0DD7B sta */
    ram16_set(0x0042, L_a(16));
    /* C0DD7D lda */
    L_lda(16, ReadLong16(dp_ptr(0x6A)));
    /* C0DD7F sta */
    ram16_set(0x0044, L_a(16));
    /* C0DD81 lda */
    L_lda(16, ram16(0x00B9));
    /* C0DD83 bmi */
    if ((c->p & FN)) goto LDD8A;
    /* C0DD85 jsl */
    CallLong(0xC12200);
    /* C0DD89 rtl */
    Ret_RTL(); return;
LDD8A:;
    /* C0DD8A jsl */
    CallLong(0xC0DE13);
    /* C0DD8E bcc */
    if (!(c->p & FC)) goto LDD91;
    /* C0DD90 rtl */
    Ret_RTL(); return;
LDD91:;
    /* C0DD91 jsl */
    CallLong(0xC0DDF7);
    /* C0DD95 lda */
    L_lda(16, 0xFFFF);
    /* C0DD98 sta */
    WriteLong16(dp_ptr(0x6A), L_a(16));
    /* C0DD9A rtl */
    Ret_RTL(); return;
}

static void L_C0DE13(void)
{
    Cpu *c = g_cpu;
    (void)c;
    /* C0DE13 lda */
    L_lda(16, ReadLong16(dp_ptr(0x6A)));
    /* C0DE15 tax */
    L_tax(16, 16);
    /* C0DE16 lda */
    L_lda(16, ram16((0x7FA000 + c->x)));
    /* C0DE1A and */
    L_and(16, 0x100);
    /* C0DE1D cmp */
    L_cmp(16, L_a(16), 0x100);
    /* C0DE20 bne */
    if (!(c->p & FZ)) goto LDE24;
LDE22:;
    /* C0DE22 clc */
    c->p &= ~FC;
    /* C0DE23 rtl */
    Ret_RTL(); return;
LDE24:;
    /* C0DE24 ldx */
    L_ldx(16, 0x0);
LDE27:;
    /* C0DE27 lda */
    L_lda(16, ram16((0x7E3C48 + c->x)));
    /* C0DE2B cmp */
    L_cmp(16, L_a(16), 0xFFFF);
    /* C0DE2E beq */
    if ((c->p & FZ)) goto LDE22;
    /* C0DE30 cmp */
    L_cmp(16, L_a(16), 0x0);
    /* C0DE33 bne */
    if (!(c->p & FZ)) goto LDE39;
    /* C0DE35 inx */
    L_setx(16, L_in(16, L_x(16)));
    /* C0DE36 inx */
    L_setx(16, L_in(16, L_x(16)));
    /* C0DE37 bra */
    goto LDE27;
LDE39:;
    /* C0DE39 tay */
    L_tay(16, 16);
    /* C0DE3A lda */
    L_lda(16, 0x0);
    /* C0DE3D sta */
    ram16_set((0x7E3C48 + c->x), L_a(16));
    /* C0DE41 tya */
    L_tya(16, 16);
    /* C0DE42 bit */
    L_bit_imm(16, 0x8000);
    /* C0DE45 bne */
    if (!(c->p & FZ)) goto LDE22;
    /* C0DE47 lda */
    L_lda(16, ReadLong16(dp_ptr(0x6A)));
    /* C0DE49 tax */
    L_tax(16, 16);
    /* C0DE4A tya */
    L_tya(16, 16);
    /* C0DE4B sta */
    ram16_set((0x7FA000 + c->x), L_a(16));
    /* C0DE4F ldy */
    L_ldy(16, 0x2);
    /* C0DE52 lda */
    L_lda(16, ReadLong16((dp_ptr(0x6A) + c->y)));
    /* C0DE54 tax */
    L_tax(16, 16);
    /* C0DE55 lda */
    L_lda(16, 0x44);
    /* C0DE58 sta */
    ram16_set((0x7FC000 + c->x), L_a(16));
    /* C0DE5C lda */
    L_lda(16, 0xFFFF);
    /* C0DE5F sta */
    WriteLong16(dp_ptr(0x6A), L_a(16));
    /* C0DE61 sec */
    c->p |= FC;
    /* C0DE62 rtl */
    Ret_RTL(); return;
}
static void L_C0E651(void)
{
    Cpu *c = g_cpu;
    (void)c;
    /* C0E651 sep */
    L_sep(0x20);
    /* C0E653 lda */
    L_lda(8, 0x0);
    /* C0E655 sta */
    ram8_set(0x0070, L_a(8));
    /* C0E657 lda */
    L_lda(8, 0x7E);
    /* C0E659 sta */
    ram8_set(0x0072, L_a(8));
    /* C0E65B ldy */
    L_ldy(16, 0x6);
    /* C0E65E lda */
    L_lda(8, ReadLong8((dp_ptr(0x6A) + c->y)));
    /* C0E660 ora */
    L_ora(8, 0x80);
    /* C0E662 sta */
    ram8_set(0x0071, L_a(8));
    /* C0E664 rep */
    L_rep(0x20);
    /* C0E666 rtl */
    Ret_RTL(); return;
}

static void L_C0F05B(void)
{
    Cpu *c = g_cpu;
    (void)c;
    /* C0F05B lda */
    L_lda(16, 0x8);
    /* C0F05E sta */
    ram16_set(0x004E, L_a(16));
    /* C0F060 lda */
    L_lda(16, 0x2000);
    /* C0F063 sta */
    ram16_set(0x004C, L_a(16));
    /* C0F065 lda */
    L_lda(16, 0x2200);
    /* C0F068 sta */
    ram16_set(0x004A, L_a(16));
LF06A:;
    /* C0F06A jsl */
    CallLong(0xC0F085);
    /* C0F06E jsl */
    CallLong(0xC0F14E);
    /* C0F072 lda */
    L_lda(16, ram16(0x004C));
    /* C0F074 clc */
    c->p &= ~FC;
    /* C0F075 adc */
    L_adc(16, 0x400);
    /* C0F078 sta */
    ram16_set(0x004C, L_a(16));
    /* C0F07A clc */
    c->p &= ~FC;
    /* C0F07B adc */
    L_adc(16, 0x200);
    /* C0F07E sta */
    ram16_set(0x004A, L_a(16));
    /* C0F080 dec */
    { uint16_t t = L_dec(16, ram16(0x004E)); ram16_set(0x004E, t); }
    /* C0F082 bne */
    if (!(c->p & FZ)) goto LF06A;
    /* C0F084 rtl */
    Ret_RTL(); return;
}

static void L_C0F23B(void)
{
    Cpu *c = g_cpu;
    (void)c;
    /* C0F23B lda */
    L_lda(16, 0x0);
    /* C0F23E sta */
    ram16_set(0x7E5BEE, L_a(16));
    /* C0F242 lda */
    L_lda(16, ram16(0x001A));
    /* C0F244 jsl */
    CallLong(0xC01DCB);
    /* C0F248 lda */
    L_lda(16, ram16(0x00B9));
    /* C0F24A bmi */
    if ((c->p & FN)) goto LF266;
    /* C0F24C sep */
    L_sep(0x20);
    /* C0F24E lda */
    L_lda(8, ReadLong8((0xC5F86B + c->x)));
    /* C0F252 sta */
    ram8_set(0x007F, L_a(8));
    /* C0F254 inx */
    L_setx(16, L_in(16, L_x(16)));
    /* C0F255 lda */
    L_lda(8, ReadLong8((0xC5F86B + c->x)));
    /* C0F259 sta */
    ram8_set(0x0080, L_a(8));
    /* C0F25B inx */
    L_setx(16, L_in(16, L_x(16)));
    /* C0F25C lda */
    L_lda(8, ReadLong8((0xC5F86B + c->x)));
    /* C0F260 sta */
    ram8_set(0x0081, L_a(8));
    /* C0F262 rep */
    L_rep(0x20);
    /* C0F264 bra */
    goto LF27E;
LF266:;
    /* C0F266 sep */
    L_sep(0x20);
    /* C0F268 lda */
    L_lda(8, ReadLong8((0xC5F793 + c->x)));
    /* C0F26C sta */
    ram8_set(0x007F, L_a(8));
    /* C0F26E inx */
    L_setx(16, L_in(16, L_x(16)));
    /* C0F26F lda */
    L_lda(8, ReadLong8((0xC5F793 + c->x)));
    /* C0F273 sta */
    ram8_set(0x0080, L_a(8));
    /* C0F275 inx */
    L_setx(16, L_in(16, L_x(16)));
    /* C0F276 lda */
    L_lda(8, ReadLong8((0xC5F793 + c->x)));
    /* C0F27A sta */
    ram8_set(0x0081, L_a(8));
    /* C0F27C rep */
    L_rep(0x20);
LF27E:;
    /* C0F27E stz */
    ram16_set(0x004E, 0);
    /* C0F280 lda */
    L_lda(16, 0x5);
    /* C0F283 sta */
    ram16_set(0x004A, L_a(16));
LF285:;
    /* C0F285 jsl */
    CallLong(0xC0F2A0);
    /* C0F289 inc */
    { uint16_t t = L_inc(16, ram16(0x004E)); ram16_set(0x004E, t); }
    /* C0F28B inc */
    { uint16_t t = L_inc(16, ram16(0x004E)); ram16_set(0x004E, t); }
    /* C0F28D inc */
    { uint16_t t = L_inc(16, ram16(0x004E)); ram16_set(0x004E, t); }
    /* C0F28F lda */
    L_lda(16, ram16(0x7E5BEE));
    /* C0F293 clc */
    c->p &= ~FC;
    /* C0F294 adc */
    L_adc(16, 0x2000);
    /* C0F297 sta */
    ram16_set(0x7E5BEE, L_a(16));
    /* C0F29B dec */
    { uint16_t t = L_dec(16, ram16(0x004A)); ram16_set(0x004A, t); }
    /* C0F29D bne */
    if (!(c->p & FZ)) goto LF285;
    /* C0F29F rtl */
    Ret_RTL(); return;
}

static void L_C0F36F(void)
{
    Cpu *c = g_cpu;
    (void)c;
    /* C0F36F lda */
    L_lda(16, ram16(0x001A));
    /* C0F371 jsl */
    CallLong(0xC01DCB);
    /* C0F375 lda */
    L_lda(16, ram16(0x00B9));
    /* C0F377 bmi */
    if ((c->p & FN)) goto LF393;
    /* C0F379 sep */
    L_sep(0x20);
    /* C0F37B lda */
    L_lda(8, ReadLong8((0xC5DF41 + c->x)));
    /* C0F37F sta */
    ram8_set(0x007F, L_a(8));
    /* C0F381 inx */
    L_setx(16, L_in(16, L_x(16)));
    /* C0F382 lda */
    L_lda(8, ReadLong8((0xC5DF41 + c->x)));
    /* C0F386 sta */
    ram8_set(0x0080, L_a(8));
    /* C0F388 inx */
    L_setx(16, L_in(16, L_x(16)));
    /* C0F389 lda */
    L_lda(8, ReadLong8((0xC5DF41 + c->x)));
    /* C0F38D sta */
    ram8_set(0x0081, L_a(8));
    /* C0F38F rep */
    L_rep(0x20);
    /* C0F391 bra */
    goto LF3AB;
LF393:;
    /* C0F393 sep */
    L_sep(0x20);
    /* C0F395 lda */
    L_lda(8, ReadLong8((0xC5F9E5 + c->x)));
    /* C0F399 sta */
    ram8_set(0x007F, L_a(8));
    /* C0F39B inx */
    L_setx(16, L_in(16, L_x(16)));
    /* C0F39C lda */
    L_lda(8, ReadLong8((0xC5F9E5 + c->x)));
    /* C0F3A0 sta */
    ram8_set(0x0080, L_a(8));
    /* C0F3A2 inx */
    L_setx(16, L_in(16, L_x(16)));
    /* C0F3A3 lda */
    L_lda(8, ReadLong8((0xC5F9E5 + c->x)));
    /* C0F3A7 sta */
    ram8_set(0x0081, L_a(8));
    /* C0F3A9 rep */
    L_rep(0x20);
LF3AB:;
    /* C0F3AB sep */
    L_sep(0x20);
    /* C0F3AD ldy */
    L_ldy(16, 0x0);
    /* C0F3B0 lda */
    L_lda(8, ReadLong8((dp_ptr(0x7F) + c->y)));
    /* C0F3B2 sta */
    ram8_set(0x0076, L_a(8));
    /* C0F3B4 iny */
    L_sety(16, L_in(16, L_y(16)));
    /* C0F3B5 lda */
    L_lda(8, ReadLong8((dp_ptr(0x7F) + c->y)));
    /* C0F3B7 sta */
    ram8_set(0x0077, L_a(8));
    /* C0F3B9 iny */
    L_sety(16, L_in(16, L_y(16)));
    /* C0F3BA lda */
    L_lda(8, ReadLong8((dp_ptr(0x7F) + c->y)));
    /* C0F3BC sta */
    ram8_set(0x0078, L_a(8));
    /* C0F3BE iny */
    L_sety(16, L_in(16, L_y(16)));
    /* C0F3BF rep */
    L_rep(0x20);
    /* C0F3C1 rtl */
    Ret_RTL(); return;
}

static void L_C0F3C2(void)
{
    Cpu *c = g_cpu;
    (void)c;
    /* C0F3C2 sep */
    L_sep(0x20);
    /* C0F3C4 lda */
    L_lda(8, ReadLong8((dp_ptr(0x7F) + c->y)));
    /* C0F3C6 sta */
    ram8_set(0x0070, L_a(8));
    /* C0F3C8 iny */
    L_sety(16, L_in(16, L_y(16)));
    /* C0F3C9 lda */
    L_lda(8, ReadLong8((dp_ptr(0x7F) + c->y)));
    /* C0F3CB sta */
    ram8_set(0x0071, L_a(8));
    /* C0F3CD iny */
    L_sety(16, L_in(16, L_y(16)));
    /* C0F3CE lda */
    L_lda(8, ReadLong8((dp_ptr(0x7F) + c->y)));
    /* C0F3D0 sta */
    ram8_set(0x0072, L_a(8));
    /* C0F3D2 iny */
    L_sety(16, L_in(16, L_y(16)));
    /* C0F3D3 lda */
    L_lda(8, ReadLong8((dp_ptr(0x7F) + c->y)));
    /* C0F3D5 sta */
    ram8_set(0x0073, L_a(8));
    /* C0F3D7 iny */
    L_sety(16, L_in(16, L_y(16)));
    /* C0F3D8 lda */
    L_lda(8, ReadLong8((dp_ptr(0x7F) + c->y)));
    /* C0F3DA sta */
    ram8_set(0x0074, L_a(8));
    /* C0F3DC iny */
    L_sety(16, L_in(16, L_y(16)));
    /* C0F3DD lda */
    L_lda(8, ReadLong8((dp_ptr(0x7F) + c->y)));
    /* C0F3DF sta */
    ram8_set(0x0075, L_a(8));
    /* C0F3E1 rep */
    L_rep(0x20);
    /* C0F3E3 rtl */
    Ret_RTL(); return;
}

static void L_C0F50D(void)
{
    Cpu *c = g_cpu;
    (void)c;
    /* C0F50D lda */
    L_lda(16, ram16(0x00B9));
    /* C0F50F bmi */
    if ((c->p & FN)) goto LF512;
    /* C0F511 rtl */
    Ret_RTL(); return;
LF512:;
    /* C0F512 lda */
    L_lda(16, 0x0);
    /* C0F515 sta */
    ram16_set(0x7E5BEE, L_a(16));
    /* C0F519 sta */
    ram16_set(0x7E5BF0, L_a(16));
    /* C0F51D lda */
    L_lda(16, ram16(0x001A));
    /* C0F51F asl */
    L_acc(16, L_asl(16, L_a(16)));
    /* C0F520 tax */
    L_tax(16, 16);
    /* C0F521 lda */
    L_lda(16, ReadLong16((0xC5EA4D + c->x)));
    /* C0F525 beq */
    if ((c->p & FZ)) goto LF58A;
    /* C0F527 sta */
    ram16_set(0x7E5BF2, L_a(16));
LF52B:;
    /* C0F52B lda */
    L_lda(16, ram16(0x7E5BEE));
    /* C0F52F sta */
    ram16_set(0x004A, L_a(16));
    /* C0F531 lda */
    L_lda(16, ram16(0x7E5BF0));
    /* C0F535 sta */
    ram16_set(0x004C, L_a(16));
    /* C0F537 jsl */
    CallLong(0xC0BFE2);
    /* C0F53B tay */
    L_tay(16, 16);
    /* C0F53C txa */
    L_txa(16, 16);
    /* C0F53D sta */
    ram16_set(0x7E5BFC, L_a(16));
    /* C0F541 tya */
    L_tya(16, 16);
    /* C0F542 and */
    L_and(16, 0x3F);
    /* C0F545 cmp */
    L_cmp(16, L_a(16), 0x2);
    /* C0F548 bne */
    if (!(c->p & FZ)) goto LF58B;
    /* C0F54A lda */
    L_lda(16, ram16(0x7E5BEE));
    /* C0F54E sta */
    ram16_set(0x004A, L_a(16));
    /* C0F550 lda */
    L_lda(16, ram16(0x7E5BF0));
    /* C0F554 sta */
    ram16_set(0x004C, L_a(16));
    /* C0F556 jsl */
    CallLong(0xC0A515);
    /* C0F55A lda */
    L_lda(16, ram16(0x0046));
    /* C0F55C sta */
    ram16_set(0x7E5BFA, L_a(16));
    /* C0F560 jsl */
    CallLong(0xC00CAA);
    /* C0F564 lda */
    L_lda(16, ram16(0x000400));
    /* C0F568 cmp */
    L_cmp(16, L_a(16), 0x80);
    /* C0F56B bcc */
    if (!(c->p & FC)) goto LF58B;
    /* C0F56D lda */
    L_lda(16, ram16(0x7E5BFC));
    /* C0F571 sta */
    ram16_set(0x0042, L_a(16));
    /* C0F573 lda */
    L_lda(16, ram16(0x7E5BFA));
    /* C0F577 sta */
    ram16_set(0x0044, L_a(16));
    /* C0F579 jsl */
    CallLong(0xC0DDF7);
    /* C0F57D lda */
    L_lda(16, ram16(0x7E5BF2));
    /* C0F581 dec */
    L_acc(16, L_dec(16, L_a(16)));
    /* C0F582 beq */
    if ((c->p & FZ)) goto LF58A;
    /* C0F584 sta */
    ram16_set(0x7E5BF2, L_a(16));
    /* C0F588 bra */
    goto LF52B;
LF58A:;
    /* C0F58A rtl */
    Ret_RTL(); return;
LF58B:;
    /* C0F58B lda */
    L_lda(16, ram16(0x7E5BEE));
    /* C0F58F clc */
    c->p &= ~FC;
    /* C0F590 adc */
    L_adc(16, 0x10);
    /* C0F593 and */
    L_and(16, 0xF0);
    /* C0F596 sta */
    ram16_set(0x7E5BEE, L_a(16));
    /* C0F59A bne */
    if (!(c->p & FZ)) goto LF52B;
    /* C0F59C lda */
    L_lda(16, ram16(0x7E5BF0));
    /* C0F5A0 clc */
    c->p &= ~FC;
    /* C0F5A1 adc */
    L_adc(16, 0x10);
    /* C0F5A4 and */
    L_and(16, 0xF0);
    /* C0F5A7 sta */
    ram16_set(0x7E5BF0, L_a(16));
    /* C0F5AB jml */
    JumpLong(0xC0F52B); return;
}

static void L_C0F7EE(void)
{
    Cpu *c = g_cpu;
    (void)c;
    /* C0F7EE ldy */
    L_ldy(16, 0x2);
    /* C0F7F1 sep */
    L_sep(0x20);
    /* C0F7F3 lda */
    L_lda(8, ReadLong8((dp_ptr(0x70) + c->y)));
    /* C0F7F5 sta */
    ram8_set(0x0079, L_a(8));
    /* C0F7F7 iny */
    L_sety(16, L_in(16, L_y(16)));
    /* C0F7F8 lda */
    L_lda(8, ReadLong8((dp_ptr(0x70) + c->y)));
    /* C0F7FA sta */
    ram8_set(0x007A, L_a(8));
    /* C0F7FC iny */
    L_sety(16, L_in(16, L_y(16)));
    /* C0F7FD lda */
    L_lda(8, ram8(0x0072));
    /* C0F7FF sta */
    ram8_set(0x007B, L_a(8));
    /* C0F801 lda */
    L_lda(8, ReadLong8((dp_ptr(0x70) + c->y)));
    /* C0F803 sta */
    ram8_set(0x007C, L_a(8));
    /* C0F805 iny */
    L_sety(16, L_in(16, L_y(16)));
    /* C0F806 lda */
    L_lda(8, ReadLong8((dp_ptr(0x70) + c->y)));
    /* C0F808 sta */
    ram8_set(0x007D, L_a(8));
    /* C0F80A iny */
    L_sety(16, L_in(16, L_y(16)));
    /* C0F80B lda */
    L_lda(8, ram8(0x0072));
    /* C0F80D sta */
    ram8_set(0x007E, L_a(8));
    /* C0F80F rep */
    L_rep(0x20);
    /* C0F811 jml */
    JumpLong(0xC0F708); return;
}

static void L_C0F8B3(void)
{
    Cpu *c = g_cpu;
    (void)c;
    /* C0F8B3 jsl */
    CallLong(0xC0F354);
    /* C0F8B7 rep */
    L_rep(0x20);
    /* C0F8B9 lda */
    L_lda(16, ram16(0x00B9));
    /* C0F8BB bmi */
    if ((c->p & FN)) goto LF8CD;
    /* C0F8BD sep */
    L_sep(0x20);
    /* C0F8BF lda */
    L_lda(8, 0x99);
    /* C0F8C1 sta */
    ram8_set(0x006D, L_a(8));
    /* C0F8C3 lda */
    L_lda(8, 0x3C);
    /* C0F8C5 sta */
    ram8_set(0x006E, L_a(8));
    /* C0F8C7 lda */
    L_lda(8, 0xC3);
    /* C0F8C9 sta */
    ram8_set(0x006F, L_a(8));
    /* C0F8CB bra */
    goto LF8F2;
LF8CD:;
    /* C0F8CD rep */
    L_rep(0x20);
    /* C0F8CF bit */
    L_bit_imm(16, 0x2000);
    /* C0F8D2 beq */
    if ((c->p & FZ)) goto LF8E4;
    /* C0F8D4 sep */
    L_sep(0x20);
    /* C0F8D6 lda */
    L_lda(8, 0x19);
    /* C0F8D8 sta */
    ram8_set(0x006D, L_a(8));
    /* C0F8DA lda */
    L_lda(8, 0x3E);
    /* C0F8DC sta */
    ram8_set(0x006E, L_a(8));
    /* C0F8DE lda */
    L_lda(8, 0xC3);
    /* C0F8E0 sta */
    ram8_set(0x006F, L_a(8));
    /* C0F8E2 bra */
    goto LF8F2;
LF8E4:;
    /* C0F8E4 sep */
    L_sep(0x20);
    /* C0F8E6 lda */
    L_lda(8, 0x59);
    /* C0F8E8 sta */
    ram8_set(0x006D, L_a(8));
    /* C0F8EA lda */
    L_lda(8, 0x3D);
    /* C0F8EC sta */
    ram8_set(0x006E, L_a(8));
    /* C0F8EE lda */
    L_lda(8, 0xC3);
    /* C0F8F0 sta */
    ram8_set(0x006F, L_a(8));
LF8F2:;
    /* C0F8F2 lda */
    L_lda(8, 0x0);
    /* C0F8F4 sta */
    ram8_set(0x006A, L_a(8));
    /* C0F8F6 lda */
    L_lda(8, 0x5C);
    /* C0F8F8 sta */
    ram8_set(0x006B, L_a(8));
    /* C0F8FA lda */
    L_lda(8, 0xC0);
    /* C0F8FC sta */
    ram8_set(0x0040, L_a(8));
    /* C0F8FE lda */
    L_lda(8, 0x0);
    /* C0F900 sta */
    ram8_set(0x0041, L_a(8));
    /* C0F902 jsl */
    CallLong(0xC0150B);
    /* C0F906 rep */
    L_rep(0x20);
    /* C0F908 rtl */
    Ret_RTL(); return;
}



static void L_C0FBD1(void)
{
    Cpu *c = g_cpu;
    (void)c;
    /* C0FBD1 rep */
    L_rep(0x20);
    /* C0FBD3 stz */
    ram16_set(0x00C0, 0);
    /* C0FBD5 lda */
    L_lda(16, ram16(0x00B9));
    /* C0FBD7 bit */
    L_bit_imm(16, 0x1000);
    /* C0FBDA beq */
    if ((c->p & FZ)) goto LFBEC;
    /* C0FBDC lda */
    L_lda(16, ram16(0x7E5C6E));
    /* C0FBE0 inc */
    L_acc(16, L_inc(16, L_a(16)));
    /* C0FBE1 and */
    L_and(16, 0x3);
    /* C0FBE4 sta */
    ram16_set(0x7E5C6E, L_a(16));
    /* C0FBE8 jml */
    JumpLong(0xC0FA33); return;
LFBEC:;
    /* C0FBEC lda */
    L_lda(16, ram16(0x7E5C40));
    /* C0FBF0 beq */
    if ((c->p & FZ)) goto LFBF6;
    /* C0FBF2 jml */
    JumpLong(0xC0FA48); return;
LFBF6:;
    /* C0FBF6 jml */
    JumpLong(0xC0FAA9); return;
}


static void L_C0FD7C(void)
{
    Cpu *c = g_cpu;
    (void)c;
    /* C0FD7C jml */
    JumpLong(0xC0FBFA); return;
}



/* ===== round 5: stage setup routines with frame waits, as continuation hooks (lifted; every jsl is a CallLongC, the NMI wait loops stay interpreted) ===== */
static void L_C0FA82(void)
{
    Cpu *c = g_cpu;
    (void)c;
    switch (g_entry_pc) {
    case 0xC0FAA1: goto LFAA1;
    case 0xC0FAA5: goto LFAA5;
    case 0xC0FAA9: goto LFAA9;
    default: break;
    }
    /* C0FA82 lda */
    L_lda(16, ram16(0x00B9));
    /* C0FA84 bmi */
    if ((c->p & FN)) goto LFA90;
    /* C0FA86 stz */
    ram16_set(0x00B9, 0);
    /* C0FA88 sta */
    ram16_set(0x7E5D42, L_a(16));
    /* C0FA8C jml */
    JumpLong(0xC0FBFA); return;
LFA90:;
    /* C0FA90 rep */
    L_rep(0x20);
    /* C0FA92 stz */
    ram16_set(0x00C0, 0);
    /* C0FA94 sep */
    L_sep(0x20);
    /* C0FA96 lda */
    L_lda(8, 0x80);
    /* C0FA98 sta */
    WriteLong8((((uint32_t)c->db << 16) | 0x2100), L_a(8));
    /* C0FA9B rep */
    L_rep(0x20);
    /* C0FA9D jsl */
    if (!CallLongC(0xC0154B, 0xC0FAA1)) return;
LFAA1:;
    /* C0FAA1 jsl */
    if (!CallLongC(0xC01582, 0xC0FAA5)) return;
LFAA5:;
    /* C0FAA5 jsl */
    if (!CallLongC(0xC020FA, 0xC0FAA9)) return;
    goto LFAA9;
LFAA9:;
    JumpLong(0xC0FAA9); return;
}

static void L_C0FAA9(void)
{
    Cpu *c = g_cpu;
    (void)c;
    switch (g_entry_pc) {
    case 0xC0FAB2: goto LFAB2;
    case 0xC0FACA: goto LFACA;
    case 0xC0FAD8: goto LFAD8;
    case 0xC0FADC: goto LFADC;
    case 0xC0FAE0: goto LFAE0;
    case 0xC0FAE4: goto LFAE4;
    case 0xC0FAE8: goto LFAE8;
    case 0xC0FAEF: goto LFAEF;
    case 0xC0FAF3: goto LFAF3;
    case 0xC0FAF7: goto LFAF7;
    case 0xC0FAFB: goto LFAFB;
    case 0xC0FAFF: goto LFAFF;
    case 0xC0FB03: goto LFB03;
    case 0xC0FB07: goto LFB07;
    case 0xC0FB0B: goto LFB0B;
    case 0xC0FB0F: goto LFB0F;
    default: break;
    }
    /* C0FAA9 lda */
    L_lda(16, 0xFFFF);
    /* C0FAAC sta */
    ram16_set(0x0018, L_a(16));
    /* C0FAAE jsl */
    if (!CallLongC(0xC00D55, 0xC0FAB2)) return;
LFAB2:;
    /* C0FAB2 sep */
    L_sep(0x20);
    /* C0FAB4 lda */
    L_lda(8, 0x80);
    /* C0FAB6 sta */
    WriteLong8((((uint32_t)c->db << 16) | 0x2100), L_a(8));
    /* C0FAB9 rep */
    L_rep(0x20);
    /* C0FABB rep */
    L_rep(0x30);
    /* C0FABD phx */
    L_push(16, L_x(16));
    /* C0FABE pha */
    L_push(16, L_a(16));
    /* C0FABF ldx */
    L_ldx(16, 0x1);
LFAC2:;
    /* C0FAC2 lda */
    L_lda(16, ram16(0x0036));
    JumpLong(0xC0FAC5); return;
LFACA:;
    /* C0FACA dex */
    L_setx(16, L_de(16, L_x(16)));
    /* C0FACB bne */
    if (!(c->p & FZ)) goto LFAC2;
    /* C0FACD pla */
    L_pla(16);
    /* C0FACE plx */
    L_plx(16);
    /* C0FACF rep */
    L_rep(0x30);
    /* C0FAD1 lda */
    L_lda(16, 0x1);
    /* C0FAD4 jsl */
    if (!CallLongC(0xC0F02A, 0xC0FAD8)) return;
LFAD8:;
    /* C0FAD8 jsl */
    if (!CallLongC(0xC01EE8, 0xC0FADC)) return;
LFADC:;
    /* C0FADC jsl */
    if (!CallLongC(0xC0F1E0, 0xC0FAE0)) return;
LFAE0:;
    /* C0FAE0 jsl */
    if (!CallLongC(0xC0F3E4, 0xC0FAE4)) return;
LFAE4:;
    /* C0FAE4 jsl */
    if (!CallLongC(0xC01EB1, 0xC0FAE8)) return;
LFAE8:;
    /* C0FAE8 stz */
    WriteLong16((((uint32_t)c->db << 16) | 0x0032), 0);
    /* C0FAEB jsl */
    if (!CallLongC(0xC01602, 0xC0FAEF)) return;
LFAEF:;
    /* C0FAEF jsl */
    if (!CallLongC(0xC01D91, 0xC0FAF3)) return;
LFAF3:;
    /* C0FAF3 jsl */
    if (!CallLongC(0xC00B8A, 0xC0FAF7)) return;
LFAF7:;
    /* C0FAF7 jsl */
    if (!CallLongC(0xC01B9B, 0xC0FAFB)) return;
LFAFB:;
    /* C0FAFB jsl */
    if (!CallLongC(0xC13517, 0xC0FAFF)) return;
LFAFF:;
    /* C0FAFF jsl */
    if (!CallLongC(0xC01446, 0xC0FB03)) return;
LFB03:;
    /* C0FB03 jsl */
    if (!CallLongC(0xC1226F, 0xC0FB07)) return;
LFB07:;
    /* C0FB07 jsl */
    if (!CallLongC(0xC10399, 0xC0FB0B)) return;
LFB0B:;
    /* C0FB0B jsl */
    if (!CallLongC(0xC0096C, 0xC0FB0F)) return;
LFB0F:;
    /* C0FB0F stz */
    ram16_set(0x0018, 0);
    goto LFB11;
LFB11:;
    JumpLong(0xC0FB11); return;
}

static void L_C0FBFA(void)
{
    Cpu *c = g_cpu;
    (void)c;
    switch (g_entry_pc) {
    case 0xC0FC0B: goto LFC0B;
    case 0xC0FC0F: goto LFC0F;
    case 0xC0FC13: goto LFC13;
    case 0xC0FC1C: goto LFC1C;
    case 0xC0FC25: goto LFC25;
    case 0xC0FC3D: goto LFC3D;
    case 0xC0FC4B: goto LFC4B;
    case 0xC0FC4F: goto LFC4F;
    case 0xC0FC53: goto LFC53;
    case 0xC0FC57: goto LFC57;
    case 0xC0FC5B: goto LFC5B;
    case 0xC0FC62: goto LFC62;
    case 0xC0FC66: goto LFC66;
    case 0xC0FC6A: goto LFC6A;
    case 0xC0FC6E: goto LFC6E;
    case 0xC0FC72: goto LFC72;
    case 0xC0FC76: goto LFC76;
    case 0xC0FC7A: goto LFC7A;
    case 0xC0FC7E: goto LFC7E;
    case 0xC0FC82: goto LFC82;
    case 0xC0FC86: goto LFC86;
    case 0xC0FC8A: goto LFC8A;
    default: break;
    }
    /* C0FBFA rep */
    L_rep(0x20);
    /* C0FBFC stz */
    ram16_set(0x00C0, 0);
    /* C0FBFE sep */
    L_sep(0x20);
    /* C0FC00 lda */
    L_lda(8, 0x80);
    /* C0FC02 sta */
    WriteLong8((((uint32_t)c->db << 16) | 0x2100), L_a(8));
    /* C0FC05 rep */
    L_rep(0x20);
    /* C0FC07 jsl */
    if (!CallLongC(0xC0154B, 0xC0FC0B)) return;
LFC0B:;
    /* C0FC0B jsl */
    if (!CallLongC(0xC01582, 0xC0FC0F)) return;
LFC0F:;
    /* C0FC0F jsl */
    if (!CallLongC(0xC020FA, 0xC0FC13)) return;
LFC13:;
    /* C0FC13 lda */
    L_lda(16, 0xFFFF);
    /* C0FC16 sta */
    ram16_set(0x0018, L_a(16));
    /* C0FC18 jsl */
    if (!CallLongC(0xC10CE6, 0xC0FC1C)) return;
LFC1C:;
    /* C0FC1C lda */
    L_lda(16, 0xFFFF);
    /* C0FC1F sta */
    ram16_set(0x0018, L_a(16));
    /* C0FC21 jsl */
    if (!CallLongC(0xC156EC, 0xC0FC25)) return;
LFC25:;
    /* C0FC25 sep */
    L_sep(0x20);
    /* C0FC27 lda */
    L_lda(8, 0x80);
    /* C0FC29 sta */
    WriteLong8((((uint32_t)c->db << 16) | 0x2100), L_a(8));
    /* C0FC2C rep */
    L_rep(0x20);
    /* C0FC2E rep */
    L_rep(0x30);
    /* C0FC30 phx */
    L_push(16, L_x(16));
    /* C0FC31 pha */
    L_push(16, L_a(16));
    /* C0FC32 ldx */
    L_ldx(16, 0x1);
LFC35:;
    /* C0FC35 lda */
    L_lda(16, ram16(0x0036));
    JumpLong(0xC0FC38); return;
LFC3D:;
    /* C0FC3D dex */
    L_setx(16, L_de(16, L_x(16)));
    /* C0FC3E bne */
    if (!(c->p & FZ)) goto LFC35;
    /* C0FC40 pla */
    L_pla(16);
    /* C0FC41 plx */
    L_plx(16);
    /* C0FC42 rep */
    L_rep(0x30);
    /* C0FC44 lda */
    L_lda(16, 0x1);
    /* C0FC47 jsl */
    if (!CallLongC(0xC0F02A, 0xC0FC4B)) return;
LFC4B:;
    /* C0FC4B jsl */
    if (!CallLongC(0xC01EE8, 0xC0FC4F)) return;
LFC4F:;
    /* C0FC4F jsl */
    if (!CallLongC(0xC0F1E0, 0xC0FC53)) return;
LFC53:;
    /* C0FC53 jsl */
    if (!CallLongC(0xC0F3E4, 0xC0FC57)) return;
LFC57:;
    /* C0FC57 jsl */
    if (!CallLongC(0xC01EB1, 0xC0FC5B)) return;
LFC5B:;
    /* C0FC5B stz */
    WriteLong16((((uint32_t)c->db << 16) | 0x0032), 0);
    /* C0FC5E jsl */
    if (!CallLongC(0xC01602, 0xC0FC62)) return;
LFC62:;
    /* C0FC62 jsl */
    if (!CallLongC(0xC01D91, 0xC0FC66)) return;
LFC66:;
    /* C0FC66 jsl */
    if (!CallLongC(0xC13C17, 0xC0FC6A)) return;
LFC6A:;
    /* C0FC6A jsl */
    if (!CallLongC(0xC12A93, 0xC0FC6E)) return;
LFC6E:;
    /* C0FC6E jsl */
    if (!CallLongC(0xC12B33, 0xC0FC72)) return;
LFC72:;
    /* C0FC72 jsl */
    if (!CallLongC(0xC1355A, 0xC0FC76)) return;
LFC76:;
    /* C0FC76 jsl */
    if (!CallLongC(0xC01446, 0xC0FC7A)) return;
LFC7A:;
    /* C0FC7A jsl */
    if (!CallLongC(0xC1226F, 0xC0FC7E)) return;
LFC7E:;
    /* C0FC7E jsl */
    if (!CallLongC(0xC12451, 0xC0FC82)) return;
LFC82:;
    /* C0FC82 jsl */
    if (!CallLongC(0xC10319, 0xC0FC86)) return;
LFC86:;
    /* C0FC86 jsl */
    if (!CallLongC(0xC0096C, 0xC0FC8A)) return;
LFC8A:;
    /* C0FC8A stz */
    ram16_set(0x0018, 0);
    /* C0FC8C rep */
    L_rep(0x20);
    /* C0FC8E lda */
    L_lda(16, 0x0);
    /* C0FC91 sta */
    ram16_set(0x001000, L_a(16));
    goto LFC95;
LFC95:;
    JumpLong(0xC0FC95); return;
}


/* ===== round 4: routines lifted from the ROM bytes by a script (instruction by instruction, registers and flags as the CPU leaves them) ===== */
static void L_C0ACD4(void)
{
    Cpu *c = g_cpu;
    (void)c;
    /* C0ACD4 lda */
    L_lda(16, ram16(0x001A));
    /* C0ACD6 cmp */
    L_cmp(16, L_a(16), 0x1);
    /* C0ACD9 beq */
    if ((c->p & FZ)) goto LACDE;
LACDB:;
    /* C0ACDB rep */
    L_rep(0x20);
    /* C0ACDD rtl */
    Ret_RTL(); return;
LACDE:;
    /* C0ACDE rep */
    L_rep(0x20);
    /* C0ACE0 jsl */
    CallLong(0xC0A8D3);
    /* C0ACE4 lda */
    L_lda(16, ram16(0x7E5BFC));
    /* C0ACE8 asl */
    L_acc(16, L_asl(16, L_a(16)));
    /* C0ACE9 sep */
    L_sep(0x20);
    /* C0ACEB xba */
    L_xba();
    /* C0ACEC rep */
    L_rep(0x20);
    /* C0ACEE sta */
    ram16_set(0x7E5CA8, L_a(16));
    /* C0ACF2 cmp */
    L_cmp(16, L_a(16), 0x2);
    /* C0ACF5 bne */
    if (!(c->p & FZ)) goto LAD00;
    /* C0ACF7 lda */
    L_lda(16, 0x2);
    /* C0ACFA sta */
    ram16_set(0x0052, L_a(16));
    /* C0ACFC sta */
    ram16_set(0x0050, L_a(16));
    /* C0ACFE bra */
    goto LAD2E;
LAD00:;
    /* C0AD00 cmp */
    L_cmp(16, L_a(16), 0x4);
    /* C0AD03 bne */
    if (!(c->p & FZ)) goto LAD0E;
    /* C0AD05 lda */
    L_lda(16, 0xFFFE);
    /* C0AD08 sta */
    ram16_set(0x0052, L_a(16));
    /* C0AD0A sta */
    ram16_set(0x0050, L_a(16));
    /* C0AD0C bra */
    goto LAD2E;
LAD0E:;
    /* C0AD0E cmp */
    L_cmp(16, L_a(16), 0x8);
    /* C0AD11 bne */
    if (!(c->p & FZ)) goto LAD1F;
    /* C0AD13 lda */
    L_lda(16, 0x80);
    /* C0AD16 sta */
    ram16_set(0x0052, L_a(16));
    /* C0AD18 lda */
    L_lda(16, 0x40);
    /* C0AD1B sta */
    ram16_set(0x0050, L_a(16));
    /* C0AD1D bra */
    goto LAD2E;
LAD1F:;
    /* C0AD1F cmp */
    L_cmp(16, L_a(16), 0x10);
    /* C0AD22 bne */
    if (!(c->p & FZ)) goto LACDB;
    /* C0AD24 lda */
    L_lda(16, 0xFF80);
    /* C0AD27 sta */
    ram16_set(0x0052, L_a(16));
    /* C0AD29 lda */
    L_lda(16, 0xFFC0);
    /* C0AD2C sta */
    ram16_set(0x0050, L_a(16));
LAD2E:;
    /* C0AD2E jsl */
    CallLong(0xC0AC4B);
    /* C0AD32 bcc */
    if (!(c->p & FC)) goto LACDB;
    /* C0AD34 jsl */
    CallLong(0xC0AC8D);
    /* C0AD38 bcc */
    if (!(c->p & FC)) goto LACDB;
    /* C0AD3A ldy */
    L_ldy(16, 0xA8);
    /* C0AD3D lda */
    L_lda(16, ReadLong16((dp_ptr(0x6A) + c->y)));
    /* C0AD3F clc */
    c->p &= ~FC;
    /* C0AD40 adc */
    L_adc(16, ram16(0x0052));
    /* C0AD42 sta */
    ram16_set(0x7E5C0E, L_a(16));
    /* C0AD46 ldy */
    L_ldy(16, 0xAA);
    /* C0AD49 lda */
    L_lda(16, ReadLong16((dp_ptr(0x6A) + c->y)));
    /* C0AD4B clc */
    c->p &= ~FC;
    /* C0AD4C adc */
    L_adc(16, ram16(0x0050));
    /* C0AD4E sta */
    ram16_set(0x0050, L_a(16));
    /* C0AD50 sep */
    L_sep(0x20);
    /* C0AD52 lda */
    L_lda(8, 0x6D);
    /* C0AD54 sta */
    ram8_set(0x0070, L_a(8));
    /* C0AD56 lda */
    L_lda(8, 0x1);
    /* C0AD58 sta */
    ram8_set(0x0071, L_a(8));
    /* C0AD5A lda */
    L_lda(8, 0xC2);
    /* C0AD5C sta */
    ram8_set(0x0072, L_a(8));
    /* C0AD5E rep */
    L_rep(0x20);
    /* C0AD60 jsl */
    CallLong(0xC02F1B);
    /* C0AD64 bcc */
    if (!(c->p & FC)) goto LAD67;
    /* C0AD66 rtl */
    Ret_RTL(); return;
LAD67:;
    /* C0AD67 jsl */
    CallLong(0xC02196);
    /* C0AD6B jsl */
    CallLong(0xC02F0A);
    /* C0AD6F lda */
    L_lda(16, ram16(0x0052));
    /* C0AD71 ldy */
    L_ldy(16, 0x46);
    /* C0AD74 sta */
    WriteLong16((dp_ptr(0x73) + c->y), L_a(16));
    /* C0AD76 ldy */
    L_ldy(16, 0xA8);
    /* C0AD79 lda */
    L_lda(16, ram16(0x7E5C0E));
    /* C0AD7D sta */
    WriteLong16((dp_ptr(0x73) + c->y), L_a(16));
    /* C0AD7F ldy */
    L_ldy(16, 0xAA);
    /* C0AD82 lda */
    L_lda(16, ram16(0x0050));
    /* C0AD84 sta */
    WriteLong16((dp_ptr(0x73) + c->y), L_a(16));
    /* C0AD86 lda */
    L_lda(16, ram16(0x7E5C0E));
    /* C0AD8A jsl */
    CallLong(0xC0EE1C);
    /* C0AD8E lda */
    L_lda(16, ram16(0x0042));
    /* C0AD90 ldy */
    L_ldy(16, 0x10);
    /* C0AD93 sta */
    WriteLong16((dp_ptr(0x73) + c->y), L_a(16));
    /* C0AD95 lda */
    L_lda(16, ram16(0x0044));
    /* C0AD97 ldy */
    L_ldy(16, 0x18);
    /* C0AD9A and */
    L_and(16, ram16(0x7E5D3C));
    /* C0AD9E sta */
    WriteLong16((dp_ptr(0x73) + c->y), L_a(16));
    /* C0ADA0 lda */
    L_lda(16, 0x0);
    /* C0ADA3 ldy */
    L_ldy(16, 0x14);
    /* C0ADA6 sta */
    WriteLong16((dp_ptr(0x73) + c->y), L_a(16));
    /* C0ADA8 ldy */
    L_ldy(16, 0x16);
    /* C0ADAB sta */
    WriteLong16((dp_ptr(0x73) + c->y), L_a(16));
    /* C0ADAD ldy */
    L_ldy(16, 0x24);
    /* C0ADB0 sta */
    WriteLong16((dp_ptr(0x73) + c->y), L_a(16));
    /* C0ADB2 ldy */
    L_ldy(16, 0x26);
    /* C0ADB5 sta */
    WriteLong16((dp_ptr(0x73) + c->y), L_a(16));
    /* C0ADB7 ldy */
    L_ldy(16, 0x1C);
    /* C0ADBA sta */
    WriteLong16((dp_ptr(0x73) + c->y), L_a(16));
    /* C0ADBC ldy */
    L_ldy(16, 0x1E);
    /* C0ADBF sta */
    WriteLong16((dp_ptr(0x73) + c->y), L_a(16));
    /* C0ADC1 ldy */
    L_ldy(16, 0x2C);
    /* C0ADC4 sta */
    WriteLong16((dp_ptr(0x73) + c->y), L_a(16));
    /* C0ADC6 ldy */
    L_ldy(16, 0x2E);
    /* C0ADC9 sta */
    WriteLong16((dp_ptr(0x73) + c->y), L_a(16));
    /* C0ADCB lda */
    L_lda(16, ram16(0x7E5CA8));
    /* C0ADCF ldy */
    L_ldy(16, 0x5E);
    /* C0ADD2 sta */
    WriteLong16((dp_ptr(0x73) + c->y), L_a(16));
    /* C0ADD4 tax */
    L_tax(16, 16);
    /* C0ADD5 tay */
    L_tay(16, 16);
    /* C0ADD6 lda */
    L_lda(16, ReadLong16((0xC5FAE7 + c->x)));
    /* C0ADDA ora */
    L_ora(16, ReadLong16(dp_ptr(0x73)));
    /* C0ADDC sta */
    WriteLong16(dp_ptr(0x73), L_a(16));
    /* C0ADDE lda */
    L_lda(16, ReadLong16(dp_ptr(0x6A)));
    /* C0ADE0 and */
    L_and(16, 0xF);
    /* C0ADE3 ora */
    L_ora(16, ReadLong16(dp_ptr(0x73)));
    /* C0ADE5 sta */
    WriteLong16(dp_ptr(0x73), L_a(16));
    /* C0ADE7 lda */
    L_lda(16, ram16(0x7E5CA8));
    /* C0ADEB cmp */
    L_cmp(16, L_a(16), 0x6);
    /* C0ADEE bcc */
    if (!(c->p & FC)) goto LADFA;
    /* C0ADF0 lda */
    L_lda(16, 0x2);
    /* C0ADF3 ldy */
    L_ldy(16, 0x1C);
    /* C0ADF6 sta */
    WriteLong16((dp_ptr(0x73) + c->y), L_a(16));
    /* C0ADF8 bra */
    goto LAE02;
LADFA:;
    /* C0ADFA lda */
    L_lda(16, 0x2);
    /* C0ADFD ldy */
    L_ldy(16, 0x14);
    /* C0AE00 sta */
    WriteLong16((dp_ptr(0x73) + c->y), L_a(16));
LAE02:;
    /* C0AE02 lda */
    L_lda(16, 0x16);
    /* C0AE05 ldy */
    L_ldy(16, 0x6A);
    /* C0AE08 sta */
    WriteLong16((dp_ptr(0x73) + c->y), L_a(16));
    /* C0AE0A lda */
    L_lda(16, 0x0);
    /* C0AE0D ldy */
    L_ldy(16, 0x8);
    /* C0AE10 sta */
    WriteLong16((dp_ptr(0x73) + c->y), L_a(16));
    /* C0AE12 ldy */
    L_ldy(16, 0xA8);
    /* C0AE15 lda */
    L_lda(16, ReadLong16((dp_ptr(0x73) + c->y)));
    /* C0AE17 sta */
    ram16_set(0x0042, L_a(16));
    /* C0AE19 ldy */
    L_ldy(16, 0xAA);
    /* C0AE1C lda */
    L_lda(16, ReadLong16((dp_ptr(0x73) + c->y)));
    /* C0AE1E sta */
    ram16_set(0x0044, L_a(16));
    /* C0AE20 jsl */
    CallLong(0xC0DDF7);
    /* C0AE24 rtl */
    Ret_RTL(); return;
}

static void L_C0CBCC(void)
{
    Cpu *c = g_cpu;
    (void)c;
    /* C0CBCC jsl */
    CallLong(0xC0CBF2);
    /* C0CBD0 bcs */
    if ((c->p & FC)) goto LCBF1;
    /* C0CBD2 jsl */
    CallLong(0xC0C628);
    /* C0CBD6 ldy */
    L_ldy(16, 0xBE);
    /* C0CBD9 lda */
    L_lda(16, ReadLong16((dp_ptr(0x6A) + c->y)));
    /* C0CBDB ora */
    L_ora(16, 0xC000);
    /* C0CBDE sta */
    WriteLong16((dp_ptr(0x6A) + c->y), L_a(16));
    /* C0CBE0 lda */
    L_lda(16, ReadLong16(dp_ptr(0x97)));
    /* C0CBE2 beq */
    if ((c->p & FZ)) goto LCBF1;
    /* C0CBE4 lda */
    L_lda(16, 0x0);
    /* C0CBE7 sta */
    WriteLong16(dp_ptr(0x97), L_a(16));
    /* C0CBE9 ldy */
    L_ldy(16, 0x2);
    /* C0CBEC lda */
    L_lda(16, 0xFFF);
    /* C0CBEF sta */
    WriteLong16((dp_ptr(0x97) + c->y), L_a(16));
LCBF1:;
    /* C0CBF1 rtl */
    Ret_RTL(); return;
}

static void L_C0CE59(void)
{
    Cpu *c = g_cpu;
    (void)c;
    /* C0CE59 lda */
    L_lda(16, ram16(0x0032));
    /* C0CE5B and */
    L_and(16, 0x3);
    /* C0CE5E cmp */
    L_cmp(16, L_a(16), 0x1);
    /* C0CE61 bne */
    if (!(c->p & FZ)) goto LCE6A;
    /* C0CE63 ldy */
    L_ldy(16, 0xBE);
    /* C0CE66 lda */
    L_lda(16, ReadLong16((dp_ptr(0x6A) + c->y)));
    /* C0CE68 bpl */
    if (!(c->p & FN)) goto LCE6B;
LCE6A:;
    /* C0CE6A rtl */
    Ret_RTL(); return;
LCE6B:;
    /* C0CE6B jsl */
    CallLong(0xC0D504);
    /* C0CE6F jsl */
    CallLong(0xC0D008);
    /* C0CE73 jsl */
    CallLong(0xC0CF7C);
    /* C0CE77 jsl */
    CallLong(0xC0CFC2);
    /* C0CE7B jsl */
    CallLong(0xC0D04E);
    /* C0CE7F ldy */
    L_ldy(16, 0xD2);
    /* C0CE82 lda */
    L_lda(16, ReadLong16((dp_ptr(0x6A) + c->y)));
    /* C0CE84 asl */
    L_acc(16, L_asl(16, L_a(16)));
    /* C0CE85 tax */
    L_tax(16, 16);
    /* C0CE86 lda */
    L_lda(16, ReadLong16((0xC1CE94 + c->x)));
    /* C0CE8A sta */
    ram16_set(0x005A, L_a(16));
    /* C0CE8C jsl */
    CallLong(0xC0CE91);
    /* C0CE90 rtl */
    Ret_RTL(); return;
}

static void L_C0D5BB(void)
{
    Cpu *c = g_cpu;
    (void)c;
    /* C0D5BB jsl */
    CallLong(0xC0D52B);
    /* C0D5BF lda */
    L_lda(16, ram16(0x7E5D10));
    /* C0D5C3 beq */
    if ((c->p & FZ)) goto LD5CD;
    /* C0D5C5 dec */
    L_acc(16, L_dec(16, L_a(16)));
    /* C0D5C6 beq */
    if ((c->p & FZ)) goto LD5CD;
    /* C0D5C8 sta */
    ram16_set(0x7E5D10, L_a(16));
    /* C0D5CC rtl */
    Ret_RTL(); return;
LD5CD:;
    /* C0D5CD lda */
    L_lda(16, 0x3);
    /* C0D5D0 sta */
    ram16_set(0x7E5D10, L_a(16));
    /* C0D5D4 lda */
    L_lda(16, ram16(0x7E5D0E));
    /* C0D5D8 bit */
    L_bit_imm(16, 0x4);
    /* C0D5DB bne */
    if (!(c->p & FZ)) goto LD62D;
    /* C0D5DD ora */
    L_ora(16, 0x4);
    /* C0D5E0 sta */
    ram16_set(0x7E5D0E, L_a(16));
LD5E4:;
    /* C0D5E4 lda */
    L_lda(16, ram16(0x7E5D12));
    /* C0D5E8 tax */
    L_tax(16, 16);
    /* C0D5E9 inc */
    L_acc(16, L_inc(16, L_a(16)));
    /* C0D5EA sta */
    ram16_set(0x7E5D12, L_a(16));
    /* C0D5EE sep */
    L_sep(0x20);
    /* C0D5F0 lda */
    L_lda(8, ReadLong8((0xC5E1C9 + c->x)));
    /* C0D5F4 rep */
    L_rep(0x20);
    /* C0D5F6 and */
    L_and(16, 0xFF);
    /* C0D5F9 sta */
    ram16_set(0x0040, L_a(16));
    /* C0D5FB cmp */
    L_cmp(16, L_a(16), 0xFF);
    /* C0D5FE bne */
    if (!(c->p & FZ)) goto LD60C;
LD600:;
    /* C0D600 lda */
    L_lda(16, ram16(0x7E5D0E));
    /* C0D604 ora */
    L_ora(16, 0x2);
    /* C0D607 sta */
    ram16_set(0x7E5D0E, L_a(16));
    /* C0D60B rtl */
    Ret_RTL(); return;
LD60C:;
    /* C0D60C cmp */
    L_cmp(16, L_a(16), 0xFE);
    /* C0D60F bne */
    if (!(c->p & FZ)) goto LD619;
    /* C0D611 lda */
    L_lda(16, ram16(0x001C68));
    /* C0D615 beq */
    if ((c->p & FZ)) goto LD600;
    /* C0D617 bra */
    goto LD5E4;
LD619:;
    /* C0D619 lda */
    L_lda(16, ram16(0x0040));
    /* C0D61B asl */
    L_acc(16, L_asl(16, L_a(16)));
    /* C0D61C tax */
    L_tax(16, 16);
    /* C0D61D lda */
    L_lda(16, ram16((0x7F0B10 + c->x)));
    /* C0D621 sta */
    ram16_set(0x7E5D16, L_a(16));
    /* C0D625 lda */
    L_lda(16, ram16((0x7F0D10 + c->x)));
    /* C0D629 sta */
    ram16_set(0x7E5D18, L_a(16));
LD62D:;
    /* C0D62D lda */
    L_lda(16, ram16(0x7E5D14));
    /* C0D631 asl */
    L_acc(16, L_asl(16, L_a(16)));
    /* C0D632 tax */
    L_tax(16, 16);
    /* C0D633 lda */
    L_lda(16, ReadLong16((0xC5E25A + c->x)));
    /* C0D637 bpl */
    if (!(c->p & FN)) goto LD64C;
    /* C0D639 lda */
    L_lda(16, 0x0);
    /* C0D63C sta */
    ram16_set(0x7E5D14, L_a(16));
    /* C0D640 lda */
    L_lda(16, ram16(0x7E5D0E));
    /* C0D644 and */
    L_and(16, 0xFFFB);
    /* C0D647 sta */
    ram16_set(0x7E5D0E, L_a(16));
    /* C0D64B rtl */
    Ret_RTL(); return;
LD64C:;
    /* C0D64C sta */
    ram16_set(0x0042, L_a(16));
    /* C0D64E jsl */
    CallLong(0xC0D7F3);
    /* C0D652 jsl */
    CallLong(0xC0D7CC);
    /* C0D656 lda */
    L_lda(16, ram16(0x7E5D16));
    /* C0D65A tax */
    L_tax(16, 16);
    /* C0D65B lda */
    L_lda(16, ram16((0x7FC000 + c->x)));
    /* C0D65F cmp */
    L_cmp(16, L_a(16), 0x4C);
    /* C0D662 beq */
    if ((c->p & FZ)) goto LD69E;
    /* C0D664 lda */
    L_lda(16, 0xC1);
    /* C0D667 sta */
    ram16_set((0x7FC000 + c->x), L_a(16));
    /* C0D66B sta */
    ram16_set((0x7FD000 + c->x), L_a(16));
    /* C0D66F lda */
    L_lda(16, 0x0);
    /* C0D672 sta */
    ram16_set((0x7F8000 + c->x), L_a(16));
    /* C0D676 lda */
    L_lda(16, ram16(0x7E5D18));
    /* C0D67A tax */
    L_tax(16, 16);
    /* C0D67B lda */
    L_lda(16, ram16(0x0042));
    /* C0D67D sta */
    ram16_set((0x7FA000 + c->x), L_a(16));
    /* C0D681 sta */
    ram16_set((0x7FB000 + c->x), L_a(16));
    /* C0D685 jsl */
    CallLong(0xC0D6A8);
    /* C0D689 lda */
    L_lda(16, ram16(0x7E5D14));
    /* C0D68D bne */
    if (!(c->p & FZ)) goto LD69A;
    /* C0D68F lda */
    L_lda(16, 0x72);
    /* C0D692 sta */
    ram16_set(0x0040, L_a(16));
    /* C0D694 stz */
    ram16_set(0x0042, 0);
    /* C0D696 jsl */
    CallLong(0xC3A4B5);
LD69A:;
    /* C0D69A jsl */
    CallLong(0xC10761);
LD69E:;
    /* C0D69E lda */
    L_lda(16, ram16(0x7E5D14));
    /* C0D6A2 inc */
    L_acc(16, L_inc(16, L_a(16)));
    /* C0D6A3 sta */
    ram16_set(0x7E5D14, L_a(16));
    /* C0D6A7 rtl */
    Ret_RTL(); return;
}



static void L_C0A834(void)
{
    Cpu *c = g_cpu;
    (void)c;
    /* C0A834 ldy */
    L_ldy(16, 0xC);
    /* C0A837 lda */
    L_lda(16, ReadLong16((dp_ptr(0x6A) + c->y)));
    /* C0A839 cmp */
    L_cmp(16, L_a(16), 0xFFF);
    /* C0A83C beq */
    if ((c->p & FZ)) goto LA83F;
    /* C0A83E rtl */
    Ret_RTL(); return;
LA83F:;
    /* C0A83F ldy */
    L_ldy(16, 0x6E);
    /* C0A842 lda */
    L_lda(16, ReadLong16((dp_ptr(0x6A) + c->y)));
    /* C0A844 and */
    L_and(16, 0xF00);
    /* C0A847 beq */
    if ((c->p & FZ)) goto LA84F;
    /* C0A849 jsl */
    CallLong(0xC0C2CE);
    /* C0A84D bra */
    goto LA876;
LA84F:;
    /* C0A84F lda */
    L_lda(16, 0x0);
    /* C0A852 ldy */
    L_ldy(16, 0x14);
    /* C0A855 sta */
    WriteLong16((dp_ptr(0x6A) + c->y), L_a(16));
    /* C0A857 iny */
    L_sety(16, L_in(16, L_y(16)));
    /* C0A858 iny */
    L_sety(16, L_in(16, L_y(16)));
    /* C0A859 sta */
    WriteLong16((dp_ptr(0x6A) + c->y), L_a(16));
    /* C0A85B ldy */
    L_ldy(16, 0x24);
    /* C0A85E sta */
    WriteLong16((dp_ptr(0x6A) + c->y), L_a(16));
    /* C0A860 iny */
    L_sety(16, L_in(16, L_y(16)));
    /* C0A861 iny */
    L_sety(16, L_in(16, L_y(16)));
    /* C0A862 sta */
    WriteLong16((dp_ptr(0x6A) + c->y), L_a(16));
    /* C0A864 ldy */
    L_ldy(16, 0x1C);
    /* C0A867 sta */
    WriteLong16((dp_ptr(0x6A) + c->y), L_a(16));
    /* C0A869 iny */
    L_sety(16, L_in(16, L_y(16)));
    /* C0A86A iny */
    L_sety(16, L_in(16, L_y(16)));
    /* C0A86B sta */
    WriteLong16((dp_ptr(0x6A) + c->y), L_a(16));
    /* C0A86D ldy */
    L_ldy(16, 0x2C);
    /* C0A870 sta */
    WriteLong16((dp_ptr(0x6A) + c->y), L_a(16));
    /* C0A872 iny */
    L_sety(16, L_in(16, L_y(16)));
    /* C0A873 iny */
    L_sety(16, L_in(16, L_y(16)));
    /* C0A874 sta */
    WriteLong16((dp_ptr(0x6A) + c->y), L_a(16));
LA876:;
    /* C0A876 ldy */
    L_ldy(16, 0x5E);
    /* C0A879 lda */
    L_lda(16, ReadLong16((dp_ptr(0x6A) + c->y)));
    /* C0A87B ldy */
    L_ldy(16, 0x6A);
    /* C0A87E sta */
    WriteLong16((dp_ptr(0x6A) + c->y), L_a(16));
    /* C0A880 ldy */
    L_ldy(16, 0x56);
    /* C0A883 lda */
    L_lda(16, ReadLong16((dp_ptr(0x6A) + c->y)));
    /* C0A885 ldy */
    L_ldy(16, 0x50);
    /* C0A888 sta */
    WriteLong16((dp_ptr(0x6A) + c->y), L_a(16));
    /* C0A88A ldy */
    L_ldy(16, 0x52);
    /* C0A88D lda */
    L_lda(16, ReadLong16((dp_ptr(0x6A) + c->y)));
    /* C0A88F and */
    L_and(16, 0xFF7A);
    /* C0A892 bit */
    L_bit_imm(16, 0x2);
    /* C0A895 beq */
    if ((c->p & FZ)) goto LA89A;
    /* C0A897 ora */
    L_ora(16, 0x4);
LA89A:;
    /* C0A89A sta */
    WriteLong16((dp_ptr(0x6A) + c->y), L_a(16));
    /* C0A89C ldy */
    L_ldy(16, 0xE);
    /* C0A89F lda */
    L_lda(16, ReadLong16((dp_ptr(0x6A) + c->y)));
    /* C0A8A1 ora */
    L_ora(16, 0x3000);
    /* C0A8A4 and */
    L_and(16, 0x3FFF);
    /* C0A8A7 sta */
    WriteLong16((dp_ptr(0x6A) + c->y), L_a(16));
    /* C0A8A9 ldy */
    L_ldy(16, 0x4);
    /* C0A8AC lda */
    L_lda(16, ReadLong16((dp_ptr(0x6A) + c->y)));
    /* C0A8AE bit */
    L_bit_imm(16, 0x1);
    /* C0A8B1 beq */
    if ((c->p & FZ)) goto LA8D2;
    /* C0A8B3 ldy */
    L_ldy(16, 0x6E);
    /* C0A8B6 lda */
    L_lda(16, ReadLong16((dp_ptr(0x6A) + c->y)));
    /* C0A8B8 and */
    L_and(16, 0xF0FF);
    /* C0A8BB sta */
    WriteLong16((dp_ptr(0x6A) + c->y), L_a(16));
    /* C0A8BD jsl */
    CallLong(0xC05F25);
    /* C0A8C1 ldy */
    L_ldy(16, 0x6E);
    /* C0A8C4 ora */
    L_ora(16, ReadLong16((dp_ptr(0x6A) + c->y)));
    /* C0A8C6 sta */
    WriteLong16((dp_ptr(0x6A) + c->y), L_a(16));
    /* C0A8C8 ldy */
    L_ldy(16, 0xBE);
    /* C0A8CB lda */
    L_lda(16, ReadLong16((dp_ptr(0x6A) + c->y)));
    /* C0A8CD and */
    L_and(16, 0x7FFF);
    /* C0A8D0 sta */
    WriteLong16((dp_ptr(0x6A) + c->y), L_a(16));
LA8D2:;
    /* C0A8D2 rtl */
    Ret_RTL(); return;
}

static void L_C0AFAF(void)
{
    Cpu *c = g_cpu;
    (void)c;
    /* C0AFAF jsl */
    CallLong(0xC0AF76);
    /* C0AFB3 ldy */
    L_ldy(16, 0xFF);
    /* C0AFB6 sep */
    L_sep(0x20);
    /* C0AFB8 lda */
    L_lda(8, ReadLong8((dp_ptr(0x6A) + c->y)));
    /* C0AFBA bne */
    if (!(c->p & FZ)) goto LAFC0;
LAFBC:;
    /* C0AFBC clc */
    c->p &= ~FC;
    /* C0AFBD rep */
    L_rep(0x20);
    /* C0AFBF rtl */
    Ret_RTL(); return;
LAFC0:;
    /* C0AFC0 rep */
    L_rep(0x20);
    /* C0AFC2 ldy */
    L_ldy(16, 0xA8);
    /* C0AFC5 lda */
    L_lda(16, ReadLong16((dp_ptr(0x6A) + c->y)));
    /* C0AFC7 sta */
    ram16_set(0x0050, L_a(16));
    /* C0AFC9 ldy */
    L_ldy(16, 0x6E);
    /* C0AFCC lda */
    L_lda(16, ReadLong16((dp_ptr(0x6A) + c->y)));
    /* C0AFCE sep */
    L_sep(0x20);
    /* C0AFD0 xba */
    L_xba();
    /* C0AFD1 rep */
    L_rep(0x20);
    /* C0AFD3 and */
    L_and(16, 0xF);
    /* C0AFD6 asl */
    L_acc(16, L_asl(16, L_a(16)));
    /* C0AFD7 cmp */
    L_cmp(16, L_a(16), 0x2);
    /* C0AFDA bne */
    if (!(c->p & FZ)) goto LAFE3;
    /* C0AFDC lda */
    L_lda(16, 0x2);
    /* C0AFDF sta */
    ram16_set(0x0052, L_a(16));
    /* C0AFE1 bra */
    goto LB005;
LAFE3:;
    /* C0AFE3 cmp */
    L_cmp(16, L_a(16), 0x4);
    /* C0AFE6 bne */
    if (!(c->p & FZ)) goto LAFEF;
    /* C0AFE8 lda */
    L_lda(16, 0xFFFE);
    /* C0AFEB sta */
    ram16_set(0x0052, L_a(16));
    /* C0AFED bra */
    goto LB005;
LAFEF:;
    /* C0AFEF cmp */
    L_cmp(16, L_a(16), 0x8);
    /* C0AFF2 bne */
    if (!(c->p & FZ)) goto LAFFB;
    /* C0AFF4 lda */
    L_lda(16, 0x80);
    /* C0AFF7 sta */
    ram16_set(0x0052, L_a(16));
    /* C0AFF9 bra */
    goto LB005;
LAFFB:;
    /* C0AFFB cmp */
    L_cmp(16, L_a(16), 0x10);
    /* C0AFFE bne */
    if (!(c->p & FZ)) goto LAFBC;
    /* C0B000 lda */
    L_lda(16, 0xFF80);
    /* C0B003 sta */
    ram16_set(0x0052, L_a(16));
LB005:;
    /* C0B005 jsl */
    CallLong(0xC0B1F8);
    /* C0B009 bcc */
    if (!(c->p & FC)) goto LAFBC;
    /* C0B00B jsl */
    CallLong(0xC0B155);
    /* C0B00F bcc */
    if (!(c->p & FC)) goto LAFBC;
    /* C0B011 lda */
    L_lda(16, ReadLong16(dp_ptr(0x82)));
    /* C0B013 ora */
    L_ora(16, 0x1000);
    /* C0B016 sta */
    WriteLong16(dp_ptr(0x82), L_a(16));
    /* C0B018 ldy */
    L_ldy(16, 0xA);
    /* C0B01B lda */
    L_lda(16, ReadLong16((dp_ptr(0x82) + c->y)));
    /* C0B01D sta */
    ram16_set(0x7E5C0E, L_a(16));
    /* C0B021 jsl */
    CallLong(0xC0E303);
    /* C0B025 sep */
    L_sep(0x20);
    /* C0B027 lda */
    L_lda(8, 0x51);
    /* C0B029 sta */
    ram8_set(0x0070, L_a(8));
    /* C0B02B lda */
    L_lda(8, 0x1);
    /* C0B02D sta */
    ram8_set(0x0071, L_a(8));
    /* C0B02F lda */
    L_lda(8, 0xC2);
    /* C0B031 sta */
    ram8_set(0x0072, L_a(8));
    /* C0B033 rep */
    L_rep(0x20);
    /* C0B035 jsl */
    CallLong(0xC02F1B);
    /* C0B039 bcc */
    if (!(c->p & FC)) goto LB03F;
    /* C0B03B clc */
    c->p &= ~FC;
    /* C0B03C rep */
    L_rep(0x20);
    /* C0B03E rtl */
    Ret_RTL(); return;
LB03F:;
    /* C0B03F jsl */
    CallLong(0xC02196);
    /* C0B043 jsl */
    CallLong(0xC02F0A);
    /* C0B047 lda */
    L_lda(16, ram16(0x0052));
    /* C0B049 ldy */
    L_ldy(16, 0x46);
    /* C0B04C sta */
    WriteLong16((dp_ptr(0x73) + c->y), L_a(16));
    /* C0B04E ldy */
    L_ldy(16, 0xA);
    /* C0B051 lda */
    L_lda(16, ReadLong16((dp_ptr(0x82) + c->y)));
    /* C0B053 ldy */
    L_ldy(16, 0xA8);
    /* C0B056 sta */
    WriteLong16((dp_ptr(0x73) + c->y), L_a(16));
    /* C0B058 lda */
    L_lda(16, ram16(0x7E5C0E));
    /* C0B05C jsl */
    CallLong(0xC0EE1C);
    /* C0B060 lda */
    L_lda(16, ram16(0x0042));
    /* C0B062 ldy */
    L_ldy(16, 0x10);
    /* C0B065 sta */
    WriteLong16((dp_ptr(0x73) + c->y), L_a(16));
    /* C0B067 lda */
    L_lda(16, ram16(0x0044));
    /* C0B069 ldy */
    L_ldy(16, 0x18);
    /* C0B06C and */
    L_and(16, ram16(0x7E5D3C));
    /* C0B070 sta */
    WriteLong16((dp_ptr(0x73) + c->y), L_a(16));
    /* C0B072 lda */
    L_lda(16, ram16(0x0082));
    /* C0B074 ldy */
    L_ldy(16, 0x40);
    /* C0B077 sta */
    WriteLong16((dp_ptr(0x73) + c->y), L_a(16));
    /* C0B079 sep */
    L_sep(0x20);
    /* C0B07B ldy */
    L_ldy(16, 0x6);
    /* C0B07E lda */
    L_lda(8, ReadLong8((dp_ptr(0x82) + c->y)));
    /* C0B080 rep */
    L_rep(0x20);
    /* C0B082 and */
    L_and(16, 0xF);
    /* C0B085 ldy */
    L_ldy(16, 0x6);
    /* C0B088 sta */
    WriteLong16((dp_ptr(0x73) + c->y), L_a(16));
    /* C0B08A ldy */
    L_ldy(16, 0x52);
    /* C0B08D lda */
    L_lda(16, 0x20);
    /* C0B090 sta */
    WriteLong16((dp_ptr(0x73) + c->y), L_a(16));
    /* C0B092 lda */
    L_lda(16, 0x8000);
    /* C0B095 ldy */
    L_ldy(16, 0xC0);
    /* C0B098 sta */
    WriteLong16((dp_ptr(0x73) + c->y), L_a(16));
    /* C0B09A lda */
    L_lda(16, 0x0);
    /* C0B09D ldy */
    L_ldy(16, 0x14);
    /* C0B0A0 sta */
    WriteLong16((dp_ptr(0x73) + c->y), L_a(16));
    /* C0B0A2 ldy */
    L_ldy(16, 0x16);
    /* C0B0A5 sta */
    WriteLong16((dp_ptr(0x73) + c->y), L_a(16));
    /* C0B0A7 ldy */
    L_ldy(16, 0x24);
    /* C0B0AA sta */
    WriteLong16((dp_ptr(0x73) + c->y), L_a(16));
    /* C0B0AC ldy */
    L_ldy(16, 0x26);
    /* C0B0AF sta */
    WriteLong16((dp_ptr(0x73) + c->y), L_a(16));
    /* C0B0B1 ldy */
    L_ldy(16, 0x1C);
    /* C0B0B4 sta */
    WriteLong16((dp_ptr(0x73) + c->y), L_a(16));
    /* C0B0B6 ldy */
    L_ldy(16, 0x1E);
    /* C0B0B9 sta */
    WriteLong16((dp_ptr(0x73) + c->y), L_a(16));
    /* C0B0BB ldy */
    L_ldy(16, 0x2C);
    /* C0B0BE sta */
    WriteLong16((dp_ptr(0x73) + c->y), L_a(16));
    /* C0B0C0 ldy */
    L_ldy(16, 0x2E);
    /* C0B0C3 sta */
    WriteLong16((dp_ptr(0x73) + c->y), L_a(16));
    /* C0B0C5 ldy */
    L_ldy(16, 0x2);
    /* C0B0C8 sta */
    WriteLong16((dp_ptr(0x73) + c->y), L_a(16));
    /* C0B0CA ldy */
    L_ldy(16, 0x6E);
    /* C0B0CD lda */
    L_lda(16, ReadLong16((dp_ptr(0x6A) + c->y)));
    /* C0B0CF sep */
    L_sep(0x20);
    /* C0B0D1 xba */
    L_xba();
    /* C0B0D2 rep */
    L_rep(0x20);
    /* C0B0D4 and */
    L_and(16, 0xF);
    /* C0B0D7 asl */
    L_acc(16, L_asl(16, L_a(16)));
    /* C0B0D8 ldy */
    L_ldy(16, 0x5E);
    /* C0B0DB sta */
    WriteLong16((dp_ptr(0x73) + c->y), L_a(16));
    /* C0B0DD tax */
    L_tax(16, 16);
    /* C0B0DE tay */
    L_tay(16, 16);
    /* C0B0DF lda */
    L_lda(16, ReadLong16((0xC5FAE7 + c->x)));
    /* C0B0E3 ora */
    L_ora(16, ReadLong16(dp_ptr(0x73)));
    /* C0B0E5 sta */
    WriteLong16(dp_ptr(0x73), L_a(16));
    /* C0B0E7 lda */
    L_lda(16, ReadLong16(dp_ptr(0x6A)));
    /* C0B0E9 and */
    L_and(16, 0xF);
    /* C0B0EC ora */
    L_ora(16, ReadLong16(dp_ptr(0x73)));
    /* C0B0EE sta */
    WriteLong16(dp_ptr(0x73), L_a(16));
    /* C0B0F0 ldy */
    L_ldy(16, 0x6E);
    /* C0B0F3 lda */
    L_lda(16, ReadLong16((dp_ptr(0x6A) + c->y)));
    /* C0B0F5 sep */
    L_sep(0x20);
    /* C0B0F7 xba */
    L_xba();
    /* C0B0F8 rep */
    L_rep(0x20);
    /* C0B0FA and */
    L_and(16, 0xF);
    /* C0B0FD asl */
    L_acc(16, L_asl(16, L_a(16)));
    /* C0B0FE cmp */
    L_cmp(16, L_a(16), 0x6);
    /* C0B101 bcc */
    if (!(c->p & FC)) goto LB10D;
    /* C0B103 lda */
    L_lda(16, 0x2);
    /* C0B106 ldy */
    L_ldy(16, 0x1C);
    /* C0B109 sta */
    WriteLong16((dp_ptr(0x73) + c->y), L_a(16));
    /* C0B10B bra */
    goto LB115;
LB10D:;
    /* C0B10D lda */
    L_lda(16, 0x2);
    /* C0B110 ldy */
    L_ldy(16, 0x14);
    /* C0B113 sta */
    WriteLong16((dp_ptr(0x73) + c->y), L_a(16));
LB115:;
    /* C0B115 lda */
    L_lda(16, ReadLong16(dp_ptr(0x82)));
    /* C0B117 and */
    L_and(16, 0x1F);
    /* C0B11A ldy */
    L_ldy(16, 0x42);
    /* C0B11D sep */
    L_sep(0x20);
    /* C0B11F sta */
    WriteLong8((dp_ptr(0x73) + c->y), L_a(8));
    /* C0B121 rep */
    L_rep(0x20);
    /* C0B123 asl */
    L_acc(16, L_asl(16, L_a(16)));
    /* C0B124 tax */
    L_tax(16, 16);
    /* C0B125 lda */
    L_lda(16, ReadLong16((0xC5FC29 + c->x)));
    /* C0B129 ldy */
    L_ldy(16, 0x6A);
    /* C0B12C sta */
    WriteLong16((dp_ptr(0x73) + c->y), L_a(16));
    /* C0B12E lda */
    L_lda(16, 0x0);
    /* C0B131 ldy */
    L_ldy(16, 0x8);
    /* C0B134 sta */
    WriteLong16((dp_ptr(0x73) + c->y), L_a(16));
    /* C0B136 ldy */
    L_ldy(16, 0xA);
    /* C0B139 lda */
    L_lda(16, ReadLong16((dp_ptr(0x82) + c->y)));
    /* C0B13B sta */
    ram16_set(0x0042, L_a(16));
    /* C0B13D ldy */
    L_ldy(16, 0x2);
    /* C0B140 lda */
    L_lda(16, ReadLong16((dp_ptr(0x82) + c->y)));
    /* C0B142 sta */
    ram16_set(0x0044, L_a(16));
    /* C0B144 jsl */
    CallLong(0xC0DDF7);
    /* C0B148 lda */
    L_lda(16, 0x44);
    /* C0B14B sta */
    ram16_set(0x0040, L_a(16));
    /* C0B14D stz */
    ram16_set(0x0042, 0);
    /* C0B14F jsl */
    CallLong(0xC3A4B5);
    /* C0B153 sec */
    c->p |= FC;
    /* C0B154 rtl */
    Ret_RTL(); return;
}

static void L_C0B951(void)
{
    Cpu *c = g_cpu;
    (void)c;
    /* C0B951 lda */
    L_lda(16, ram16(0x7E5C2A));
    /* C0B955 ldy */
    L_ldy(16, 0x12);
    /* C0B958 sta */
    WriteLong16((dp_ptr(0x6A) + c->y), L_a(16));
    /* C0B95A lda */
    L_lda(16, ram16(0x7E5C2C));
    /* C0B95E ldy */
    L_ldy(16, 0x10);
    /* C0B961 sta */
    WriteLong16((dp_ptr(0x6A) + c->y), L_a(16));
    /* C0B963 rtl */
    Ret_RTL(); return;
}

static void L_C0B968(void)
{
    Cpu *c = g_cpu;
    (void)c;
    /* C0B968 lda */
    L_lda(16, ram16(0x7E5C2E));
    /* C0B96C ldy */
    L_ldy(16, 0x1A);
    /* C0B96F sta */
    WriteLong16((dp_ptr(0x6A) + c->y), L_a(16));
    /* C0B971 lda */
    L_lda(16, ram16(0x7E5C30));
    /* C0B975 ldy */
    L_ldy(16, 0x18);
    /* C0B978 sta */
    WriteLong16((dp_ptr(0x6A) + c->y), L_a(16));
    /* C0B97A rtl */
    Ret_RTL(); return;
}

static void L_C0C67F(void)
{
    Cpu *c = g_cpu;
    (void)c;
    /* C0C67F lda */
    L_lda(16, ram16(0x006A));
    /* C0C681 cmp */
    L_cmp(16, L_a(16), 0x8000);
    /* C0C684 bne */
    if (!(c->p & FZ)) goto LC688;
LC686:;
    /* C0C686 clc */
    c->p &= ~FC;
    /* C0C687 rtl */
    Ret_RTL(); return;
LC688:;
    /* C0C688 lda */
    L_lda(16, ram16(0x7E8000));
    /* C0C68C bit */
    L_bit_imm(16, 0x800);
    /* C0C68F bne */
    if (!(c->p & FZ)) goto LC686;
    /* C0C691 lda */
    L_lda(16, ram16(0x7E8004));
    /* C0C695 bit */
    L_bit_imm(16, 0x1);
    /* C0C698 bne */
    if (!(c->p & FZ)) goto LC686;
    /* C0C69A ldy */
    L_ldy(16, 0x10);
    /* C0C69D lda */
    L_lda(16, ReadLong16((dp_ptr(0x6A) + c->y)));
    /* C0C69F and */
    L_and(16, 0xF8);
    /* C0C6A2 sta */
    ram16_set(0x0040, L_a(16));
    /* C0C6A4 lda */
    L_lda(16, ram16(0x7E8010));
    /* C0C6A8 and */
    L_and(16, 0xF8);
    /* C0C6AB cmp */
    L_cmp(16, L_a(16), ram16(0x0040));
    /* C0C6AD bne */
    if (!(c->p & FZ)) goto LC6C8;
    /* C0C6AF ldx */
    L_ldx(16, 0x800);
    /* C0C6B2 ldy */
    L_ldy(16, 0x18);
    /* C0C6B5 lda */
    L_lda(16, ReadLong16((dp_ptr(0x6A) + c->y)));
    /* C0C6B7 cmp */
    L_cmp(16, L_a(16), ram16(0x7E8018));
    /* C0C6BB bcs */
    if ((c->p & FC)) goto LC6C0;
    /* C0C6BD ldx */
    L_ldx(16, 0x400);
LC6C0:;
    /* C0C6C0 ldy */
    L_ldy(16, 0x6E);
    /* C0C6C3 txa */
    L_txa(16, 16);
    /* C0C6C4 sta */
    WriteLong16((dp_ptr(0x6A) + c->y), L_a(16));
    /* C0C6C6 sec */
    c->p |= FC;
    /* C0C6C7 rtl */
    Ret_RTL(); return;
LC6C8:;
    /* C0C6C8 ldy */
    L_ldy(16, 0x18);
    /* C0C6CB lda */
    L_lda(16, ReadLong16((dp_ptr(0x6A) + c->y)));
    /* C0C6CD and */
    L_and(16, 0xF8);
    /* C0C6D0 sta */
    ram16_set(0x0040, L_a(16));
    /* C0C6D2 lda */
    L_lda(16, ram16(0x7E8018));
    /* C0C6D6 and */
    L_and(16, 0xF8);
    /* C0C6D9 cmp */
    L_cmp(16, L_a(16), ram16(0x0040));
    /* C0C6DB bne */
    if (!(c->p & FZ)) goto LC686;
    /* C0C6DD ldx */
    L_ldx(16, 0x200);
    /* C0C6E0 ldy */
    L_ldy(16, 0x10);
    /* C0C6E3 lda */
    L_lda(16, ReadLong16((dp_ptr(0x6A) + c->y)));
    /* C0C6E5 cmp */
    L_cmp(16, L_a(16), ram16(0x7E8010));
    /* C0C6E9 bcs */
    if ((c->p & FC)) goto LC6EE;
    /* C0C6EB ldx */
    L_ldx(16, 0x100);
LC6EE:;
    /* C0C6EE bra */
    goto LC6C0;
}

static void L_C0C6F0(void)
{
    Cpu *c = g_cpu;
    (void)c;
    /* C0C6F0 lda */
    L_lda(16, ram16(0x006A));
    /* C0C6F2 cmp */
    L_cmp(16, L_a(16), 0x8100);
    /* C0C6F5 bne */
    if (!(c->p & FZ)) goto LC6F9;
LC6F7:;
    /* C0C6F7 clc */
    c->p &= ~FC;
    /* C0C6F8 rtl */
    Ret_RTL(); return;
LC6F9:;
    /* C0C6F9 lda */
    L_lda(16, ram16(0x7E8100));
    /* C0C6FD bit */
    L_bit_imm(16, 0x800);
    /* C0C700 bne */
    if (!(c->p & FZ)) goto LC6F7;
    /* C0C702 lda */
    L_lda(16, ram16(0x7E8104));
    /* C0C706 bit */
    L_bit_imm(16, 0x1);
    /* C0C709 bne */
    if (!(c->p & FZ)) goto LC6F7;
    /* C0C70B ldy */
    L_ldy(16, 0x10);
    /* C0C70E lda */
    L_lda(16, ReadLong16((dp_ptr(0x6A) + c->y)));
    /* C0C710 and */
    L_and(16, 0xF8);
    /* C0C713 sta */
    ram16_set(0x0040, L_a(16));
    /* C0C715 lda */
    L_lda(16, ram16(0x7E8110));
    /* C0C719 and */
    L_and(16, 0xF8);
    /* C0C71C cmp */
    L_cmp(16, L_a(16), ram16(0x0040));
    /* C0C71E bne */
    if (!(c->p & FZ)) goto LC739;
    /* C0C720 ldx */
    L_ldx(16, 0x800);
    /* C0C723 ldy */
    L_ldy(16, 0x18);
    /* C0C726 lda */
    L_lda(16, ReadLong16((dp_ptr(0x6A) + c->y)));
    /* C0C728 cmp */
    L_cmp(16, L_a(16), ram16(0x7E8118));
    /* C0C72C bcs */
    if ((c->p & FC)) goto LC731;
    /* C0C72E ldx */
    L_ldx(16, 0x400);
LC731:;
    /* C0C731 ldy */
    L_ldy(16, 0x6E);
    /* C0C734 txa */
    L_txa(16, 16);
    /* C0C735 sta */
    WriteLong16((dp_ptr(0x6A) + c->y), L_a(16));
    /* C0C737 sec */
    c->p |= FC;
    /* C0C738 rtl */
    Ret_RTL(); return;
LC739:;
    /* C0C739 ldy */
    L_ldy(16, 0x18);
    /* C0C73C lda */
    L_lda(16, ReadLong16((dp_ptr(0x6A) + c->y)));
    /* C0C73E and */
    L_and(16, 0xF8);
    /* C0C741 sta */
    ram16_set(0x0040, L_a(16));
    /* C0C743 lda */
    L_lda(16, ram16(0x7E8118));
    /* C0C747 and */
    L_and(16, 0xF8);
    /* C0C74A cmp */
    L_cmp(16, L_a(16), ram16(0x0040));
    /* C0C74C bne */
    if (!(c->p & FZ)) goto LC6F7;
    /* C0C74E ldx */
    L_ldx(16, 0x200);
    /* C0C751 ldy */
    L_ldy(16, 0x10);
    /* C0C754 lda */
    L_lda(16, ReadLong16((dp_ptr(0x6A) + c->y)));
    /* C0C756 cmp */
    L_cmp(16, L_a(16), ram16(0x7E8110));
    /* C0C75A bcs */
    if ((c->p & FC)) goto LC75F;
    /* C0C75C ldx */
    L_ldx(16, 0x100);
LC75F:;
    /* C0C75F bra */
    goto LC731;
}

static void L_C0C761(void)
{
    Cpu *c = g_cpu;
    (void)c;
    /* C0C761 lda */
    L_lda(16, ram16(0x006A));
    /* C0C763 cmp */
    L_cmp(16, L_a(16), 0x8200);
    /* C0C766 bne */
    if (!(c->p & FZ)) goto LC76A;
LC768:;
    /* C0C768 clc */
    c->p &= ~FC;
    /* C0C769 rtl */
    Ret_RTL(); return;
LC76A:;
    /* C0C76A lda */
    L_lda(16, ram16(0x7E8200));
    /* C0C76E bit */
    L_bit_imm(16, 0x800);
    /* C0C771 bne */
    if (!(c->p & FZ)) goto LC768;
    /* C0C773 lda */
    L_lda(16, ram16(0x7E8204));
    /* C0C777 bit */
    L_bit_imm(16, 0x1);
    /* C0C77A bne */
    if (!(c->p & FZ)) goto LC768;
    /* C0C77C ldy */
    L_ldy(16, 0x10);
    /* C0C77F lda */
    L_lda(16, ReadLong16((dp_ptr(0x6A) + c->y)));
    /* C0C781 and */
    L_and(16, 0xF8);
    /* C0C784 sta */
    ram16_set(0x0040, L_a(16));
    /* C0C786 lda */
    L_lda(16, ram16(0x7E8210));
    /* C0C78A and */
    L_and(16, 0xF8);
    /* C0C78D cmp */
    L_cmp(16, L_a(16), ram16(0x0040));
    /* C0C78F bne */
    if (!(c->p & FZ)) goto LC7AA;
    /* C0C791 ldx */
    L_ldx(16, 0x800);
    /* C0C794 ldy */
    L_ldy(16, 0x18);
    /* C0C797 lda */
    L_lda(16, ReadLong16((dp_ptr(0x6A) + c->y)));
    /* C0C799 cmp */
    L_cmp(16, L_a(16), ram16(0x7E8218));
    /* C0C79D bcs */
    if ((c->p & FC)) goto LC7A2;
    /* C0C79F ldx */
    L_ldx(16, 0x400);
LC7A2:;
    /* C0C7A2 ldy */
    L_ldy(16, 0x6E);
    /* C0C7A5 txa */
    L_txa(16, 16);
    /* C0C7A6 sta */
    WriteLong16((dp_ptr(0x6A) + c->y), L_a(16));
    /* C0C7A8 sec */
    c->p |= FC;
    /* C0C7A9 rtl */
    Ret_RTL(); return;
LC7AA:;
    /* C0C7AA ldy */
    L_ldy(16, 0x18);
    /* C0C7AD lda */
    L_lda(16, ReadLong16((dp_ptr(0x6A) + c->y)));
    /* C0C7AF and */
    L_and(16, 0xF8);
    /* C0C7B2 sta */
    ram16_set(0x0040, L_a(16));
    /* C0C7B4 lda */
    L_lda(16, ram16(0x7E8218));
    /* C0C7B8 and */
    L_and(16, 0xF8);
    /* C0C7BB cmp */
    L_cmp(16, L_a(16), ram16(0x0040));
    /* C0C7BD bne */
    if (!(c->p & FZ)) goto LC768;
    /* C0C7BF ldx */
    L_ldx(16, 0x200);
    /* C0C7C2 ldy */
    L_ldy(16, 0x10);
    /* C0C7C5 lda */
    L_lda(16, ReadLong16((dp_ptr(0x6A) + c->y)));
    /* C0C7C7 cmp */
    L_cmp(16, L_a(16), ram16(0x7E8210));
    /* C0C7CB bcs */
    if ((c->p & FC)) goto LC7D0;
    /* C0C7CD ldx */
    L_ldx(16, 0x100);
LC7D0:;
    /* C0C7D0 bra */
    goto LC7A2;
}

static void L_C0C7D2(void)
{
    Cpu *c = g_cpu;
    (void)c;
    /* C0C7D2 lda */
    L_lda(16, ram16(0x006A));
    /* C0C7D4 cmp */
    L_cmp(16, L_a(16), 0x8300);
    /* C0C7D7 bne */
    if (!(c->p & FZ)) goto LC7DB;
LC7D9:;
    /* C0C7D9 clc */
    c->p &= ~FC;
    /* C0C7DA rtl */
    Ret_RTL(); return;
LC7DB:;
    /* C0C7DB lda */
    L_lda(16, ram16(0x7E8300));
    /* C0C7DF bit */
    L_bit_imm(16, 0x800);
    /* C0C7E2 bne */
    if (!(c->p & FZ)) goto LC7D9;
    /* C0C7E4 lda */
    L_lda(16, ram16(0x7E8304));
    /* C0C7E8 bit */
    L_bit_imm(16, 0x1);
    /* C0C7EB bne */
    if (!(c->p & FZ)) goto LC7D9;
    /* C0C7ED ldy */
    L_ldy(16, 0x10);
    /* C0C7F0 lda */
    L_lda(16, ReadLong16((dp_ptr(0x6A) + c->y)));
    /* C0C7F2 and */
    L_and(16, 0xF8);
    /* C0C7F5 sta */
    ram16_set(0x0040, L_a(16));
    /* C0C7F7 lda */
    L_lda(16, ram16(0x7E8310));
    /* C0C7FB and */
    L_and(16, 0xF8);
    /* C0C7FE cmp */
    L_cmp(16, L_a(16), ram16(0x0040));
    /* C0C800 bne */
    if (!(c->p & FZ)) goto LC81B;
    /* C0C802 ldx */
    L_ldx(16, 0x800);
    /* C0C805 ldy */
    L_ldy(16, 0x18);
    /* C0C808 lda */
    L_lda(16, ReadLong16((dp_ptr(0x6A) + c->y)));
    /* C0C80A cmp */
    L_cmp(16, L_a(16), ram16(0x7E8318));
    /* C0C80E bcs */
    if ((c->p & FC)) goto LC813;
    /* C0C810 ldx */
    L_ldx(16, 0x400);
LC813:;
    /* C0C813 ldy */
    L_ldy(16, 0x6E);
    /* C0C816 txa */
    L_txa(16, 16);
    /* C0C817 sta */
    WriteLong16((dp_ptr(0x6A) + c->y), L_a(16));
    /* C0C819 sec */
    c->p |= FC;
    /* C0C81A rtl */
    Ret_RTL(); return;
LC81B:;
    /* C0C81B ldy */
    L_ldy(16, 0x18);
    /* C0C81E lda */
    L_lda(16, ReadLong16((dp_ptr(0x6A) + c->y)));
    /* C0C820 and */
    L_and(16, 0xF8);
    /* C0C823 sta */
    ram16_set(0x0040, L_a(16));
    /* C0C825 lda */
    L_lda(16, ram16(0x7E8318));
    /* C0C829 and */
    L_and(16, 0xF8);
    /* C0C82C cmp */
    L_cmp(16, L_a(16), ram16(0x0040));
    /* C0C82E bne */
    if (!(c->p & FZ)) goto LC7D9;
    /* C0C830 ldx */
    L_ldx(16, 0x200);
    /* C0C833 ldy */
    L_ldy(16, 0x10);
    /* C0C836 lda */
    L_lda(16, ReadLong16((dp_ptr(0x6A) + c->y)));
    /* C0C838 cmp */
    L_cmp(16, L_a(16), ram16(0x7E8310));
    /* C0C83C bcs */
    if ((c->p & FC)) goto LC841;
    /* C0C83E ldx */
    L_ldx(16, 0x100);
LC841:;
    /* C0C841 bra */
    goto LC813;
}

static void L_C0CA11(void)
{
    Cpu *c = g_cpu;
    (void)c;
    /* C0CA11 jsl */
    CallLong(0xC0CA75);
    /* C0CA15 jsl */
    CallLong(0xC0CA26);
    /* C0CA19 ldx */
    L_ldx(16, ram16(0x0052));
    /* C0CA1B lda */
    L_lda(16, ram16(0x0054));
    /* C0CA1D cmp */
    L_cmp(16, L_a(16), ram16(0x0056));
    /* C0CA1F bcc */
    if (!(c->p & FC)) goto LCA23;
    /* C0CA21 ldx */
    L_ldx(16, ram16(0x0058));
LCA23:;
    /* C0CA23 stx */
    ram16_set(0x0058, L_x(16));
    /* C0CA25 rtl */
    Ret_RTL(); return;
}

static void L_C0CAC4(void)
{
    Cpu *c = g_cpu;
    (void)c;
    /* C0CAC4 lda */
    L_lda(16, 0x100);
    /* C0CAC7 sta */
    WriteLong16(dp_ptr(0x97), L_a(16));
    /* C0CAC9 lda */
    L_lda(16, ram16(0x7E5DBA));
    /* C0CACD ldy */
    L_ldy(16, 0x2);
    /* C0CAD0 sta */
    WriteLong16((dp_ptr(0x97) + c->y), L_a(16));
    /* C0CAD2 ldx */
    L_ldx(16, 0x800);
    /* C0CAD5 lda */
    L_lda(16, ram16(0x7E5DB8));
    /* C0CAD9 bit */
    L_bit_imm(16, 0x2);
    /* C0CADC beq */
    if ((c->p & FZ)) goto LCAFD;
    /* C0CADE bit */
    L_bit_imm(16, 0x1);
    /* C0CAE1 beq */
    if ((c->p & FZ)) goto LCAE6;
    /* C0CAE3 ldx */
    L_ldx(16, 0x400);
LCAE6:;
    /* C0CAE6 txa */
    L_txa(16, 16);
    /* C0CAE7 ldy */
    L_ldy(16, 0x4);
    /* C0CAEA sta */
    WriteLong16((dp_ptr(0x97) + c->y), L_a(16));
    /* C0CAEC ldy */
    L_ldy(16, 0x6);
    /* C0CAEF lda */
    L_lda(16, 0x1);
    /* C0CAF2 sta */
    WriteLong16((dp_ptr(0x97) + c->y), L_a(16));
    /* C0CAF4 ldy */
    L_ldy(16, 0x8);
    /* C0CAF7 lda */
    L_lda(16, 0xFFFF);
    /* C0CAFA sta */
    WriteLong16((dp_ptr(0x97) + c->y), L_a(16));
    /* C0CAFC rtl */
    Ret_RTL(); return;
LCAFD:;
    /* C0CAFD ldy */
    L_ldy(16, 0x4);
    /* C0CB00 lda */
    L_lda(16, 0xFFFF);
    /* C0CB03 sta */
    WriteLong16((dp_ptr(0x97) + c->y), L_a(16));
    /* C0CB05 rtl */
    Ret_RTL(); return;
}

static void L_C0CB06(void)
{
    Cpu *c = g_cpu;
    (void)c;
    /* C0CB06 lda */
    L_lda(16, 0x200);
    /* C0CB09 sta */
    WriteLong16(dp_ptr(0x97), L_a(16));
    /* C0CB0B lda */
    L_lda(16, ram16(0x7E5DBE));
    /* C0CB0F ldy */
    L_ldy(16, 0x2);
    /* C0CB12 sta */
    WriteLong16((dp_ptr(0x97) + c->y), L_a(16));
    /* C0CB14 ldx */
    L_ldx(16, 0x800);
    /* C0CB17 lda */
    L_lda(16, ram16(0x7E5DBC));
    /* C0CB1B bit */
    L_bit_imm(16, 0x2);
    /* C0CB1E beq */
    if ((c->p & FZ)) goto LCB3F;
    /* C0CB20 bit */
    L_bit_imm(16, 0x1);
    /* C0CB23 beq */
    if ((c->p & FZ)) goto LCB28;
    /* C0CB25 ldx */
    L_ldx(16, 0x400);
LCB28:;
    /* C0CB28 txa */
    L_txa(16, 16);
    /* C0CB29 ldy */
    L_ldy(16, 0x4);
    /* C0CB2C sta */
    WriteLong16((dp_ptr(0x97) + c->y), L_a(16));
    /* C0CB2E ldy */
    L_ldy(16, 0x6);
    /* C0CB31 lda */
    L_lda(16, 0x1);
    /* C0CB34 sta */
    WriteLong16((dp_ptr(0x97) + c->y), L_a(16));
    /* C0CB36 ldy */
    L_ldy(16, 0x8);
    /* C0CB39 lda */
    L_lda(16, 0xFFFF);
    /* C0CB3C sta */
    WriteLong16((dp_ptr(0x97) + c->y), L_a(16));
    /* C0CB3E rtl */
    Ret_RTL(); return;
LCB3F:;
    /* C0CB3F ldy */
    L_ldy(16, 0x4);
    /* C0CB42 lda */
    L_lda(16, 0xFFFF);
    /* C0CB45 sta */
    WriteLong16((dp_ptr(0x97) + c->y), L_a(16));
    /* C0CB47 rtl */
    Ret_RTL(); return;
}

static void L_C0CB48(void)
{
    Cpu *c = g_cpu;
    (void)c;
    /* C0CB48 lda */
    L_lda(16, 0x400);
    /* C0CB4B sta */
    WriteLong16(dp_ptr(0x97), L_a(16));
    /* C0CB4D lda */
    L_lda(16, ram16(0x7E5DC6));
    /* C0CB51 ldy */
    L_ldy(16, 0x2);
    /* C0CB54 sta */
    WriteLong16((dp_ptr(0x97) + c->y), L_a(16));
    /* C0CB56 ldx */
    L_ldx(16, 0x200);
    /* C0CB59 lda */
    L_lda(16, ram16(0x7E5DC4));
    /* C0CB5D bit */
    L_bit_imm(16, 0x2);
    /* C0CB60 beq */
    if ((c->p & FZ)) goto LCB81;
    /* C0CB62 bit */
    L_bit_imm(16, 0x1);
    /* C0CB65 beq */
    if ((c->p & FZ)) goto LCB6A;
    /* C0CB67 ldx */
    L_ldx(16, 0x100);
LCB6A:;
    /* C0CB6A txa */
    L_txa(16, 16);
    /* C0CB6B ldy */
    L_ldy(16, 0x4);
    /* C0CB6E sta */
    WriteLong16((dp_ptr(0x97) + c->y), L_a(16));
    /* C0CB70 ldy */
    L_ldy(16, 0x6);
    /* C0CB73 lda */
    L_lda(16, 0x1);
    /* C0CB76 sta */
    WriteLong16((dp_ptr(0x97) + c->y), L_a(16));
    /* C0CB78 ldy */
    L_ldy(16, 0x8);
    /* C0CB7B lda */
    L_lda(16, 0xFFFF);
    /* C0CB7E sta */
    WriteLong16((dp_ptr(0x97) + c->y), L_a(16));
    /* C0CB80 rtl */
    Ret_RTL(); return;
LCB81:;
    /* C0CB81 ldy */
    L_ldy(16, 0x4);
    /* C0CB84 lda */
    L_lda(16, 0xFFFF);
    /* C0CB87 sta */
    WriteLong16((dp_ptr(0x97) + c->y), L_a(16));
    /* C0CB89 rtl */
    Ret_RTL(); return;
}

static void L_C0CB8A(void)
{
    Cpu *c = g_cpu;
    (void)c;
    /* C0CB8A lda */
    L_lda(16, 0x800);
    /* C0CB8D sta */
    WriteLong16(dp_ptr(0x97), L_a(16));
    /* C0CB8F lda */
    L_lda(16, ram16(0x7E5DC2));
    /* C0CB93 ldy */
    L_ldy(16, 0x2);
    /* C0CB96 sta */
    WriteLong16((dp_ptr(0x97) + c->y), L_a(16));
    /* C0CB98 ldx */
    L_ldx(16, 0x200);
    /* C0CB9B lda */
    L_lda(16, ram16(0x7E5DC0));
    /* C0CB9F bit */
    L_bit_imm(16, 0x2);
    /* C0CBA2 beq */
    if ((c->p & FZ)) goto LCBC3;
    /* C0CBA4 bit */
    L_bit_imm(16, 0x1);
    /* C0CBA7 beq */
    if ((c->p & FZ)) goto LCBAC;
    /* C0CBA9 ldx */
    L_ldx(16, 0x100);
LCBAC:;
    /* C0CBAC txa */
    L_txa(16, 16);
    /* C0CBAD ldy */
    L_ldy(16, 0x4);
    /* C0CBB0 sta */
    WriteLong16((dp_ptr(0x97) + c->y), L_a(16));
    /* C0CBB2 ldy */
    L_ldy(16, 0x6);
    /* C0CBB5 lda */
    L_lda(16, 0x1);
    /* C0CBB8 sta */
    WriteLong16((dp_ptr(0x97) + c->y), L_a(16));
    /* C0CBBA ldy */
    L_ldy(16, 0x8);
    /* C0CBBD lda */
    L_lda(16, 0xFFFF);
    /* C0CBC0 sta */
    WriteLong16((dp_ptr(0x97) + c->y), L_a(16));
    /* C0CBC2 rtl */
    Ret_RTL(); return;
LCBC3:;
    /* C0CBC3 ldy */
    L_ldy(16, 0x4);
    /* C0CBC6 lda */
    L_lda(16, 0xFFFF);
    /* C0CBC9 sta */
    WriteLong16((dp_ptr(0x97) + c->y), L_a(16));
    /* C0CBCB rtl */
    Ret_RTL(); return;
}

static void L_C0CCCC(void)
{
    Cpu *c = g_cpu;
    (void)c;
    /* C0CCCC jsl */
    CallLong(0xC0CD2C);
    /* C0CCD0 ldy */
    L_ldy(16, 0xDA);
    /* C0CCD3 lda */
    L_lda(16, ReadLong16((dp_ptr(0x6A) + c->y)));
    /* C0CCD5 ldy */
    L_ldy(16, 0xA8);
    /* C0CCD8 clc */
    c->p &= ~FC;
    /* C0CCD9 adc */
    L_adc(16, ReadLong16((dp_ptr(0x6A) + c->y)));
    /* C0CCDB tax */
    L_tax(16, 16);
    /* C0CCDC lda */
    L_lda(16, ram16((0x7FC000 + c->x)));
    /* C0CCE0 cmp */
    L_cmp(16, L_a(16), 0xC2);
    /* C0CCE3 beq */
    if ((c->p & FZ)) goto LCCE6;
    /* C0CCE5 rtl */
    Ret_RTL(); return;
LCCE6:;
    /* C0CCE6 ldy */
    L_ldy(16, 0x52);
    /* C0CCE9 lda */
    L_lda(16, ReadLong16((dp_ptr(0x6A) + c->y)));
    /* C0CCEB bit */
    L_bit_imm(16, 0x2);
    /* C0CCEE beq */
    if ((c->p & FZ)) goto LCCF1;
LCCF0:;
    /* C0CCF0 rtl */
    Ret_RTL(); return;
LCCF1:;
    /* C0CCF1 ldy */
    L_ldy(16, 0xA8);
    /* C0CCF4 lda */
    L_lda(16, ReadLong16((dp_ptr(0x6A) + c->y)));
    /* C0CCF6 tax */
    L_tax(16, 16);
    /* C0CCF7 lda */
    L_lda(16, ram16((0x7FC000 + c->x)));
    /* C0CCFB cmp */
    L_cmp(16, L_a(16), 0xE);
    /* C0CCFE beq */
    if ((c->p & FZ)) goto LCCF0;
    /* C0CD00 ldy */
    L_ldy(16, 0x6E);
    /* C0CD03 lda */
    L_lda(16, ReadLong16((dp_ptr(0x6A) + c->y)));
    /* C0CD05 ora */
    L_ora(16, 0x80);
    /* C0CD08 sta */
    WriteLong16((dp_ptr(0x6A) + c->y), L_a(16));
    /* C0CD0A ldy */
    L_ldy(16, 0xE);
    /* C0CD0D lda */
    L_lda(16, ReadLong16((dp_ptr(0x6A) + c->y)));
    /* C0CD0F and */
    L_and(16, 0xFBFF);
    /* C0CD12 sta */
    WriteLong16((dp_ptr(0x6A) + c->y), L_a(16));
    /* C0CD14 ldy */
    L_ldy(16, 0xFE);
    /* C0CD17 sep */
    L_sep(0x20);
    /* C0CD19 lda */
    L_lda(8, ReadLong8((dp_ptr(0x6A) + c->y)));
    /* C0CD1B rep */
    L_rep(0x20);
    /* C0CD1D and */
    L_and(16, 0xFF);
    /* C0CD20 beq */
    if ((c->p & FZ)) goto LCD23;
    /* C0CD22 rtl */
    Ret_RTL(); return;
LCD23:;
    /* C0CD23 ldy */
    L_ldy(16, 0xD8);
    /* C0CD26 lda */
    L_lda(16, 0x0);
    /* C0CD29 sta */
    WriteLong16((dp_ptr(0x6A) + c->y), L_a(16));
    /* C0CD2B rtl */
    Ret_RTL(); return;
}

static void L_C0E42E(void)
{
    Cpu *c = g_cpu;
    (void)c;
    /* C0E42E jsl */
    CallLong(0xC0E651);
    /* C0E432 sep */
    L_sep(0x20);
    /* C0E434 ldy */
    L_ldy(16, 0xF8);
    /* C0E437 lda */
    L_lda(8, ReadLong8((dp_ptr(0x70) + c->y)));
    /* C0E439 beq */
    if ((c->p & FZ)) goto LE43E;
    /* C0E43B dec */
    L_acc(8, L_dec(8, L_a(8)));
    /* C0E43C sta */
    WriteLong8((dp_ptr(0x70) + c->y), L_a(8));
LE43E:;
    /* C0E43E tax */
    L_tax(8, 16);
    /* C0E43F ldy */
    L_ldy(16, 0xF5);
    /* C0E442 lda */
    L_lda(8, ReadLong8((dp_ptr(0x70) + c->y)));
    /* C0E444 cmp */
    L_cmp(8, L_a(8), 0x3);
    /* C0E446 beq */
    if ((c->p & FZ)) goto LE455;
    /* C0E448 cmp */
    L_cmp(8, L_a(8), 0x6);
    /* C0E44A bne */
    if (!(c->p & FZ)) goto LE459;
    /* C0E44C txa */
    L_txa(8, 16);
    /* C0E44D cmp */
    L_cmp(8, L_a(8), 0x0);
    /* C0E44F bne */
    if (!(c->p & FZ)) goto LE455;
    /* C0E451 lda */
    L_lda(8, 0x1);
    /* C0E453 bra */
    goto LE464;
LE455:;
    /* C0E455 lda */
    L_lda(8, 0x0);
    /* C0E457 bra */
    goto LE464;
LE459:;
    /* C0E459 ldy */
    L_ldy(16, 0xE1);
    /* C0E45C lda */
    L_lda(8, ReadLong8((dp_ptr(0x70) + c->y)));
    /* C0E45E ldy */
    L_ldy(16, 0xF8);
    /* C0E461 sec */
    c->p |= FC;
    /* C0E462 sbc */
    L_sbc(8, ReadLong8((dp_ptr(0x70) + c->y)));
LE464:;
    /* C0E464 ldy */
    L_ldy(16, 0xF1);
    /* C0E467 sta */
    WriteLong8((dp_ptr(0x70) + c->y), L_a(8));
    /* C0E469 rep */
    L_rep(0x20);
    /* C0E46B rtl */
    Ret_RTL(); return;
}

static void L_C0E432(void)
{
    Cpu *c = g_cpu;
    (void)c;
    /* C0E432 sep */
    L_sep(0x20);
    /* C0E434 ldy */
    L_ldy(16, 0xF8);
    /* C0E437 lda */
    L_lda(8, ReadLong8((dp_ptr(0x70) + c->y)));
    /* C0E439 beq */
    if ((c->p & FZ)) goto LE43E;
    /* C0E43B dec */
    L_acc(8, L_dec(8, L_a(8)));
    /* C0E43C sta */
    WriteLong8((dp_ptr(0x70) + c->y), L_a(8));
LE43E:;
    /* C0E43E tax */
    L_tax(8, 16);
    /* C0E43F ldy */
    L_ldy(16, 0xF5);
    /* C0E442 lda */
    L_lda(8, ReadLong8((dp_ptr(0x70) + c->y)));
    /* C0E444 cmp */
    L_cmp(8, L_a(8), 0x3);
    /* C0E446 beq */
    if ((c->p & FZ)) goto LE455;
    /* C0E448 cmp */
    L_cmp(8, L_a(8), 0x6);
    /* C0E44A bne */
    if (!(c->p & FZ)) goto LE459;
    /* C0E44C txa */
    L_txa(8, 16);
    /* C0E44D cmp */
    L_cmp(8, L_a(8), 0x0);
    /* C0E44F bne */
    if (!(c->p & FZ)) goto LE455;
    /* C0E451 lda */
    L_lda(8, 0x1);
    /* C0E453 bra */
    goto LE464;
LE455:;
    /* C0E455 lda */
    L_lda(8, 0x0);
    /* C0E457 bra */
    goto LE464;
LE459:;
    /* C0E459 ldy */
    L_ldy(16, 0xE1);
    /* C0E45C lda */
    L_lda(8, ReadLong8((dp_ptr(0x70) + c->y)));
    /* C0E45E ldy */
    L_ldy(16, 0xF8);
    /* C0E461 sec */
    c->p |= FC;
    /* C0E462 sbc */
    L_sbc(8, ReadLong8((dp_ptr(0x70) + c->y)));
LE464:;
    /* C0E464 ldy */
    L_ldy(16, 0xF1);
    /* C0E467 sta */
    WriteLong8((dp_ptr(0x70) + c->y), L_a(8));
    /* C0E469 rep */
    L_rep(0x20);
    /* C0E46B rtl */
    Ret_RTL(); return;
}
static void L_C0AC4B(void)
{
    Cpu *c = g_cpu;
    (void)c;
    /* C0AC4B lda */
    L_lda(16, ram16(0x0052));
    /* C0AC4D ldy */
    L_ldy(16, 0xA8);
    /* C0AC50 clc */
    c->p &= ~FC;
    /* C0AC51 adc */
    L_adc(16, ReadLong16((dp_ptr(0x6A) + c->y)));
    /* C0AC53 tax */
    L_tax(16, 16);
    /* C0AC54 sta */
    ram16_set(0x7E5E2E, L_a(16));
    /* C0AC58 lda */
    L_lda(16, ram16((0x7FC000 + c->x)));
    /* C0AC5C and */
    L_and(16, 0xFF);
    /* C0AC5F cmp */
    L_cmp(16, L_a(16), 0xC2);
    /* C0AC62 beq */
    if ((c->p & FZ)) goto LAC66;
LAC64:;
    /* C0AC64 clc */
    c->p &= ~FC;
    /* C0AC65 rtl */
    Ret_RTL(); return;
LAC66:;
    /* C0AC66 jsl */
    CallLong(0xC0AC6E);
    /* C0AC6A bcs */
    if ((c->p & FC)) goto LAC64;
    /* C0AC6C sec */
    c->p |= FC;
    /* C0AC6D rtl */
    Ret_RTL(); return;
}

static void L_C0AC8D(void)
{
    Cpu *c = g_cpu;
    (void)c;
    /* C0AC8D lda */
    L_lda(16, ram16(0x0052));
    /* C0AC8F asl */
    L_acc(16, L_asl(16, L_a(16)));
    /* C0AC90 ldy */
    L_ldy(16, 0xA8);
    /* C0AC93 clc */
    c->p &= ~FC;
    /* C0AC94 adc */
    L_adc(16, ReadLong16((dp_ptr(0x6A) + c->y)));
    /* C0AC96 sta */
    ram16_set(0x0054, L_a(16));
    /* C0AC98 tax */
    L_tax(16, 16);
    /* C0AC99 lda */
    L_lda(16, ram16((0x7FC000 + c->x)));
    /* C0AC9D and */
    L_and(16, 0xFF);
    /* C0ACA0 bit */
    L_bit_imm(16, 0x40);
    /* C0ACA3 beq */
    if ((c->p & FZ)) goto LACAA;
    /* C0ACA5 cmp */
    L_cmp(16, L_a(16), 0x44);
    /* C0ACA8 bne */
    if (!(c->p & FZ)) goto LACD2;
LACAA:;
    /* C0ACAA sep */
    L_sep(0x20);
    /* C0ACAC lda */
    L_lda(8, 0x7E);
    /* C0ACAE sta */
    ram8_set(0x0087, L_a(8));
    /* C0ACB0 rep */
    L_rep(0x20);
    /* C0ACB2 stz */
    ram16_set(0x0040, 0);
LACB4:;
    /* C0ACB4 ldx */
    L_ldx(16, ram16(0x0040));
    /* C0ACB6 lda */
    L_lda(16, ram16((0x7E2620 + c->x)));
    /* C0ACBA cmp */
    L_cmp(16, L_a(16), 0xFFFF);
    /* C0ACBD beq */
    if ((c->p & FZ)) goto LACD0;
    /* C0ACBF sta */
    ram16_set(0x0085, L_a(16));
    /* C0ACC1 ldy */
    L_ldy(16, 0xA8);
    /* C0ACC4 lda */
    L_lda(16, ReadLong16((dp_ptr(0x85) + c->y)));
    /* C0ACC6 cmp */
    L_cmp(16, L_a(16), ram16(0x0054));
    /* C0ACC8 beq */
    if ((c->p & FZ)) goto LACD2;
    /* C0ACCA inc */
    { uint16_t t = L_inc(16, ram16(0x0040)); ram16_set(0x0040, t); }
    /* C0ACCC inc */
    { uint16_t t = L_inc(16, ram16(0x0040)); ram16_set(0x0040, t); }
    /* C0ACCE bra */
    goto LACB4;
LACD0:;
    /* C0ACD0 sec */
    c->p |= FC;
    /* C0ACD1 rtl */
    Ret_RTL(); return;
LACD2:;
    /* C0ACD2 clc */
    c->p &= ~FC;
    /* C0ACD3 rtl */
    Ret_RTL(); return;
}

static void L_C0B155(void)
{
    Cpu *c = g_cpu;
    (void)c;
    /* C0B155 ldy */
    L_ldy(16, 0xA);
    /* C0B158 lda */
    L_lda(16, ReadLong16((dp_ptr(0x82) + c->y)));
    /* C0B15A clc */
    c->p &= ~FC;
    /* C0B15B adc */
    L_adc(16, ram16(0x0052));
    /* C0B15D sta */
    ram16_set(0x0054, L_a(16));
    /* C0B15F tax */
    L_tax(16, 16);
    /* C0B160 lda */
    L_lda(16, ram16((0x7FC000 + c->x)));
    /* C0B164 and */
    L_and(16, 0xFF);
    /* C0B167 bit */
    L_bit_imm(16, 0x40);
    /* C0B16A beq */
    if ((c->p & FZ)) goto LB178;
    /* C0B16C cmp */
    L_cmp(16, L_a(16), 0x44);
    /* C0B16F beq */
    if ((c->p & FZ)) goto LB178;
    /* C0B171 cmp */
    L_cmp(16, L_a(16), 0x50);
    /* C0B174 beq */
    if ((c->p & FZ)) goto LB178;
    /* C0B176 bra */
    goto LB1F6;
LB178:;
    /* C0B178 sep */
    L_sep(0x20);
    /* C0B17A lda */
    L_lda(8, 0x7E);
    /* C0B17C sta */
    ram8_set(0x0087, L_a(8));
    /* C0B17E rep */
    L_rep(0x20);
    /* C0B180 stz */
    ram16_set(0x0040, 0);
LB182:;
    /* C0B182 ldx */
    L_ldx(16, ram16(0x0040));
    /* C0B184 lda */
    L_lda(16, ram16((0x7E2620 + c->x)));
    /* C0B188 cmp */
    L_cmp(16, L_a(16), 0xFFFF);
    /* C0B18B beq */
    if ((c->p & FZ)) goto LB1BC;
    /* C0B18D sta */
    ram16_set(0x0085, L_a(16));
    /* C0B18F ldy */
    L_ldy(16, 0x4);
    /* C0B192 lda */
    L_lda(16, ReadLong16((dp_ptr(0x85) + c->y)));
    /* C0B194 bmi */
    if ((c->p & FN)) goto LB1B6;
    /* C0B196 ldy */
    L_ldy(16, 0x7E);
    /* C0B199 lda */
    L_lda(16, ReadLong16((dp_ptr(0x85) + c->y)));
    /* C0B19B and */
    L_and(16, 0xF00);
    /* C0B19E cmp */
    L_cmp(16, L_a(16), 0x400);
    /* C0B1A1 beq */
    if ((c->p & FZ)) goto LB1B6;
    /* C0B1A3 ldy */
    L_ldy(16, 0x52);
    /* C0B1A6 lda */
    L_lda(16, ReadLong16((dp_ptr(0x85) + c->y)));
    /* C0B1A8 bit */
    L_bit_imm(16, 0x800);
    /* C0B1AB bne */
    if (!(c->p & FZ)) goto LB1B6;
    /* C0B1AD ldy */
    L_ldy(16, 0xA8);
    /* C0B1B0 lda */
    L_lda(16, ReadLong16((dp_ptr(0x85) + c->y)));
    /* C0B1B2 cmp */
    L_cmp(16, L_a(16), ram16(0x0054));
    /* C0B1B4 beq */
    if ((c->p & FZ)) goto LB1BE;
LB1B6:;
    /* C0B1B6 inc */
    { uint16_t t = L_inc(16, ram16(0x0040)); ram16_set(0x0040, t); }
    /* C0B1B8 inc */
    { uint16_t t = L_inc(16, ram16(0x0040)); ram16_set(0x0040, t); }
    /* C0B1BA bra */
    goto LB182;
LB1BC:;
    /* C0B1BC sec */
    c->p |= FC;
    /* C0B1BD rtl */
    Ret_RTL(); return;
LB1BE:;
    /* C0B1BE lda */
    L_lda(16, ram16(0x0085));
    /* C0B1C0 cmp */
    L_cmp(16, L_a(16), 0x8400);
    /* C0B1C3 bcs */
    if ((c->p & FC)) goto LB1F6;
    /* C0B1C5 lda */
    L_lda(16, ReadLong16(dp_ptr(0x82)));
    /* C0B1C7 bit */
    L_bit_imm(16, 0x2);
    /* C0B1CA beq */
    if ((c->p & FZ)) goto LB1F6;
    /* C0B1CC lda */
    L_lda(16, ram16(0x0082));
    /* C0B1CE sta */
    ram16_set(0x0088, L_a(16));
    /* C0B1D0 sep */
    L_sep(0x20);
    /* C0B1D2 lda */
    L_lda(8, ram8(0x0084));
    /* C0B1D4 sta */
    ram8_set(0x008A, L_a(8));
    /* C0B1D6 rep */
    L_rep(0x20);
    /* C0B1D8 lda */
    L_lda(16, ram16(0x0085));
    /* C0B1DA sta */
    ram16_set(0x0082, L_a(16));
    /* C0B1DC sep */
    L_sep(0x20);
    /* C0B1DE lda */
    L_lda(8, ram8(0x0087));
    /* C0B1E0 sta */
    ram8_set(0x0084, L_a(8));
    /* C0B1E2 rep */
    L_rep(0x20);
    /* C0B1E4 jsl */
    CallLong(0xC084BB);
    /* C0B1E8 lda */
    L_lda(16, ram16(0x0088));
    /* C0B1EA sta */
    ram16_set(0x0082, L_a(16));
    /* C0B1EC sep */
    L_sep(0x20);
    /* C0B1EE lda */
    L_lda(8, ram8(0x008A));
    /* C0B1F0 sta */
    ram8_set(0x0084, L_a(8));
    /* C0B1F2 rep */
    L_rep(0x20);
    /* C0B1F4 bra */
    goto LB1BC;
LB1F6:;
    /* C0B1F6 clc */
    c->p &= ~FC;
    /* C0B1F7 rtl */
    Ret_RTL(); return;
}

static void L_C0B1F8(void)
{
    Cpu *c = g_cpu;
    (void)c;
    /* C0B1F8 sep */
    L_sep(0x20);
    /* C0B1FA lda */
    L_lda(8, 0x0);
    /* C0B1FC sta */
    ram8_set(0x0082, L_a(8));
    /* C0B1FE lda */
    L_lda(8, 0x20);
    /* C0B200 sta */
    ram8_set(0x0083, L_a(8));
    /* C0B202 lda */
    L_lda(8, 0x7F);
    /* C0B204 sta */
    ram8_set(0x0084, L_a(8));
    /* C0B206 rep */
    L_rep(0x20);
    /* C0B208 lda */
    L_lda(16, ram16(0x0050));
    /* C0B20A clc */
    c->p &= ~FC;
    /* C0B20B adc */
    L_adc(16, ram16(0x0052));
    /* C0B20D sta */
    ram16_set(0x0054, L_a(16));
    /* C0B20F lda */
    L_lda(16, 0x28);
    /* C0B212 sta */
    ram16_set(0x001E, L_a(16));
    /* C0B214 ldx */
    L_ldx(16, 0x0);
    /* C0B217 ldy */
    L_ldy(16, 0x0);
LB21A:;
    /* C0B21A lda */
    L_lda(16, ReadLong16(dp_ptr(0x82)));
    /* C0B21C bpl */
    if (!(c->p & FN)) goto LB231;
    /* C0B21E bit */
    L_bit_imm(16, 0x800);
    /* C0B221 bne */
    if (!(c->p & FZ)) goto LB231;
    /* C0B223 and */
    L_and(16, 0x5000);
    /* C0B226 bne */
    if (!(c->p & FZ)) goto LB231;
    /* C0B228 ldy */
    L_ldy(16, 0xA);
    /* C0B22B lda */
    L_lda(16, ReadLong16((dp_ptr(0x82) + c->y)));
    /* C0B22D cmp */
    L_cmp(16, L_a(16), ram16(0x0054));
    /* C0B22F beq */
    if ((c->p & FZ)) goto LB23F;
LB231:;
    /* C0B231 lda */
    L_lda(16, ram16(0x0082));
    /* C0B233 clc */
    c->p &= ~FC;
    /* C0B234 adc */
    L_adc(16, 0x100);
    /* C0B237 sta */
    ram16_set(0x0082, L_a(16));
    /* C0B239 dec */
    { uint16_t t = L_dec(16, ram16(0x001E)); ram16_set(0x001E, t); }
    /* C0B23B bne */
    if (!(c->p & FZ)) goto LB21A;
LB23D:;
    /* C0B23D clc */
    c->p &= ~FC;
    /* C0B23E rtl */
    Ret_RTL(); return;
LB23F:;
    /* C0B23F ldy */
    L_ldy(16, 0x4);
    /* C0B242 sep */
    L_sep(0x20);
    /* C0B244 lda */
    L_lda(8, ReadLong8((dp_ptr(0x82) + c->y)));
    /* C0B246 rep */
    L_rep(0x20);
    /* C0B248 and */
    L_and(16, 0xFF);
    /* C0B24B cmp */
    L_cmp(16, L_a(16), 0x3);
    /* C0B24E bcc */
    if (!(c->p & FC)) goto LB23D;
    /* C0B250 sec */
    c->p |= FC;
    /* C0B251 rtl */
    Ret_RTL(); return;
}

static void L_C0D7B2(void)
{
    Cpu *c = g_cpu;
    (void)c;
    /* C0D7B2 sta */
    ram16_set(0x0050, L_a(16));
    /* C0D7B4 ldy */
    L_ldy(16, 0x8);
    /* C0D7B7 lda */
    L_lda(16, 0xFFFF);
LD7BA:;
    /* C0D7BA ldx */
    L_ldx(16, ram16(0x0050));
    /* C0D7BC sta */
    ram16_set((0x7F8000 + c->x), L_a(16));
    /* C0D7C0 lda */
    L_lda(16, ram16(0x0050));
    /* C0D7C2 clc */
    c->p &= ~FC;
    /* C0D7C3 adc */
    L_adc(16, 0xFF80);
    /* C0D7C6 sta */
    ram16_set(0x0050, L_a(16));
    /* C0D7C8 dey */
    L_sety(16, L_de(16, L_y(16)));
    /* C0D7C9 bne */
    if (!(c->p & FZ)) goto LD7BA;
    /* C0D7CB rtl */
    Ret_RTL(); return;
}

static void L_C0DB1D(void)
{
    Cpu *c = g_cpu;
    (void)c;
    /* C0DB1D lda */
    L_lda(16, ram16(0x001A));
    /* C0DB1F cmp */
    L_cmp(16, L_a(16), 0x2);
    /* C0DB22 bne */
    if (!(c->p & FZ)) goto LDB29;
    /* C0DB24 jsl */
    CallLong(0xC103D2);
    /* C0DB28 rtl */
    Ret_RTL(); return;
LDB29:;
    /* C0DB29 ldy */
    L_ldy(16, 0x4);
    /* C0DB2C lda */
    L_lda(16, ReadLong16((dp_ptr(0x6A) + c->y)));
    /* C0DB2E tax */
    L_tax(16, 16);
    /* C0DB2F sta */
    ram16_set(0x7E5C0E, L_a(16));
    /* C0DB33 lda */
    L_lda(16, ram16((0x7FC000 + c->x)));
    /* C0DB37 cmp */
    L_cmp(16, L_a(16), 0x44);
    /* C0DB3A bne */
    if (!(c->p & FZ)) goto LDB57;
    /* C0DB3C ldy */
    L_ldy(16, 0x2);
    /* C0DB3F lda */
    L_lda(16, ReadLong16((dp_ptr(0x6A) + c->y)));
    /* C0DB41 tax */
    L_tax(16, 16);
    /* C0DB42 sta */
    ram16_set(0x7E5C10, L_a(16));
    /* C0DB46 lda */
    L_lda(16, ram16((0x7FA000 + c->x)));
    /* C0DB4A and */
    L_and(16, 0x3FF);
    /* C0DB4D cmp */
    L_cmp(16, L_a(16), 0x20A);
    /* C0DB50 bne */
    if (!(c->p & FZ)) goto LDB57;
    /* C0DB52 jsl */
    CallLong(0xC0EE71);
LDB56:;
    /* C0DB56 rtl */
    Ret_RTL(); return;
LDB57:;
    /* C0DB57 cmp */
    L_cmp(16, L_a(16), 0x43);
    /* C0DB5A bne */
    if (!(c->p & FZ)) goto LDB56;
    /* C0DB5C jsl */
    CallLong(0xC0DBA0);
    /* C0DB60 rtl */
    Ret_RTL(); return;
}
/* C0:FB11 / C0:FC95  The stage loops' wait prologue: rep #$30, phx, pha, ldx #1, then the NMI
 * wait loop (FB18 / FC9C), which stays interpreted. */
static void StageWaitPrologue(void)
{
    Cpu *c = g_cpu;
    uint32_t pc = g_entry_pc;
    c->p &= ~(FM | FX);
    Push8(c->x >> 8); Push8((uint8_t)c->x);
    Push8(c->a >> 8); Push8((uint8_t)c->a);
    c->x = 1;
    SetNZ16(1);
    JumpLong(pc == 0xC0FB11 ? 0xC0FB18 : 0xC0FC9C);
}


/* ===== round 5: more lifted routines (called from native code, no hook before) ===== */
static void L_C0AC6E(void)
{
    Cpu *c = g_cpu;
    (void)c;
    /* C0AC6E ldx */
    L_ldx(16, 0x0);
LAC71:;
    /* C0AC71 lda */
    L_lda(16, ram16((0x7F0000 + c->x)));
    /* C0AC75 bmi */
    if ((c->p & FN)) goto LAC8B;
    /* C0AC77 lda */
    L_lda(16, ram16((0x7F0002 + c->x)));
    /* C0AC7B cmp */
    L_cmp(16, L_a(16), ram16(0x7E5E2E));
    /* C0AC7F beq */
    if ((c->p & FZ)) goto LAC89;
    /* C0AC81 txa */
    L_txa(16, 16);
    /* C0AC82 clc */
    c->p &= ~FC;
    /* C0AC83 adc */
    L_adc(16, 0x10);
    /* C0AC86 tax */
    L_tax(16, 16);
    /* C0AC87 bra */
    goto LAC71;
LAC89:;
    /* C0AC89 sec */
    c->p |= FC;
    /* C0AC8A rtl */
    Ret_RTL(); return;
LAC8B:;
    /* C0AC8B clc */
    c->p &= ~FC;
    /* C0AC8C rtl */
    Ret_RTL(); return;
}

static void L_C0DBA0(void)
{
    Cpu *c = g_cpu;
    (void)c;
    /* C0DBA0 jsl */
    CallLong(0xC0DB61);
    /* C0DBA4 bcs */
    if ((c->p & FC)) goto LDBA7;
    /* C0DBA6 rtl */
    Ret_RTL(); return;
LDBA7:;
    /* C0DBA7 lda */
    L_lda(16, ReadLong16(dp_ptr(0x82)));
    /* C0DBA9 ora */
    L_ora(16, 0x1000);
    /* C0DBAC sta */
    WriteLong16(dp_ptr(0x82), L_a(16));
    /* C0DBAE ldy */
    L_ldy(16, 0xA);
    /* C0DBB1 lda */
    L_lda(16, ReadLong16((dp_ptr(0x82) + c->y)));
    /* C0DBB3 sta */
    ram16_set(0x7E5C0E, L_a(16));
    /* C0DBB7 sep */
    L_sep(0x20);
    /* C0DBB9 lda */
    L_lda(8, 0x51);
    /* C0DBBB sta */
    ram8_set(0x0070, L_a(8));
    /* C0DBBD lda */
    L_lda(8, 0x1);
    /* C0DBBF sta */
    ram8_set(0x0071, L_a(8));
    /* C0DBC1 lda */
    L_lda(8, 0xC2);
    /* C0DBC3 sta */
    ram8_set(0x0072, L_a(8));
    /* C0DBC5 rep */
    L_rep(0x20);
    /* C0DBC7 jsl */
    CallLong(0xC02F1B);
    /* C0DBCB bcc */
    if (!(c->p & FC)) goto LDBCE;
    /* C0DBCD rtl */
    Ret_RTL(); return;
LDBCE:;
    /* C0DBCE jsl */
    CallLong(0xC02196);
    /* C0DBD2 jsl */
    CallLong(0xC02F0A);
    /* C0DBD6 lda */
    L_lda(16, ram16(0x0052));
    /* C0DBD8 ldy */
    L_ldy(16, 0x46);
    /* C0DBDB sta */
    WriteLong16((dp_ptr(0x73) + c->y), L_a(16));
    /* C0DBDD ldy */
    L_ldy(16, 0xA);
    /* C0DBE0 lda */
    L_lda(16, ReadLong16((dp_ptr(0x82) + c->y)));
    /* C0DBE2 ldy */
    L_ldy(16, 0xA8);
    /* C0DBE5 sta */
    WriteLong16((dp_ptr(0x73) + c->y), L_a(16));
    /* C0DBE7 lda */
    L_lda(16, ram16(0x0082));
    /* C0DBE9 ldy */
    L_ldy(16, 0x40);
    /* C0DBEC sta */
    WriteLong16((dp_ptr(0x73) + c->y), L_a(16));
    /* C0DBEE sep */
    L_sep(0x20);
    /* C0DBF0 ldy */
    L_ldy(16, 0x6);
    /* C0DBF3 lda */
    L_lda(8, ReadLong8((dp_ptr(0x82) + c->y)));
    /* C0DBF5 rep */
    L_rep(0x20);
    /* C0DBF7 and */
    L_and(16, 0xF);
    /* C0DBFA ldy */
    L_ldy(16, 0x6);
    /* C0DBFD sta */
    WriteLong16((dp_ptr(0x73) + c->y), L_a(16));
    /* C0DBFF ldy */
    L_ldy(16, 0x52);
    /* C0DC02 lda */
    L_lda(16, 0x10);
    /* C0DC05 sta */
    WriteLong16((dp_ptr(0x73) + c->y), L_a(16));
    /* C0DC07 lda */
    L_lda(16, ram16(0x7E5C0E));
    /* C0DC0B jsl */
    CallLong(0xC0EE1C);
    /* C0DC0F lda */
    L_lda(16, ram16(0x0042));
    /* C0DC11 ldy */
    L_ldy(16, 0x10);
    /* C0DC14 sta */
    WriteLong16((dp_ptr(0x73) + c->y), L_a(16));
    /* C0DC16 lda */
    L_lda(16, ram16(0x0044));
    /* C0DC18 sec */
    c->p |= FC;
    /* C0DC19 sbc */
    L_sbc(16, 0xE);
    /* C0DC1C ldy */
    L_ldy(16, 0x18);
    /* C0DC1F sta */
    WriteLong16((dp_ptr(0x73) + c->y), L_a(16));
    /* C0DC21 lda */
    L_lda(16, 0x0);
    /* C0DC24 ldy */
    L_ldy(16, 0x14);
    /* C0DC27 sta */
    WriteLong16((dp_ptr(0x73) + c->y), L_a(16));
    /* C0DC29 ldy */
    L_ldy(16, 0x16);
    /* C0DC2C sta */
    WriteLong16((dp_ptr(0x73) + c->y), L_a(16));
    /* C0DC2E ldy */
    L_ldy(16, 0x24);
    /* C0DC31 sta */
    WriteLong16((dp_ptr(0x73) + c->y), L_a(16));
    /* C0DC33 ldy */
    L_ldy(16, 0x26);
    /* C0DC36 sta */
    WriteLong16((dp_ptr(0x73) + c->y), L_a(16));
    /* C0DC38 ldy */
    L_ldy(16, 0x1C);
    /* C0DC3B sta */
    WriteLong16((dp_ptr(0x73) + c->y), L_a(16));
    /* C0DC3D ldy */
    L_ldy(16, 0x1E);
    /* C0DC40 sta */
    WriteLong16((dp_ptr(0x73) + c->y), L_a(16));
    /* C0DC42 ldy */
    L_ldy(16, 0x2C);
    /* C0DC45 sta */
    WriteLong16((dp_ptr(0x73) + c->y), L_a(16));
    /* C0DC47 ldy */
    L_ldy(16, 0x2E);
    /* C0DC4A sta */
    WriteLong16((dp_ptr(0x73) + c->y), L_a(16));
    /* C0DC4C lda */
    L_lda(16, ram16(0x7E5C12));
    /* C0DC50 inc */
    L_acc(16, L_inc(16, L_a(16)));
    /* C0DC51 inc */
    L_acc(16, L_inc(16, L_a(16)));
    /* C0DC52 and */
    L_and(16, 0x1E);
    /* C0DC55 sta */
    ram16_set(0x7E5C12, L_a(16));
    /* C0DC59 tax */
    L_tax(16, 16);
    /* C0DC5A lda */
    L_lda(16, ram16((0x000400 + c->x)));
    /* C0DC5E and */
    L_and(16, 0x1E);
    /* C0DC61 tax */
    L_tax(16, 16);
    /* C0DC62 lda */
    L_lda(16, ReadLong16((0xC5FC6D + c->x)));
    /* C0DC66 ldy */
    L_ldy(16, 0x5E);
    /* C0DC69 sta */
    WriteLong16((dp_ptr(0x73) + c->y), L_a(16));
    /* C0DC6B tax */
    L_tax(16, 16);
    /* C0DC6C tay */
    L_tay(16, 16);
    /* C0DC6D lda */
    L_lda(16, ReadLong16((0xC5FAE7 + c->x)));
    /* C0DC71 ora */
    L_ora(16, ReadLong16(dp_ptr(0x73)));
    /* C0DC73 sta */
    WriteLong16(dp_ptr(0x73), L_a(16));
    /* C0DC75 lda */
    L_lda(16, 0x1);
    /* C0DC78 jsl */
    CallLong(0xC02C03);
    /* C0DC7C lda */
    L_lda(16, ReadLong16(dp_ptr(0x82)));
    /* C0DC7E and */
    L_and(16, 0x1F);
    /* C0DC81 ldy */
    L_ldy(16, 0x42);
    /* C0DC84 sep */
    L_sep(0x20);
    /* C0DC86 sta */
    WriteLong8((dp_ptr(0x73) + c->y), L_a(8));
    /* C0DC88 rep */
    L_rep(0x20);
    /* C0DC8A asl */
    L_acc(16, L_asl(16, L_a(16)));
    /* C0DC8B tax */
    L_tax(16, 16);
    /* C0DC8C lda */
    L_lda(16, ReadLong16((0xC5FC29 + c->x)));
    /* C0DC90 ldy */
    L_ldy(16, 0x6A);
    /* C0DC93 sta */
    WriteLong16((dp_ptr(0x73) + c->y), L_a(16));
    /* C0DC95 lda */
    L_lda(16, 0x0);
    /* C0DC98 ldy */
    L_ldy(16, 0x8);
    /* C0DC9B sta */
    WriteLong16((dp_ptr(0x73) + c->y), L_a(16));
    /* C0DC9D ldy */
    L_ldy(16, 0xA);
    /* C0DCA0 lda */
    L_lda(16, ReadLong16((dp_ptr(0x82) + c->y)));
    /* C0DCA2 sta */
    ram16_set(0x0042, L_a(16));
    /* C0DCA4 ldy */
    L_ldy(16, 0x2);
    /* C0DCA7 lda */
    L_lda(16, ReadLong16((dp_ptr(0x82) + c->y)));
    /* C0DCA9 sta */
    ram16_set(0x0044, L_a(16));
    /* C0DCAB jsl */
    CallLong(0xC0DDF7);
    /* C0DCAF jsl */
    CallLong(0xC0E303);
    /* C0DCB3 rtl */
    Ret_RTL(); return;
}

static void L_C0FD42(void)
{
    Cpu *c = g_cpu;
    (void)c;
    switch (g_entry_pc) {
    case 0xC0FD46: goto LFD46;
    case 0xC0FD4A: goto LFD4A;
    case 0xC0FD57: goto LFD57;
    case 0xC0FD6A: goto LFD6A;
    default: break;
    }
    /* C0FD42 jsl */
    if (!CallLongC(0xCC2722, 0xC0FD46)) return;
LFD46:;
    /* C0FD46 jsl */
    if (!CallLongC(0xC13B07, 0xC0FD4A)) return;
LFD4A:;
    /* C0FD4A lda */
    L_lda(16, ram16(0x00B9));
    /* C0FD4C ora */
    L_ora(16, 0x800);
    /* C0FD4F sta */
    ram16_set(0x00B9, L_a(16));
    /* C0FD51 stz */
    ram16_set(0x0016, 0);
    /* C0FD53 jsl */
    if (!CallLongC(0xC00BD6, 0xC0FD57)) return;
LFD57:;
    /* C0FD57 inc */
    { uint16_t t = L_inc(16, ram16(0x0016)); ram16_set(0x0016, t); }
    /* C0FD59 inc */
    { uint16_t t = L_inc(16, ram16(0x00C0)); ram16_set(0x00C0, t); }
    /* C0FD5B rep */
    L_rep(0x30);
    /* C0FD5D phx */
    L_push(16, L_x(16));
    /* C0FD5E pha */
    L_push(16, L_a(16));
    /* C0FD5F ldx */
    L_ldx(16, 0x1);
LFD62:;
    /* C0FD62 lda */
    L_lda(16, ram16(0x0036));
    JumpLong(0xC0FD65); return;
LFD6A:;
    /* C0FD6A dex */
    L_setx(16, L_de(16, L_x(16)));
    /* C0FD6B bne */
    if (!(c->p & FZ)) goto LFD62;
    /* C0FD6D pla */
    L_pla(16);
    /* C0FD6E plx */
    L_plx(16);
    /* C0FD6F rep */
    L_rep(0x30);
    /* C0FD71 rep */
    L_rep(0x20);
    /* C0FD73 lda */
    L_lda(16, 0x1);
    /* C0FD76 sta */
    ram16_set(0x00C0, L_a(16));
    /* C0FD78 jml */
    JumpLong(0xCC273E); return;
}


/* ===== boot ===== */
/* 00:FA00  Reset: registers and WRAM as the first 20 instructions leave them (clc, xce to native
 * mode with C set from e; rep #$30; stack $02FF; DB 0; both WRAM banks cleared; A = X = 0, Z set),
 * then on at the clear of the first 8 KiB (C0:FA33). */
static void ResetBoot(void)
{
    Cpu *c = g_cpu;
    WriteLong8(0x4200, 0);
    WriteLong8(0x420C, 0);
    WriteLong8(0x420B, 0);
    WriteLong8(0x420B, 0);
    WriteLong8(0x2100, 0x8F);
    c->e = 0;
    c->p = FI | FC | FZ;
    c->sp = 0x02FF;
    c->db = 0;
    c->a = 0;
    c->x = 0;
    for (uint32_t i = 0; i < 0x20000; i++) g_ram[i] = 0;
    JumpLong(0xC0FA33);
}

static void L_C0FA33(void)
{
    Cpu *c = g_cpu;
    (void)c;
    switch (g_entry_pc) {
    case 0xC0FA48: goto LFA48;
    case 0xC0FA4C: goto LFA4C;
    case 0xC0FA50: goto LFA50;
    case 0xC0FA64: goto LFA64;
    case 0xC0FA68: goto LFA68;
    case 0xC0FA6C: goto LFA6C;
    case 0xC0FA78: goto LFA78;
    default: break;
    }
    /* C0FA33 rep */
    L_rep(0x20);
    /* C0FA35 lda */
    L_lda(16, 0x0);
    /* C0FA38 tax */
    L_tax(16, 16);
LFA39:;
    /* C0FA39 sta */
    ram16_set((0x000000 + c->x), L_a(16));
    /* C0FA3D inx */
    L_setx(16, L_in(16, L_x(16)));
    /* C0FA3E inx */
    L_setx(16, L_in(16, L_x(16)));
    /* C0FA3F cpx */
    L_cmp(16, L_x(16), 0x2000);
    /* C0FA42 bne */
    if (!(c->p & FZ)) goto LFA39;
    /* C0FA44 jsl */
    if (!CallLongC(0xC3A303, 0xC0FA48)) return;
LFA48:;
    /* C0FA48 jsl */
    if (!CallLongC(0xC10087, 0xC0FA4C)) return;
LFA4C:;
    /* C0FA4C jsl */
    if (!CallLongC(0xC100A2, 0xC0FA50)) return;
LFA50:;
    /* C0FA50 lda */
    L_lda(16, 0xFFFF);
    /* C0FA53 sta */
    ram16_set(0x0018, L_a(16));
    /* C0FA55 stz */
    ram16_set(0x0016, 0);
    /* C0FA57 sep */
    L_sep(0x20);
    /* C0FA59 lda */
    L_lda(8, 0x80);
    /* C0FA5B sta */
    WriteLong8((((uint32_t)c->db << 16) | 0x2100), L_a(8));
    /* C0FA5E rep */
    L_rep(0x20);
    /* C0FA60 jsl */
    if (!CallLongC(0xC0154B, 0xC0FA64)) return;
LFA64:;
    /* C0FA64 jsl */
    if (!CallLongC(0xC01582, 0xC0FA68)) return;
LFA68:;
    /* C0FA68 jsl */
    if (!CallLongC(0xC020FA, 0xC0FA6C)) return;
LFA6C:;
    /* C0FA6C cli */
    /* cli */
    /* C0FA6D lda */
    L_lda(16, 0x1000);
    /* C0FA70 sta */
    ram16_set(0x00B9, L_a(16));
    /* C0FA72 stz */
    ram16_set(0x001A, 0);
    /* C0FA74 jsl */
    if (!CallLongC(0xC00D34, 0xC0FA78)) return;
LFA78:;
    /* C0FA78 inc */
    { uint16_t t = L_inc(16, ram16(0x0016)); ram16_set(0x0016, t); }
    /* C0FA7A inc */
    { uint16_t t = L_inc(16, ram16(0x00C0)); ram16_set(0x00C0, t); }
    /* C0FA7C stz */
    ram16_set(0x0018, 0);
    /* C0FA7E jml */
    JumpLong(0xCC0157); return;
}

static void L_C0FA48(void)
{
    Cpu *c = g_cpu;
    (void)c;
    switch (g_entry_pc) {
    case 0xC0FA4C: goto LFA4C;
    case 0xC0FA50: goto LFA50;
    case 0xC0FA64: goto LFA64;
    case 0xC0FA68: goto LFA68;
    case 0xC0FA6C: goto LFA6C;
    case 0xC0FA78: goto LFA78;
    default: break;
    }
    /* C0FA48 jsl */
    if (!CallLongC(0xC10087, 0xC0FA4C)) return;
LFA4C:;
    /* C0FA4C jsl */
    if (!CallLongC(0xC100A2, 0xC0FA50)) return;
LFA50:;
    /* C0FA50 lda */
    L_lda(16, 0xFFFF);
    /* C0FA53 sta */
    ram16_set(0x0018, L_a(16));
    /* C0FA55 stz */
    ram16_set(0x0016, 0);
    /* C0FA57 sep */
    L_sep(0x20);
    /* C0FA59 lda */
    L_lda(8, 0x80);
    /* C0FA5B sta */
    WriteLong8((((uint32_t)c->db << 16) | 0x2100), L_a(8));
    /* C0FA5E rep */
    L_rep(0x20);
    /* C0FA60 jsl */
    if (!CallLongC(0xC0154B, 0xC0FA64)) return;
LFA64:;
    /* C0FA64 jsl */
    if (!CallLongC(0xC01582, 0xC0FA68)) return;
LFA68:;
    /* C0FA68 jsl */
    if (!CallLongC(0xC020FA, 0xC0FA6C)) return;
LFA6C:;
    /* C0FA6C cli */
    /* cli */
    /* C0FA6D lda */
    L_lda(16, 0x1000);
    /* C0FA70 sta */
    ram16_set(0x00B9, L_a(16));
    /* C0FA72 stz */
    ram16_set(0x001A, 0);
    /* C0FA74 jsl */
    if (!CallLongC(0xC00D34, 0xC0FA78)) return;
LFA78:;
    /* C0FA78 inc */
    { uint16_t t = L_inc(16, ram16(0x0016)); ram16_set(0x0016, t); }
    /* C0FA7A inc */
    { uint16_t t = L_inc(16, ram16(0x00C0)); ram16_set(0x00C0, t); }
    /* C0FA7C stz */
    ram16_set(0x0018, 0);
    /* C0FA7E jml */
    JumpLong(0xCC0157); return;
}


/* ===== round 5: more lifted routines (called from native code, no hook before) ===== */
static void L_C0A474(void)
{
    Cpu *c = g_cpu;
    (void)c;
    /* C0A474 lda */
    L_lda(16, ReadLong16(dp_ptr(0x6A)));
    /* C0A476 bmi */
    if ((c->p & FN)) goto LA479;
    /* C0A478 rtl */
    Ret_RTL(); return;
LA479:;
    /* C0A479 lda */
    L_lda(16, ReadLong16(dp_ptr(0x6A)));
    /* C0A47B bit */
    L_bit_imm(16, 0x800);
    /* C0A47E beq */
    if ((c->p & FZ)) goto LA485;
    /* C0A480 jsl */
    CallLong(0xC0A7FA);
    /* C0A484 rtl */
    Ret_RTL(); return;
LA485:;
    /* C0A485 ldy */
    L_ldy(16, 0x52);
    /* C0A488 lda */
    L_lda(16, ReadLong16((dp_ptr(0x6A) + c->y)));
    /* C0A48A bit */
    L_bit_imm(16, 0x1);
    /* C0A48D beq */
    if ((c->p & FZ)) goto LA4BA;
    /* C0A48F ldy */
    L_ldy(16, 0x2);
    /* C0A492 lda */
    L_lda(16, ReadLong16((dp_ptr(0x6A) + c->y)));
    /* C0A494 bit */
    L_bit_imm(16, 0x80);
    /* C0A497 beq */
    if ((c->p & FZ)) goto LA4A3;
    /* C0A499 jsl */
    CallLong(0xC0A5C9);
    /* C0A49D jsl */
    CallLong(0xC0C055);
    /* C0A4A1 bra */
    goto LA4C2;
LA4A3:;
    /* C0A4A3 ldy */
    L_ldy(16, 0x52);
    /* C0A4A6 lda */
    L_lda(16, ReadLong16((dp_ptr(0x6A) + c->y)));
    /* C0A4A8 bit */
    L_bit_imm(16, 0x800);
    /* C0A4AB bne */
    if (!(c->p & FZ)) goto LA4C2;
    /* C0A4AD jsl */
    CallLong(0xC0A834);
    /* C0A4B1 jsl */
    CallLong(0xC0A5C9);
    /* C0A4B5 jsl */
    CallLong(0xC0A570);
    /* C0A4B9 rtl */
    Ret_RTL(); return;
LA4BA:;
    /* C0A4BA jsl */
    CallLong(0xC0A5C9);
    /* C0A4BE jsl */
    CallLong(0xC0C01C);
LA4C2:;
    /* C0A4C2 jsl */
    CallLong(0xC0A2B8);
    /* C0A4C6 jsl */
    CallLong(0xC0A380);
    /* C0A4CA jsl */
    CallLong(0xC0A228);
    /* C0A4CE jsl */
    CallLong(0xC0A570);
    /* C0A4D2 jsl */
    CallLong(0xC0A6FD);
    /* C0A4D6 jsl */
    CallLong(0xC0A4F7);
    /* C0A4DA ldy */
    L_ldy(16, 0x7E);
    /* C0A4DD lda */
    L_lda(16, ReadLong16((dp_ptr(0x6A) + c->y)));
    /* C0A4DF and */
    L_and(16, 0xFF00);
    /* C0A4E2 bne */
    if (!(c->p & FZ)) goto LA4F6;
    /* C0A4E4 ldy */
    L_ldy(16, 0x52);
    /* C0A4E7 lda */
    L_lda(16, ReadLong16((dp_ptr(0x6A) + c->y)));
    /* C0A4E9 bit */
    L_bit_imm(16, 0x800);
    /* C0A4EC bne */
    if (!(c->p & FZ)) goto LA4F6;
    /* C0A4EE jsl */
    CallLong(0xC0A98E);
    /* C0A4F2 jsl */
    CallLong(0xC0986A);
LA4F6:;
    /* C0A4F6 rtl */
    Ret_RTL(); return;
}

static void L_C0B54E(void)
{
    Cpu *c = g_cpu;
    (void)c;
    /* C0B54E lda */
    L_lda(16, ram16(0x7E5C80));
    /* C0B552 and */
    L_and(16, 0xFFFD);
    /* C0B555 sta */
    ram16_set(0x7E5C80, L_a(16));
    /* C0B559 jsl */
    CallLong(0xC0BFA9);
    /* C0B55D jsl */
    CallLong(0xC0BF70);
    /* C0B561 ldy */
    L_ldy(16, 0xB2);
    /* C0B564 sep */
    L_sep(0x20);
    /* C0B566 lda */
    L_lda(8, ReadLong8((dp_ptr(0x6A) + c->y)));
    /* C0B568 sta */
    ram8_set(0x7E5BFE, L_a(8));
    /* C0B56C iny */
    L_sety(16, L_in(16, L_y(16)));
    /* C0B56D lda */
    L_lda(8, ReadLong8((dp_ptr(0x6A) + c->y)));
    /* C0B56F sta */
    ram8_set(0x7E5C00, L_a(8));
    /* C0B573 rep */
    L_rep(0x20);
    /* C0B575 lda */
    L_lda(16, ram16(0x7E5BFE));
    /* C0B579 bit */
    L_bit_imm(16, 0x80);
    /* C0B57C beq */
    if ((c->p & FZ)) goto LB596;
    /* C0B57E lda */
    L_lda(16, ram16(0x7E5C00));
    /* C0B582 bit */
    L_bit_imm(16, 0x80);
    /* C0B585 beq */
    if ((c->p & FZ)) goto LB596;
    /* C0B587 jsl */
    CallLong(0xC0B94D);
    /* C0B58B lda */
    L_lda(16, ram16(0x7E5C80));
    /* C0B58F ora */
    L_ora(16, 0x2);
    /* C0B592 sta */
    ram16_set(0x7E5C80, L_a(16));
LB596:;
    /* C0B596 rtl */
    Ret_RTL(); return;
}

static void L_C0B5E2(void)
{
    Cpu *c = g_cpu;
    (void)c;
    /* C0B5E2 lda */
    L_lda(16, ram16(0x7E5C80));
    /* C0B5E6 and */
    L_and(16, 0xFFF7);
    /* C0B5E9 sta */
    ram16_set(0x7E5C80, L_a(16));
    /* C0B5ED jsl */
    CallLong(0xC0BF37);
    /* C0B5F1 jsl */
    CallLong(0xC0BF70);
    /* C0B5F5 ldy */
    L_ldy(16, 0xB1);
    /* C0B5F8 sep */
    L_sep(0x20);
    /* C0B5FA lda */
    L_lda(8, ReadLong8((dp_ptr(0x6A) + c->y)));
    /* C0B5FC sta */
    ram8_set(0x7E5BFE, L_a(8));
    /* C0B600 ldy */
    L_ldy(16, 0xB2);
    /* C0B603 lda */
    L_lda(8, ReadLong8((dp_ptr(0x6A) + c->y)));
    /* C0B605 sta */
    ram8_set(0x7E5C00, L_a(8));
    /* C0B609 rep */
    L_rep(0x20);
    /* C0B60B lda */
    L_lda(16, ram16(0x7E5BFE));
    /* C0B60F bit */
    L_bit_imm(16, 0x80);
    /* C0B612 beq */
    if ((c->p & FZ)) goto LB62C;
    /* C0B614 lda */
    L_lda(16, ram16(0x7E5C00));
    /* C0B618 bit */
    L_bit_imm(16, 0x80);
    /* C0B61B beq */
    if ((c->p & FZ)) goto LB62C;
    /* C0B61D jsl */
    CallLong(0xC0B964);
    /* C0B621 lda */
    L_lda(16, ram16(0x7E5C80));
    /* C0B625 ora */
    L_ora(16, 0x8);
    /* C0B628 sta */
    ram16_set(0x7E5C80, L_a(16));
LB62C:;
    /* C0B62C rtl */
    Ret_RTL(); return;
}

static void L_C0FBA6(void)
{
    Cpu *c = g_cpu;
    (void)c;
    switch (g_entry_pc) {
    case 0xC0FBB3: goto LFBB3;
    case 0xC0FBC6: goto LFBC6;
    default: break;
    }
    /* C0FBA6 lda */
    L_lda(16, ram16(0x00B9));
    /* C0FBA8 ora */
    L_ora(16, 0x800);
    /* C0FBAB sta */
    ram16_set(0x00B9, L_a(16));
    /* C0FBAD stz */
    ram16_set(0x0016, 0);
    /* C0FBAF jsl */
    if (!CallLongC(0xC00BD6, 0xC0FBB3)) return;
LFBB3:;
    /* C0FBB3 inc */
    { uint16_t t = L_inc(16, ram16(0x0016)); ram16_set(0x0016, t); }
    /* C0FBB5 inc */
    { uint16_t t = L_inc(16, ram16(0x00C0)); ram16_set(0x00C0, t); }
    /* C0FBB7 rep */
    L_rep(0x30);
    /* C0FBB9 phx */
    L_push(16, L_x(16));
    /* C0FBBA pha */
    L_push(16, L_a(16));
    /* C0FBBB ldx */
    L_ldx(16, 0x1);
LFBBE:;
    /* C0FBBE lda */
    L_lda(16, ram16(0x0036));
    JumpLong(0xC0FBC1); return;
LFBC6:;
    /* C0FBC6 dex */
    L_setx(16, L_de(16, L_x(16)));
    /* C0FBC7 bne */
    if (!(c->p & FZ)) goto LFBBE;
    /* C0FBC9 pla */
    L_pla(16);
    /* C0FBCA plx */
    L_plx(16);
    /* C0FBCB rep */
    L_rep(0x30);
    /* C0FBCD jml */
    JumpLong(0xCC273E); return;
}


#define HOOKS_C0B \
    { 0xC0A474, "L_C0A474", L_C0A474, FM | FX, 0, 0 }, \
    { 0xC0B54E, "L_C0B54E", L_C0B54E, FM | FX, 0, 0 }, \
    { 0xC0B5E2, "L_C0B5E2", L_C0B5E2, FM | FX, 0, 0 }, \
    { 0xC0FBA6, "L_C0FBA6", L_C0FBA6, FM | FX, 0, NO_SHADOW }, \
    { 0xC0FBB3, "L_C0FBA6@FBB3", L_C0FBA6, 0, 0, NO_SHADOW }, \
    { 0xC0FBC6, "L_C0FBA6@FBC6", L_C0FBA6, 0, 0, NO_SHADOW }, \
    { 0x00FA00, "ResetBoot", ResetBoot, 0, 0, NO_SHADOW | EMU_OK }, \
    { 0xC0FA33, "L_C0FA33", L_C0FA33, FX, 0, NO_SHADOW }, \
    { 0xC0FA48, "L_C0FA33@FA48", L_C0FA33, 0, 0, NO_SHADOW }, \
    { 0xC0FA4C, "L_C0FA33@FA4C", L_C0FA33, 0, 0, NO_SHADOW }, \
    { 0xC0FA50, "L_C0FA33@FA50", L_C0FA33, 0, 0, NO_SHADOW }, \
    { 0xC0FA64, "L_C0FA33@FA64", L_C0FA33, 0, 0, NO_SHADOW }, \
    { 0xC0FA68, "L_C0FA33@FA68", L_C0FA33, 0, 0, NO_SHADOW }, \
    { 0xC0FA6C, "L_C0FA33@FA6C", L_C0FA33, 0, 0, NO_SHADOW }, \
    { 0xC0FA78, "L_C0FA33@FA78", L_C0FA33, 0, 0, NO_SHADOW }, \
    { 0xC0FA48, "L_C0FA48", L_C0FA48, FM | FX, 0, NO_SHADOW }, \
    { 0xC0FA4C, "L_C0FA48@FA4C", L_C0FA48, 0, 0, NO_SHADOW }, \
    { 0xC0FA50, "L_C0FA48@FA50", L_C0FA48, 0, 0, NO_SHADOW }, \
    { 0xC0FA64, "L_C0FA48@FA64", L_C0FA48, 0, 0, NO_SHADOW }, \
    { 0xC0FA68, "L_C0FA48@FA68", L_C0FA48, 0, 0, NO_SHADOW }, \
    { 0xC0FA6C, "L_C0FA48@FA6C", L_C0FA48, 0, 0, NO_SHADOW }, \
    { 0xC0FA78, "L_C0FA48@FA78", L_C0FA48, 0, 0, NO_SHADOW }, \
    { 0xC0AC6E, "L_C0AC6E", L_C0AC6E, FM | FX, 0, 0 }, \
    { 0xC0DBA0, "L_C0DBA0", L_C0DBA0, FM | FX, 0, 0 }, \
    { 0xC0FD42, "L_C0FD42", L_C0FD42, FM | FX, 0, NO_SHADOW }, \
    { 0xC0FD46, "L_C0FD42@FD46", L_C0FD42, 0, 0, NO_SHADOW }, \
    { 0xC0FD4A, "L_C0FD42@FD4A", L_C0FD42, 0, 0, NO_SHADOW }, \
    { 0xC0FD57, "L_C0FD42@FD57", L_C0FD42, 0, 0, NO_SHADOW }, \
    { 0xC0FD6A, "L_C0FD42@FD6A", L_C0FD42, 0, 0, NO_SHADOW }, \
    { 0xC0FB11, "StageWaitB", StageWaitPrologue, 0, 0, NO_SHADOW }, \
    { 0xC0FC95, "StageWaitA", StageWaitPrologue, 0, 0, NO_SHADOW }, \
    { 0xC0A834, "L_C0A834", L_C0A834, FM | FX, 0, 0 }, \
    { 0xC0AFAF, "L_C0AFAF", L_C0AFAF, FM | FX, 0, 0 }, \
    { 0xC0B951, "L_C0B951", L_C0B951, FM | FX, 0, 0 }, \
    { 0xC0B968, "L_C0B968", L_C0B968, FM | FX, 0, 0 }, \
    { 0xC0C67F, "L_C0C67F", L_C0C67F, FM | FX, 0, 0 }, \
    { 0xC0C6F0, "L_C0C6F0", L_C0C6F0, FM | FX, 0, 0 }, \
    { 0xC0C761, "L_C0C761", L_C0C761, FM | FX, 0, 0 }, \
    { 0xC0C7D2, "L_C0C7D2", L_C0C7D2, FM | FX, 0, 0 }, \
    { 0xC0CA11, "L_C0CA11", L_C0CA11, FM | FX, 0, 0 }, \
    { 0xC0CAC4, "L_C0CAC4", L_C0CAC4, FM | FX, 0, 0 }, \
    { 0xC0CB06, "L_C0CB06", L_C0CB06, FM | FX, 0, 0 }, \
    { 0xC0CB48, "L_C0CB48", L_C0CB48, FM | FX, 0, 0 }, \
    { 0xC0CB8A, "L_C0CB8A", L_C0CB8A, FM | FX, 0, 0 }, \
    { 0xC0CCCC, "L_C0CCCC", L_C0CCCC, FM | FX, 0, 0 }, \
    { 0xC0E42E, "L_C0E42E", L_C0E42E, FM | FX, 0, 0 }, \
    { 0xC0E432, "L_C0E432", L_C0E432, FX, 0, 0 }, \
    { 0xC0AC4B, "L_C0AC4B", L_C0AC4B, FM | FX, 0, 0 }, \
    { 0xC0AC8D, "L_C0AC8D", L_C0AC8D, FM | FX, 0, 0 }, \
    { 0xC0B155, "L_C0B155", L_C0B155, FM | FX, 0, 0 }, \
    { 0xC0B1F8, "L_C0B1F8", L_C0B1F8, FX, 0, 0 }, \
    { 0xC0D7B2, "L_C0D7B2", L_C0D7B2, FM | FX, 0, 0 }, \
    { 0xC0DB1D, "L_C0DB1D", L_C0DB1D, FM | FX, 0, 0 }, \
    { 0xC0ACD4, "L_C0ACD4", L_C0ACD4, FM | FX, 0, 0 }, \
    { 0xC0CBCC, "L_C0CBCC", L_C0CBCC, FM | FX, 0, 0 }, \
    { 0xC0CE59, "L_C0CE59", L_C0CE59, FM | FX, 0, 0 }, \
    { 0xC0D5BB, "L_C0D5BB", L_C0D5BB, FM | FX, 0, 0 }, \
    { 0xC0FA82, "L_C0FA82", L_C0FA82, FM | FX, 0, NO_SHADOW }, \
    { 0xC0FAA1, "L_C0FA82@FAA1", L_C0FA82, 0, 0, NO_SHADOW }, \
    { 0xC0FAA5, "L_C0FA82@FAA5", L_C0FA82, 0, 0, NO_SHADOW }, \
    { 0xC0FAA9, "L_C0FAA9", L_C0FAA9, FM | FX, 0, NO_SHADOW }, \
    { 0xC0FAB2, "L_C0FAA9@FAB2", L_C0FAA9, 0, 0, NO_SHADOW }, \
    { 0xC0FACA, "L_C0FAA9@FACA", L_C0FAA9, 0, 0, NO_SHADOW }, \
    { 0xC0FAD8, "L_C0FAA9@FAD8", L_C0FAA9, 0, 0, NO_SHADOW }, \
    { 0xC0FADC, "L_C0FAA9@FADC", L_C0FAA9, 0, 0, NO_SHADOW }, \
    { 0xC0FAE0, "L_C0FAA9@FAE0", L_C0FAA9, 0, 0, NO_SHADOW }, \
    { 0xC0FAE4, "L_C0FAA9@FAE4", L_C0FAA9, 0, 0, NO_SHADOW }, \
    { 0xC0FAE8, "L_C0FAA9@FAE8", L_C0FAA9, 0, 0, NO_SHADOW }, \
    { 0xC0FAEF, "L_C0FAA9@FAEF", L_C0FAA9, 0, 0, NO_SHADOW }, \
    { 0xC0FAF3, "L_C0FAA9@FAF3", L_C0FAA9, 0, 0, NO_SHADOW }, \
    { 0xC0FAF7, "L_C0FAA9@FAF7", L_C0FAA9, 0, 0, NO_SHADOW }, \
    { 0xC0FAFB, "L_C0FAA9@FAFB", L_C0FAA9, 0, 0, NO_SHADOW }, \
    { 0xC0FAFF, "L_C0FAA9@FAFF", L_C0FAA9, 0, 0, NO_SHADOW }, \
    { 0xC0FB03, "L_C0FAA9@FB03", L_C0FAA9, 0, 0, NO_SHADOW }, \
    { 0xC0FB07, "L_C0FAA9@FB07", L_C0FAA9, 0, 0, NO_SHADOW }, \
    { 0xC0FB0B, "L_C0FAA9@FB0B", L_C0FAA9, 0, 0, NO_SHADOW }, \
    { 0xC0FB0F, "L_C0FAA9@FB0F", L_C0FAA9, 0, 0, NO_SHADOW }, \
    { 0xC0FBFA, "L_C0FBFA", L_C0FBFA, FX, 0, NO_SHADOW }, \
    { 0xC0FC0B, "L_C0FBFA@FC0B", L_C0FBFA, 0, 0, NO_SHADOW }, \
    { 0xC0FC0F, "L_C0FBFA@FC0F", L_C0FBFA, 0, 0, NO_SHADOW }, \
    { 0xC0FC13, "L_C0FBFA@FC13", L_C0FBFA, 0, 0, NO_SHADOW }, \
    { 0xC0FC1C, "L_C0FBFA@FC1C", L_C0FBFA, 0, 0, NO_SHADOW }, \
    { 0xC0FC25, "L_C0FBFA@FC25", L_C0FBFA, 0, 0, NO_SHADOW }, \
    { 0xC0FC3D, "L_C0FBFA@FC3D", L_C0FBFA, 0, 0, NO_SHADOW }, \
    { 0xC0FC4B, "L_C0FBFA@FC4B", L_C0FBFA, 0, 0, NO_SHADOW }, \
    { 0xC0FC4F, "L_C0FBFA@FC4F", L_C0FBFA, 0, 0, NO_SHADOW }, \
    { 0xC0FC53, "L_C0FBFA@FC53", L_C0FBFA, 0, 0, NO_SHADOW }, \
    { 0xC0FC57, "L_C0FBFA@FC57", L_C0FBFA, 0, 0, NO_SHADOW }, \
    { 0xC0FC5B, "L_C0FBFA@FC5B", L_C0FBFA, 0, 0, NO_SHADOW }, \
    { 0xC0FC62, "L_C0FBFA@FC62", L_C0FBFA, 0, 0, NO_SHADOW }, \
    { 0xC0FC66, "L_C0FBFA@FC66", L_C0FBFA, 0, 0, NO_SHADOW }, \
    { 0xC0FC6A, "L_C0FBFA@FC6A", L_C0FBFA, 0, 0, NO_SHADOW }, \
    { 0xC0FC6E, "L_C0FBFA@FC6E", L_C0FBFA, 0, 0, NO_SHADOW }, \
    { 0xC0FC72, "L_C0FBFA@FC72", L_C0FBFA, 0, 0, NO_SHADOW }, \
    { 0xC0FC76, "L_C0FBFA@FC76", L_C0FBFA, 0, 0, NO_SHADOW }, \
    { 0xC0FC7A, "L_C0FBFA@FC7A", L_C0FBFA, 0, 0, NO_SHADOW }, \
    { 0xC0FC7E, "L_C0FBFA@FC7E", L_C0FBFA, 0, 0, NO_SHADOW }, \
    { 0xC0FC82, "L_C0FBFA@FC82", L_C0FBFA, 0, 0, NO_SHADOW }, \
    { 0xC0FC86, "L_C0FBFA@FC86", L_C0FBFA, 0, 0, NO_SHADOW }, \
    { 0xC0FC8A, "L_C0FBFA@FC8A", L_C0FBFA, 0, 0, NO_SHADOW }, \
    { 0xC0AE98, "L_C0AE98", L_C0AE98, FM | FX, 0, 0 }, \
    { 0xC0CA26, "L_C0CA26", L_C0CA26, FM | FX, 0, 0 }, \
    { 0xC0CA75, "L_C0CA75", L_C0CA75, FM | FX, 0, 0 }, \
    { 0xC0CE91, "L_C0CE91", L_C0CE91, FM | FX, 0, 0 }, \
    { 0xC0CF7C, "L_C0CF7C", L_C0CF7C, FM | FX, 0, 0 }, \
    { 0xC0CFC2, "L_C0CFC2", L_C0CFC2, FM | FX, 0, 0 }, \
    { 0xC0D008, "L_C0D008", L_C0D008, FM | FX, 0, 0 }, \
    { 0xC0D04E, "L_C0D04E", L_C0D04E, FM | FX, 0, 0 }, \
    { 0xC0D52B, "L_C0D52B", L_C0D52B, FM | FX, 0, 0 }, \
    { 0xC0D6A8, "L_C0D6A8", L_C0D6A8, FM | FX, 0, 0 }, \
    { 0xC0D6FC, "L_C0D6FC", L_C0D6FC, FM | FX, 0, 0 }, \
    { 0xC0D716, "L_C0D716", L_C0D716, FM | FX, 0, 0 }, \
    { 0xC0D730, "L_C0D730", L_C0D730, FM | FX, 0, 0 }, \
    { 0xC0D74A, "L_C0D74A", L_C0D74A, FM | FX, 0, 0 }, \
    { 0xC0D764, "L_C0D764", L_C0D764, FM | FX, 0, 0 }, \
    { 0xC0D77E, "L_C0D77E", L_C0D77E, FM | FX, 0, 0 }, \
    { 0xC0D798, "L_C0D798", L_C0D798, FM | FX, 0, 0 }, \
    { 0xC0D7CC, "L_C0D7CC", L_C0D7CC, FM | FX, 0, 0 }, \
    { 0xC0D7F3, "L_C0D7F3", L_C0D7F3, FM | FX, 0, 0 }, \
    { 0xC0DD76, "L_C0DD76", L_C0DD76, FM | FX, 0, 0 }, \
    { 0xC0DE13, "L_C0DE13", L_C0DE13, FM | FX, 0, 0 }, \
    { 0xC0E651, "L_C0E651", L_C0E651, FX, 0, 0 }, \
    { 0xC0F05B, "L_C0F05B", L_C0F05B, FM | FX, 0, 0 }, \
    { 0xC0F23B, "L_C0F23B", L_C0F23B, FM | FX, 0, 0 }, \
    { 0xC0F36F, "L_C0F36F", L_C0F36F, FM | FX, 0, 0 }, \
    { 0xC0F3C2, "L_C0F3C2", L_C0F3C2, FX, 0, 0 }, \
    { 0xC0F50D, "L_C0F50D", L_C0F50D, FM | FX, 0, 0 }, \
    { 0xC0F7EE, "L_C0F7EE", L_C0F7EE, FM | FX, 0, 0 }, \
    { 0xC0F8B3, "L_C0F8B3", L_C0F8B3, FM | FX, 0, 0 }, \
    { 0xC0FBD1, "L_C0FBD1", L_C0FBD1, FX, 0, 0 }, \
    { 0xC0FD7C, "L_C0FD7C", L_C0FD7C, FM | FX, 0, 0 }, \
    { 0xC0AF76, "ObjStopAll", ObjStopAll, FM | FX, 0, 0 }, \
    { 0xC0B94D, "StopSnapX", StopSnapX, FM | FX, 0, 0 }, \
    { 0xC0B964, "StopSnapY", StopSnapY, FM | FX, 0, 0 }, \
    { 0xC0F02A, "PpuRegsFromTable", PpuRegsFromTable, FM | FX, 0, 0 }, \
    { 0xC0CD53, "ObjFollowRoute", ObjFollowRoute, FM | FX, 0, 0 }, \
    { 0xC0F64D, "DmaSetupF64D", DmaSetupF64D, FM | FX, 0, 0 }, \
    { 0xC0F314, "DmaSetupF314", DmaSetupF314, FM | FX, 0, 0 }, \
    { 0xC0F2F5, "DmaSetupF2F5", DmaSetupF2F5, FM | FX, 0, 0 }, \
    { 0xC0F815, "DmaSetupF815", DmaSetupF815, FM | FX, 0, 0 }, \
    { 0xC0F601, "SetupMaps76", SetupMaps76, FM | FX, 0, 0 }, \
    { 0xC0F1E0, "SetupCellBitmaps", SetupCellBitmaps, FM | FX, 0, 0 }, \
    { 0xC0E303, "BlastClearAll", BlastClearAll, FM | FX, 0, 0 }, \
    { 0xC0F3E4, "StageSetupAll", StageSetupAll, FM | FX, 0, 0 }, \
    { 0xC0E3D3, "BlastClearCellA", BlastClearCellA, FM | FX, 0, 0 }, \
    { 0xC0F5D3, "ScrollDefaults", ScrollDefaults, FM | FX, 0, 0 }, \
    { 0xC0F354, "VramClear5800",   VramClear5800,   FM | FX, 0, 0 }, \
    { 0xC0F415, "ClearCellList",   ClearCellList,   FM | FX, 0, 0 }, \
    { 0xC0E318, "BlastClearC4",    BlastClearC4,    FM | FX, 0, 0 }, \
    { 0xC0E355, "BlastClear88",    BlastClear88,    FM | FX, 0, 0 }, \
    { 0xC0E394, "BlastClear4C",    BlastClear4C,    FM | FX, 0, 0 }, \
    { 0xC0E3E7, "BlastClear10",    BlastClear10,    FM | FX, 0, 0 }, \
    { 0xC0C9A8, "ObjBlastReact2",  ObjBlastReact2,  FM | FX, 0, 0 }, \
    { 0xC0A7FA, "ObjFreeze",       ObjFreeze,       FM | FX, 0, 0 }, \
    { 0xC0D9F0, "CellNearObject",  CellNearObject,  FM | FX, 0, 0 }, \
    { 0xC0D88F, "RespawnAnimStep", RespawnAnimStep, FM | FX, 0, 0 }, \
    { 0xC0D98D, "RespawnPick",     RespawnPick,     FM | FX, 0, 0 }, \
    { 0xC0FE20, "NmiStageUploads", NmiStageUploads, FM | FX, 0, 0 }, \
    { 0xC0A329, "ObjAccelX",       ObjAccelX,       FM | FX, 0, 0 }, \
    { 0xC0A2B8, "ObjAccel",        ObjAccel,        FM | FX, 0, 0 }, \
    { 0xC0A228, "ObjReachTarget",  ObjReachTarget,  FM | FX, 0, 0 }, \
    { 0xC0D8E8, "StageRespawnTick", StageRespawnTick, FM | FX, 0, 0 }, \
    { 0xC0DA42, "AnimBlocksTick",  AnimBlocksTick,  FM | FX, 0, 0 }, \
    { 0xC0DCDA, "BlockDestroyTick", BlockDestroyTick, FM | FX, 0, 0 }, \
    { 0xC0DCB4, "BlocksDestroyTick", BlocksDestroyTick, FX, 0, 0 }, \
    { 0xC0B819, "ProbeUp",         ProbeUp,         FM | FX, 0, 0 }, \
    { 0xC0AE99, "ProbeRight",      ProbeRight,      FM | FX, 0, 0 }, \
    { 0xC0B2A3, "ProbeLeft",       ProbeLeft,       FM | FX, 0, 0 }, \
    { 0xC0B3D1, "ProbeDown",       ProbeDown,       FM | FX, 0, 0 }, \
    { 0xC0BEFE, "ProbeCornerBR",   ProbeCornerBR,   FM | FX, 0, 0 }, \
    { 0xC0BF37, "ProbeCornerTR",   ProbeCornerTR,   FM | FX, 0, 0 }, \
    { 0xC0BF70, "ProbeCornerTL",   ProbeCornerTL,   FM | FX, 0, 0 }, \
    { 0xC0BFA9, "ProbeCornerBL",   ProbeCornerBL,   FM | FX, 0, 0 }, \
    { 0xC0B8FE, "ScanUp",          ScanUp,          FM | FX, 0, 0 }, \
    { 0xC0B4B6, "ScanDown",        ScanDown,        FM | FX, 0, 0 }, \
    { 0xC0B252, "ScanLeft",        ScanLeft,        FM | FX, 0, 0 }, \
    { 0xC0B380, "ScanRight",       ScanRight,       FM | FX, 0, 0 }, \
    { 0xC0AF7F, "ObjStopX_b",      Object_StopX,        FM | FX, 0, 0 }, \
    { 0xC0AF97, "ObjStopY_b",      Object_StopY,        FM | FX, 0, 0 }, \
    { 0xC0B97B, "SlideTop",        SlideTop,        FM | FX, 0, 0 }, \
    { 0xC0BAA4, "SlideBottom",     SlideBottom,     FM | FX, 0, 0 }, \
    { 0xC0BBCD, "SlideRight",      SlideRight,      FM | FX, 0, 0 }, \
    { 0xC0BCF6, "SlideLeft",       SlideLeft,       FM | FX, 0, 0 },

/* Hooks that are written but not yet exact in A/X/Y/flags at every exit (forced check
 * shows a difference): kept out of the table so the interpreter runs them. */
#define HOOKS_C0B_OFF \
    { 0xC0F8B3, "DmaSetupF8B3", DmaSetupF8B3, FM | FX, 0, 0 }, \
    { 0xC0F50D, "BattleCellRestoreRandom", BattleCellRestoreRandom, FM | FX, 0, 0 }, \
    { 0xC0F60E, "DmaStageGfx",     DmaStageGfx,     FM | FX, 0, 0 }, \
    { 0xC0F428, "BuildRespawnList", BuildRespawnList, FM | FX, 0, 0 }, \
    { 0xC0CD2C, "ObjDirStep",      ObjDirStep,      FM | FX, 0, 0 }, \
    { 0xC0FDEF, "NmiBattleUploads", NmiBattleUploads, FM | FX, 0, 0 }, \
    { 0xC0C628, "ObjMarkStop",     ObjMarkStop,     FM | FX, 0, 0 }, \
    { 0xC0CBF2, "ObjFindExit",     ObjFindExit,     FM | FX, 0, 0 }, \
    { 0xC0CBCC, "ObjExitCheck",    ObjExitCheck,    FM | FX, 0, 0 }, \
    { 0xC0D504, "ObjListPtr",      ObjListPtr,      FM | FX, 0, 0 }, \
    { 0xC0D4BB, "ObjRandomNeighbour", ObjRandomNeighbour, FM | FX, 0, 0 }, \
    { 0xC0D441, "ObjMakeWanderList", ObjMakeWanderList, FM | FX, 0, 0 }, \
    { 0xC0CCCC, "ObjAheadCheck",   ObjAheadCheck,   FM | FX, 0, 0 }, \
    { 0xC0C88B, "NearPlayer1",     NearPlayer1,     FM | FX, 0, 0 }, \
    { 0xC0C8C8, "NearPlayer2",     NearPlayer2,     FM | FX, 0, 0 }, \
    { 0xC0C905, "NearPlayer3",     NearPlayer3,     FM | FX, 0, 0 }, \
    { 0xC0C942, "NearPlayer4",     NearPlayer4,     FM | FX, 0, 0 }, \
    { 0xC0C86D, "ObjNearPlayers",  ObjNearPlayers,  FM | FX, 0, 0 }, \
    { 0xC0C63D, "ObjCountdown",    ObjCountdown,    FM | FX, 0, 0 }, \
    { 0xC0C843, "ObjNearTimer",    ObjNearTimer,    FM | FX, 0, 0 }, \
    { 0xC0C5DB, "ObjStuckTick",    ObjStuckTick,    FM | FX, 0, 0 }, \
    { 0xC0C54B, "ObjWalkerTick",   ObjWalkerTick,   FM | FX, 0, 0 }, \
    { 0xC0CC97, "ObjDirCheck",     ObjDirCheck,     FM | FX, 0, 0 }, \
    { 0xC0C97F, "ObjBlastCheck",   ObjBlastCheck,   FM | FX, 0, 0 }, \
    { 0xC0C990, "ObjBlastReact",   ObjBlastReact,   FM | FX, 0, 0 }, \
    { 0xC0CA11, "PickNearer",      PickNearer,      FM | FX, 0, 0 }, \
    { 0xC0A474, "ObjUpdate",       ObjUpdate,       FM | FX, 0, 0 }, \
    { 0xC0DA60, "AnimBlockTick",   AnimBlockTick,   FM | FX, 0, 0 }, \
    { 0xC0ACD4, "ObjSpawnByWish", ObjSpawnByWish, FM | FX, 0, 0 }, \
    { 0xC0AFAF, "ObjDropBlock", ObjDropBlock, FM | FX, 0, 0 }, \
    { 0xC0B951, "SnapXHook", SnapXHook, FM | FX, 0, 0 }, \
    { 0xC0B968, "SnapYHook", SnapYHook, FM | FX, 0, 0 }, \
    { 0xC0DE13, "BlockReplaceQueue", BlockReplaceQueue, FM | FX, 0, 0 }, \
    { 0xC0A6FD, "ObjTimerUpkeep", ObjTimerUpkeep, FM | FX, 0, 0 }, \
    { 0xC0CE91, "ObjChaseTarget", ObjChaseTarget, FM | FX, 0, 0 }, \
    { 0xC0CDF1, "ObjAheadTurn", ObjAheadTurn, FM | FX, 0, 0 }, \
    { 0xC0CA26, "PickVertical", PickVertical, FM | FX, 0, 0 }, \
    { 0xC0CA75, "PickHorizontal", PickHorizontal, FM | FX, 0, 0 }, \
    { 0xC0CAC4, "EscapeMoveCAC4", EscapeMoveCAC4, FM | FX, 0, 0 }, \
    { 0xC0CB06, "EscapeMoveCB06", EscapeMoveCB06, FM | FX, 0, 0 }, \
    { 0xC0CB48, "EscapeMoveCB48", EscapeMoveCB48, FM | FX, 0, 0 }, \
    { 0xC0CB8A, "EscapeMoveCB8A", EscapeMoveCB8A, FM | FX, 0, 0 }, \
    { 0xC0E651, "ObjPtr70", ObjPtr70, FM | FX, 0, 0 }, \
    { 0xC0E432, "ObjCountByte", ObjCountByte, FM | FX, 0, 0 }, \
    { 0xC0E42E, "ObjPtr70Count", ObjPtr70Count, FM | FX, 0, 0 }, \
    { 0xC0D843, "ArenaShrinkGate", ArenaShrinkGate, FM | FX, 0, 0 }, \
    { 0xC0D5BB, "ArenaShrinkStep", ArenaShrinkStep, FM | FX, 0, 0 }, \
    { 0xC0F05B, "CellMapsAll", CellMapsAll, FM | FX, 0, 0 }, \
    { 0xC0CE32, "ObjWalkerUpkeep", ObjWalkerUpkeep, FM | FX, 0, 0 }, \
    { 0xC0E076, "BlastTableStep", BlastTableStep, FM | FX, 0, 0 }, \
    { 0xC0F4A1, "RecordBattleCells", RecordBattleCells, FM | FX, 0, 0 }, \
    { 0xC0F23B, "DecodeStageRows", DecodeStageRows, FM | FX, 0, 0 }, \
    { 0xC0F36F, "LoadStageHeader", LoadStageHeader, FM | FX, 0, 0 }, \
    { 0xC0DDF7, "CellRestore_c0b", CellRestore_c0b, FM | FX, 0, 0 }, \
    { 0xC0DD76, "BlockGone", BlockGone, FM | FX, 0, 0 }, \
    { 0xC0DD9B, "FindThrownObj", FindThrownObj, FM | FX, 0, 0 }, \
    { 0xC0D008, "PickTarget1", PickTarget1, FM | FX, 0, 0 }, \
    { 0xC0CF7C, "PickTarget2", PickTarget2, FM | FX, 0, 0 }, \
    { 0xC0CFC2, "PickTarget3", PickTarget3, FM | FX, 0, 0 }, \
    { 0xC0D04E, "PickTarget4", PickTarget4, FM | FX, 0, 0 }, \
    { 0xC0D0E7, "ObjSenseA", ObjSenseA, FM | FX, 0, 0 }, \
    { 0xC0D112, "ObjSenseB", ObjSenseB, FM | FX, 0, 0 }, \
    { 0xC0CE59, "ObjSenseC", ObjSenseC, FM | FX, 0, 0 }, \
    { 0xC0D13D, "RayD13D", RayD13D, FM | FX, 0, 0 }, \
    { 0xC0D17B, "RayD17B", RayD17B, FM | FX, 0, 0 }, \
    { 0xC0D1B9, "RayD1B9", RayD1B9, FM | FX, 0, 0 }, \
    { 0xC0D1FC, "RayD1FC", RayD1FC, FM | FX, 0, 0 }, \
    { 0xC0D344, "RayD344", RayD344, FM | FX, 0, 0 }, \
    { 0xC0D382, "RayD382", RayD382, FM | FX, 0, 0 }, \
    { 0xC0D3C0, "RayD3C0", RayD3C0, FM | FX, 0, 0 }, \
    { 0xC0D403, "RayD403", RayD403, FM | FX, 0, 0 }, \
    { 0xC0D23A, "RayPickD23A", RayPickD23A, FM | FX, 0, 0 }, \
    { 0xC0D2BC, "RayPickD2BC", RayPickD2BC, FM | FX, 0, 0 }, \
    { 0xC0A834, "ObjThaw", ObjThaw, FM | FX, 0, 0 }, \
    { 0xC0F3C2, "CopyHeader70", CopyHeader70, FM | FX, 0, 0 }, \
    { 0xC0F7EE, "SetupRunPtrs", SetupRunPtrs, FM | FX, 0, 0 }, \
    /* end */
static const Hook c0b_disabled[] __attribute__((unused)) = { HOOKS_C0B_OFF };
