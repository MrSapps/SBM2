/* Routines translated by the c1a work item (see docs/port-parallel.md, round 2).
 * Included by game.c after the shared helpers. */

/* sta.b [$85],y with 16-bit A */
static void n85w(uint16_t y, uint16_t v) { ind16_set(0x85, y, v); }

/* Writes the long pointer bytes (3) of a routine address at [$85]+y. */
static void n85ptr(uint16_t y, uint32_t addr)
{
    ind8_set(0x85, y, addr & 0xFF);
    ind8_set(0x85, y + 1, (addr >> 8) & 0xFF);
    ind8_set(0x85, y + 2, (addr >> 16) & 0xFF);
}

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

/* C1:05F7  For every object of the list $7E2620: wish bits (ObjWish) ->
 * target cell offset (+/-2, +/-$80 from +$A8) into $7E2720 (0 without wish). */
static void sub_C105F7(void)
{
    ram8_set(0x6C, 0x7E);
    ram16_set(0x1C, 0);
    fv = GetFlag(FV);
    for (;;) {
        uint16_t x = ram16(0x1C);
        uint16_t p = ram16(0x7E2620 + x);
        g_cpu->a = p; g_cpu->x = x;
        if (p == 0xFFFF) break;
        ram16_set(0x6A, p);
        CallLong(0xC0A8D3);              /* ObjWish */
        fv = GetFlag(FV);
        uint16_t w = ram16(0x7E5BFC);
        x = ram16(0x1C);
        if (!w) {
            ram16_set(0x7E2720 + x, 0);
        } else {
            uint16_t d = 2;
            if (!(w & 0x100)) {
                d = 0xFFFE;
                if (!(w & 0x200)) {
                    d = 0x80;
                    if (!(w & 0x400)) d = 0xFF80;
                }
            }
            ram16_set(0x7E2720 + x, adc16(d, obj_r(0xA8), 0));
            g_cpu->y = 0xA8;
        }
        ram16_set(0x1C, ram16(0x1C) + 2);
    }
    SetFlag(FC, 1);
    SetFlag(FV, fv);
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

/* C1:0169 / C1:01A0  Horizontal step: when +$FA is 0, takes the tile at
 * ($7E5C2C, y); unless it is $43, updates graphics and the remembered pos. */
static void objstep_x(uint32_t helper)
{
    Cpu *c = g_cpu;
    c->y = 0xFA;
    c->a = ind8(0x6A, 0xFA); SetNZ16(c->a);
    if (ind8(0x6A, 0xFA) == 0) {
        ram16_set(0x4A, ram16(0x7E5C2C));
        ram16_set(0x4C, obj_r(0x18));
        c->y = 0x18;
        CallLong(0xC0BFE2);              /* MapTileAtXY */
        c->x = c->a;
        cmp16(c->a, 0x43);
        if (c->a == 0x43) { SetFlag(FC, 1); SetNZ16(0); Ret_RTL(); return; }
        SetFlag(FC, fc); SetNZ16((uint16_t)(c->a - 0x43));
        CallLong(helper);
        CallLong(0xC0A4F7);              /* ObjCellGfx */
        CallLong(0xC1C6CE);
        CallLong(0xC10143);
    }
    Ret_RTL();
}
static void sub_C10169(void) { objstep_x(0xC0B94D); }
static void sub_C101A0(void) { objstep_x(0xC0B94D); }

/* C1:01D7 / C1:020E  Vertical step, same with ($x, $7E5C30). */
static void objstep_y(void)
{
    Cpu *c = g_cpu;
    c->y = 0xFA;
    c->a = ind8(0x6A, 0xFA); SetNZ16(c->a);
    if (ind8(0x6A, 0xFA) == 0) {
        ram16_set(0x4C, ram16(0x7E5C30));
        ram16_set(0x4A, obj_r(0x10));
        c->y = 0x10;
        CallLong(0xC0BFE2);              /* MapTileAtXY */
        c->x = c->a;
        cmp16(c->a, 0x43);
        if (c->a == 0x43) { SetFlag(FC, 1); SetNZ16(0); Ret_RTL(); return; }
        SetFlag(FC, fc); SetNZ16((uint16_t)(c->a - 0x43));
        CallLong(0xC0B964);
        CallLong(0xC0A4F7);
        CallLong(0xC1C6CE);
        CallLong(0xC10156);
    }
    Ret_RTL();
}
static void sub_C101D7(void) { objstep_y(); }
static void sub_C1020E(void) { objstep_y(); }

/* C1:0087 / C1:00A2  Write (register, value) byte pairs from a ROM list to
 * $4200+reg / $2100+reg until reg = $FF. */
static void regs_from_list(uint32_t list, uint16_t base)
{
    uint16_t x = 0;
    uint16_t yl = g_cpu->y & 0xFF;
    for (;;) {
        uint8_t r = PeekLong8(list + x);
        if (r == 0xFF) break;
        yl = r;
        ppu_w(base + r, PeekLong8(list + x + 1));
        x += 2;
    }
    g_cpu->y = yl;
    g_cpu->a = (g_cpu->a & 0xFF00) | 0xFF;
    g_cpu->x = x;
    SetFlag(FZ, 1); SetFlag(FN, 0);
    SetFlag(FC, 1);
    SetM8(0);
    SetFlag(FX, 0);
    Ret_RTL();
}
static void sub_C10087(void) { regs_from_list(0xC5FBCD, 0x4200); }
static void sub_C100A2(void) { regs_from_list(0xC5FB4F, 0x2100); }

/* C1:06D8  Counts frames while the +$A8 target is unchanged; when the count
 * exceeds the per-type limit, takes a route cell (C0:D504) and drops bits. */
static void sub_C106D8(void)
{
    Cpu *c = g_cpu;
    uint16_t a = obj_r(0xA8);
    cmp16(a, obj_r(0x38));
    if (a != (uint16_t)(obj_r(0x38))) {
        obj_w(0x38, a);
        obj_w(0xEC, 0);
        c->y = 0xEC; c->a = 0;
        SetFlag(FC, fc); SetFlag(FZ, 0); SetFlag(FN, 0);
        Ret_RTL();
        return;
    }
    uint16_t n = obj_r(0xEC) + 1;
    obj_w(0xEC, n);
    uint16_t x = (uint16_t)(obj_r(0xD2) << 1);
    uint16_t tv = PeekLong16(0xC1CE02 + x);
    cmp16(tv, n);
    c->y = 0xEC; c->a = tv; c->x = x;
    if (fc) { SetFlag(FC, 1); SetNZ16((uint16_t)(tv - n)); Ret_RTL(); return; }
    obj_w(0xEC, 0);
    c->a = 0; c->x = x;
    SetFlag(FC, 0);
    CallLong(0xC0D504);
    ram16_set(0x94, ram16(0x97));
    ram8_set(0x96, ram8(0x99));
    obj_w(0xBE, obj_r(0xBE) & 0x3FFF);
    ind16_set(0x97, 0, 0xFFFF);
    c->y = 0xBE; c->a = 0xFFFF; SetFlag(FN, 1); SetFlag(FZ, 0);
    Ret_RTL();
}

/* C1:16D2  Two 4-bit values ($7E5E66/68) picked from a ROM table become
 * VRAM words at $5C29 and $5C38, unless the HUD is hidden or +$BB is set. */
static void sub_C116D2(void)
{
    uint16_t h = ram16(0x7E5E20);
    g_cpu->a = h; SetNZ16(h);
    if (h & 0x8000) { Ret_RTL(); return; }
    g_cpu->a = ram8(0xBB); SetNZ16(g_cpu->a);
    if (ram8(0xBB)) { Ret_RTL(); return; }
    uint16_t a = PeekLong16(0xC5D432 + ((ram16(0x7E5E66) & 0xF) << 1));
    ram16_set(0x60, a);
    uint16_t b = PeekLong16(0xC5D432 + ((ram16(0x7E5E68) & 0xF) << 1));
    ram16_set(0x62, b);
    ppu_w(0x2116, 0x29); ppu_w(0x2117, 0x5C);
    ppu_w(0x2118, a & 0xFF); ppu_w(0x2119, 0x28);
    ppu_w(0x2116, 0x38); ppu_w(0x2117, 0x5C);
    ppu_w(0x2118, b & 0xFF); ppu_w(0x2119, 0x28);
    g_cpu->a = (b & 0xFF00) | 0x28; g_cpu->x = (uint16_t)((ram16(0x7E5E68) & 0xF) << 1);
    SetFlag(FN, 0); SetFlag(FZ, 0); SetFlag(FC, 0);
    Ret_RTL();
}

/* C1:1D41  HUD glyph cell at VRAM $5C2E (stage $04 uses C1:1DE6 instead). */
static void sub_C11D41(void)
{
    uint16_t h = ram16(0x7E5E20);
    g_cpu->a = h; SetNZ16(h);
    if (h & 0x8000) { Ret_RTL(); return; }
    uint16_t a = ram16(0x7E5C54);
    g_cpu->a = a;
    cmp16(a, 4);
    SetFlag(FC, fc); SetNZ16((uint16_t)(a - 4));
    if (a == 4) { CallLong(0xC11DE6); Ret_RTL(); return; }
    ppu_w(0x2116, 0x2E); ppu_w(0x2117, 0x5C);
    ppu_w(0x2118, ram8(0x7E5E0A)); ppu_w(0x2119, 0x28);
    ppu_w(0x2118, 0x82); ppu_w(0x2119, 0x28);
    ppu_w(0x2118, ram8(0x7E5E0C)); ppu_w(0x2119, 0x28);
    ppu_w(0x2118, ram8(0x7E5E0E)); ppu_w(0x2119, 0x28);
    g_cpu->a = (a & 0xFF00) | 0x28;
    SetFlag(FN, 0); SetFlag(FZ, 0);
    Ret_RTL();
}

/* C1:121B8  Picks a random cell holding tile $C2 that is not yet in the list
 * $7E3C48 (pairs cell/payload, FFFF-terminated) and appends (cell, $50). */
static void sub_C121B8(void)
{
    uint16_t cell, x;
    for (;;) {
        CallLong(0xC00CAA);              /* RandomPerFrame */
        cell = ram16(0x7FE000 + (ram16(0x000400) & 0xFE));
        cmp16(PeekLong16(TileMap + cell), 0xC2);
        if (PeekLong16(TileMap + cell) != 0xC2) continue;
        ram16_set(0x52, cell);
        x = 0;
        int again = 0;
        for (;;) {
            uint16_t e = ram16(0x7E3C48 + x);
            if (e & 0x8000) break;
            cmp16(e, cell);
            if (e == cell) { again = 1; break; }
            x += 2;
        }
        if (!again) break;
    }
    ram16_set(0x7E3C48 + x, cell);
    ram16_set(0x7E3C48 + x + 2, ram16(0x50));
    ram16_set(0x7E3C48 + x + 4, 0xFFFF);
    g_cpu->a = 0xFFFF; g_cpu->x = x + 4;
    SetNZ16(0xFFFF);
    SetFlag(FC, fc);
    Ret_RTL();
}

/* C1:1223D  Cell $52 becomes tile $44; $50 is looked up in a ROM word table
 * and written to the graphics map at the cell's graphics index. */
static void sub_C1223D_core(void)
{
    Cpu *c = g_cpu;
    ram16_set(TileMap + ram16(0x52), 0x44);
    uint16_t v = ram16(0x50);
    SetFlag(FC, v >> 15);
    ram16_set(0x50, PeekLong16(0xC5F205 + (uint16_t)(v << 1)));
    c->a = ram16(0x52);
    CallLong(0xC0EE1C);                  /* CellCentreXY */
    ram16_set(0x4C, ram16(0x44));
    ram16_set(0x4A, ram16(0x42));
    CallLong(0xC0A515);                  /* TileGfxIndexAtXY */
    ram16_set(TileGfxMap + ram16(0x46), ram16(0x50));
    ram16_set(0x42, ram16(0x52));
    c->a = ram16(0x52); c->x = ram16(0x46); SetNZ16(c->a);
}
static void sub_C1223D(void) { sub_C1223D_core(); Ret_RTL(); }

/* C1:2200  Looks for cell $42 in the list $7E3C48; a fresh entry gets its
 * payload turned into graphics (C1:223D), anything else restores the cell.
 * Then the object [$6A] is freed. */
static void sub_C12200(void)
{
    uint16_t x = 0;
    int restore = 0;
    fc = GetFlag(FC);
    for (;;) {
        uint16_t e = ram16(0x7E3C48 + x);
        if (e & 0x8000) { restore = 1; break; }
        cmp16(e, ram16(0x42));
        if (e != ram16(0x42)) { x += 4; continue; }
        ram16_set(0x52, e);
        x += 2;
        uint16_t p = ram16(0x7E3C48 + x);
        SetFlag(FC, 1);
        if (p & 0x4000) { restore = 1; break; }
        ram16_set(0x50, p);
        ram16_set(0x7E3C48 + x, p | 0x4000);
        CallLong(0xC1223D);
        break;
    }
    if (restore) { SetFlag(FC, fc); CallLong(0xC0DDF7); }
    ind16_set(0x6A, 0, 0xFFFF);
    CallLong(0xC0DD9B);
    Ret_RTL();
}

/* C1:2DDF  Fills the new object [$85] from the level record [$82] (position,
 * type-dependent graphics word, route pointer). */
static void sub_C12DDF_core(void)
{
    Cpu *c = g_cpu;
    n85w(0, 0x9000);
    n85w(4, 0x0C00);
    uint16_t v = adc16(ind16(0x82, 0), 8, 0);
    v = sbc16(v, ram16(StageOriginX), 1);
    n85w(0x10, v); ram16_set(0x4A, v);
    v = adc16(ind16(0x82, 2), 8, 0);
    v = sbc16(v, ram16(StageOriginY), 1);
    n85w(0x18, v); ram16_set(0x4C, v);
    uint16_t t = ind16(0x82, 4);
    v = t | 0x80;
    if (v >= 0x9A && v < 0xA4) v |= 0xC0;
    n85w(0x7E, v);
    n85w(0x50, 0); n85w(0x0C, 0); n85w(0x0E, 0); n85w(0x52, 0); n85w(8, 0);
    uint16_t x = 0x0C;
    if (t >= 0x1A) {
        x = 0x12;
        if (t < 0x24) x = 0;
        else if (t >= 0x29) x = 0;
    }
    n85w(0x6A, x);
    n85ptr(0xA5, 0xC286B6);
    for (uint16_t y = 0xC0; y < 0xE0; y += 2) n85w(y, 0);
    store_cv();
    CallLong(0xC0BFE2);                  /* MapTileAtXY */
    cmp16(c->a, 0xC2);
    if (c->a == 0xC2) n85w(4, ind16(0x85, 4) | 0xC000);
    n85w(0x38, c->x);
    t = ind16(0x82, 4);
    cmp16(t, 0x22);
    int z = t == 0x22;
    if (!z) { cmp16(t, 0x1E); z = t == 0x1E; }
    if (!z) { cmp16(t, 0x19); z = t == 0x19; }
    SetFlag(FC, fc);
    if (z) { n85w(0, 0); c->a = 0; SetNZ16(0); }
    else { c->a = t; SetNZ16((uint16_t)(t - 0x19)); }
    c->y = 4;
}
static void sub_C12DDF(void) { sub_C12DDF_core(); Ret_RTL(); }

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

/* C1:0EEE  Decodes the cell run list at C5:A002 (BlastCellType = 0). */
static void sub_C10EEE(void)
{
    ram16_set(BlastCellType, 0);
    ram8_set(0x7C, 0x02); ram8_set(0x7D, 0xA0); ram8_set(0x7E, 0xC5);
    ram16_set(0x4E, 0);
    CallLong(0xC02024);                  /* DecodeRunsAt7C */
    CallLong(0xC0207C);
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

/* C1:1DCB (not translated) index helper: X = Y = 3*A, and $40 = A when A != 0. */
static uint16_t idx3(uint16_t a)
{
    Cpu *c = g_cpu;
    uint16_t x = 0;
    if (a) {
        ram16_set(0x40, a);
        x = adc16((uint16_t)(a << 1), a, 0);          /* asl A: clc: adc $40 */
        store_cv();
        SetNZ16(x);
        c->a = x;
    } else { c->a = 0; SetNZ16(0); }
    c->x = x; c->y = x;
    return x;
}

/* C1:2EC4  FindFreeObject: first of the 27 object slots at $7E8500 (+$100
 * each) whose +0 is non-negative -> $85; carry set when none is free. */
static void FindFreeObject_core(void)
{
    ram8_set(0x7F, 0x00); ram8_set(0x80, 0x85); ram8_set(0x81, 0x7E);
    ram16_set(0x20, 0x1B);
    fv = GetFlag(FV);
    for (;;) {
        if ((int16_t)ind16(0x7F, 0) >= 0) break;
        ram16_set(0x7F, adc16(ram16(0x7F), 0x100, 0));
        ram16_set(0x20, ram16(0x20) - 1);
        if (ram16(0x20) == 0) { SetFlag(FC, 1); SetFlag(FV, fv); g_cpu->a = ram16(0x7F); SetFlag(FZ, 1); SetFlag(FN, 0); return; }
    }
    ram16_set(0x85, ram16(0x7F));
    ram8_set(0x87, ram8(0x81));
    g_cpu->a = (ram16(0x7F) & 0xFF00) | ram8(0x81);
    SetFlag(FN, 0); SetFlag(FZ, 0);
    SetFlag(FC, 0);
    SetFlag(FV, fv);
}
static void FindFreeObjectHook(void) { FindFreeObject_core(); Ret_RTL(); }

/* C1:2B7C  Level-record object type (+$42): maps it to a palette/graphics
 * slot (allocating the next one, $7E5E6E table, on first use) -> +6 and +$2A. */
static void sub_C12B7C_core(void)
{
    uint16_t t = ind8(0x85, 0x42);
    ram16_set(0x40, t);
    uint16_t a = t;
    fc = GetFlag(FC); fv = GetFlag(FV);
    if (t && !(t & 0x80)) {
        uint16_t x = 0;
        for (;;) {
            uint16_t e = ram16(0x7E5E6E + x);
            if (e & 0x8000) {
                ram16_set(0x7E5E6E + x, t);
                ram16_set(0x7E5E70 + x, 0xFFFF);
                a = (ram16(0x7E5D6A) >> 5) & 7;
                ram16_set(0x7E5E7E + x, a);
                n85w(6, a); n85w(0x2A, a);
                g_cpu->y = ram16(0x40);
                if (ram16(0x40) == 0x19) ram16_set(0x7E5D7A, a);
                CallLong(0xC12BF7);
                uint16_t sum = adc16(ram16(0x7E5D6A), 0x20, 0);
                ram16_set(0x7E5D6A, sum);
                store_cv();
                g_cpu->a = sum; SetNZ16(sum);
                return;
            }
            cmp16(e, t);
            if (e == t) { a = ram16(0x7E5E7E + x); g_cpu->x = x; break; }
            x += 2;
        }
    }
    a &= 0x7F;
    n85w(6, a); n85w(0x2A, a);
    g_cpu->y = 0x2A; g_cpu->a = a;
    SetFlag(FN, 0); SetFlag(FZ, 0);
    SetFlag(FC, fc);
}
static void sub_C12B7C(void) { sub_C12B7C_core(); Ret_RTL(); }

/* C1:2BF7  Copies 16 words from a ROM table (C1:F27C + $40*$20) into the
 * palette buffer at $7E2420 + $7E5D6A. */
static void sub_C12BF7(void)
{
    Cpu *c = g_cpu;
    uint16_t y = ram16(0x7E5D6A);
    ram16_set(0x7F, 0x2420); ram8_set(0x81, 0x7E);
    uint16_t v = ram16(0x40);
    uint16_t x = (uint16_t)(v << 5);
    for (int i = 0; i < 16; i++) {
        ind16_set(0x7F, y, PeekLong16(0xC1F27C + x));
        x += 2; y += 2;
    }
    ram16_set(0x42, 0);
    SetFlag(FC, (v >> 11) & 1);
    c->x = x; c->y = y; c->a = PeekLong16(0xC1F27C + x - 2);
    Ret_RTL();
}

/* C1:2C25  Hands the (cleared) 4 KB level-cell block to C0:150B. */
static void sub_C12C25_core(void)
{
    uint16_t v = adc16(ram16(0x7E5D66), 0x6000, 0);
    ram16_set(0x6A, v);
    ram8_set(0x6F, 0x7F);
    v = adc16(0x6000, ram16(0x7E5D68), 0);
    ram16_set(0x6D, v);
    v = sbc16(0x4000, ram16(0x7E5D68), 1);
    ram16_set(0x40, v);
    store_cv();
    g_cpu->a = v; SetNZ16(v);
    CallLong(0xC0150B);
    SetM8(0);
}
static void sub_C12C25(void) { sub_C12C25_core(); Ret_RTL(); }

/* C1:2D9E  Copies the (word,byte)* list for the record's type from a ROM
 * table into the object's +$90.. area until a word of $FFFF. */
static void sub_C12D9E_core(void)
{
    uint16_t x = idx3(ind16(0x82, 4));
    ram8_set(0x97, PeekLong8(0xC5D9D0 + x));
    ram8_set(0x98, PeekLong8(0xC5D9D0 + x + 1));
    ram8_set(0x99, PeekLong8(0xC5D9D0 + x + 2));
    uint16_t y = 0x90;
    for (;;) {
        uint16_t w = ind16(0x97, 0);
        if (w == 0xFFFF) break;
        n85w(y, w);
        y += 2;
        ram16_set(0x97, ram16(0x97) + 2);
        ind8_set(0x85, y, ind8(0x97, 0));
        y++;
        ram16_set(0x97, ram16(0x97) + 1);
    }
    g_cpu->y = y; g_cpu->x = (uint16_t)(x + 2); g_cpu->a = 0xFFFF;
    SetFlag(FC, 1); SetFlag(FZ, 1); SetFlag(FN, 0);
}
static void sub_C12D9E(void) { sub_C12D9E_core(); Ret_RTL(); }

/* C1:2C52  Enemy fields (+$40..$58, $E0..$F2) from the type's ROM record. */
static void EnemyInitFromRecord_core(void)
{
    uint16_t x = idx3(ind16(0x82, 4));
    ram8_set(0x97, PeekLong8(0xC2DAC6 + x));
    ram8_set(0x98, PeekLong8(0xC2DAC6 + x + 1));
    ram8_set(0x99, PeekLong8(0xC2DAC6 + x + 2));
    n85w(0x40, ind16(0x97, 0));
    ram16_set(0x97, ram16(0x97) + 2);
    n85w(0x42, ind16(0x97, 0));
    ram16_set(0x97, ram16(0x97) + 2);
    n85w(0x44, ind16(0x97, 0));
    ram16_set(0x97, ram16(0x97) + 2);
    uint16_t w = ind16(0x97, 0);
    n85w(0x46, w & 0xFF); n85w(0x56, w & 0xFF);
    n85w(0x48, w & 0xFF00); n85w(0x58, w & 0xFF00);
    ind8_set(0x85, 0x55, ind8(0x85, 0x43));
    ram16_set(0x97, ram16(0x97) + 2);
    w = ind16(0x97, 0);
    n85w(0xF0, w); n85w(0xE0, w);
    ram16_set(0x97, ram16(0x97) + 2);
    w = ind16(0x97, 0);
    n85w(0xF2, w); n85w(0xE2, w);
    ram16_set(0x97, ram16(0x97) + 2);
    w = ind16(0x97, 0);
    n85w(0xEA, w); n85w(0xEC, w);
    g_cpu->y = 0xEC; g_cpu->a = w; g_cpu->x = (uint16_t)(x + 2);
    SetFlag(FN, 0); SetFlag(FZ, 0);
}
static void EnemyInitFromRecord(void) { EnemyInitFromRecord_core(); Ret_RTL(); }

/* C1:2CF1  Like 2B7C for the enemy type (+$40): palette slot -> +$88/+$8A;
 * a first use decodes that type's cell runs and advances $7E5D64. */
static void sub_C12CF1_core(void)
{
    uint16_t t = ind16(0x85, 0x40) & 0xFF;
    uint16_t a = t;
    fc = GetFlag(FC); fv = GetFlag(FV);
    if (t) {
        ram16_set(0x40, t);
        uint16_t x = 0;
        for (;;) {
            uint16_t e = ram16(0x7E5E8E + x);
            if (e & 0x8000) {
                ram16_set(0x7E5E8E + x, t);
                ram16_set(0x7E5E90 + x, 0xFFFF);
                a = ram16(0x7E5D64) >> 5;
                ram16_set(0x7E5EAE + x, a);
                n85w(0x88, a); n85w(0x8A, a);
                uint16_t t2 = ram16(0x40);
                if (t2 == 0x21) ram16_set(0x7E5D7C, a);
                else if (t2 == 0x1D) ram16_set(0x7E5D6C, a);
                else if (t2 == 0x19) ram16_set(0x7E5D6E, a);
                ram16_set(BlastCellType, ram16(0x7E5D64));
                uint16_t k = idx3(ram16(0x40));
                ram8_set(0x7C, PeekLong8(0xC2DA51 + k));
                ram8_set(0x7D, PeekLong8(0xC2DA51 + k + 1));
                ram8_set(0x7E, PeekLong8(0xC2DA51 + k + 2));
                g_cpu->x = (uint16_t)(k + 2);
                g_cpu->a = (uint16_t)((k & 0xFF00) | PeekLong8(0xC2DA51 + k + 2));
                CallLong(0xC02024);      /* DecodeRunsAt7C */
                uint16_t v = adc16(ram16(BlastCellType), ram16(0x7E5D62), 0);
                ram16_set(BlastCellType, v);
                ram16_set(0x7E5D64, v);
                store_cv();
                g_cpu->a = v; SetNZ16(v);
                return;
            }
            cmp16(e, t);
            if (e == t) { a = ram16(0x7E5EAE + x); g_cpu->x = x; break; }
            x += 2;
        }
    }
    n85w(0x88, a); n85w(0x8A, a);
    g_cpu->y = 0x8A; g_cpu->a = a;
    SetFlag(FN, 0); SetFlag(FZ, 0);
    SetFlag(FC, fc);
}
static void sub_C12CF1(void) { sub_C12CF1_core(); Ret_RTL(); }

/* C1:2F2E  Start of the level load: record pointer $82 (ROM, per stage),
 * the slot tables emptied, $7E5D66/68/6A set. */
static void sub_C12F2E_core(void)
{
    uint16_t k = idx3(ram16(0x1A));
    ram8_set(0x82, PeekLong8(0xC5DB84 + k));
    ram8_set(0x83, PeekLong8(0xC5DB84 + k + 1));
    ram8_set(0x84, PeekLong8(0xC5DB84 + k + 2));
    ram16_set(0x7E5E6E, 0xFFFF);
    ram16_set(0x7E5E8E, 0xFFFF);
    uint16_t a = ram16(0x7E5D64);
    ram16_set(0x7E5D68, a);
    ram16_set(0x7E5D66, a >> 1);
    SetFlag(FC, a & 1);
    ram16_set(0x7E5D6A, 0x0120);
    g_cpu->x = (uint16_t)(k + 2); g_cpu->a = 0x0120; SetFlag(FN, 0); SetFlag(FZ, 0);
}
static void sub_C12F2E(void) { sub_C12F2E_core(); Ret_RTL(); }

/* C1:2B33  Spawns every object of the level record list (6 bytes each, ended
 * by $FFFF or when no slot is free), then hands the cell block on (C1:2C25). */
static void sub_C12B33(void)
{
    ram16_set(0x7E5D62, 0x1400);
    ram16_set(BlastCellType, 0x1400);
    ram16_set(0x7E5D64, 0x1400);
    CallLong(0xC12F2E);
    for (;;) {
        uint16_t w = ind16(0x82, 0);
        g_cpu->a = w; SetNZ16(cmp16(w, 0xFFFF)); SetFlag(FC, fc);
        if (w == 0xFFFF) break;
        CallLong(0xC12EC4);
        if (GetFlag(FC)) break;
        ObjectClear();
        CallLong(0xC12DDF);
        CallLong(0xC12D9E);
        CallLong(0xC12C52);
        CallLong(0xC12CF1);
        CallLong(0xC12B7C);
        {
            uint16_t sum = adc16(ram16(0x82), 6, 0);
            ram16_set(0x82, sum);
            g_cpu->a = sum; SetNZ16(sum); store_cv();
        }
    }
    CallLong(0xC12C25);
    SetM8(0);
    Ret_RTL();
}

/* C1:2ABF  Fills the exit gate object at $7E8400 (type $9000) at the gate cell. */
static void SpawnExitGateObject(void)
{
    uint16_t x = (uint16_t)((ram16(0x1A) & 0xF0) >> 3);
    ram16_set(0x7E8400, 0x9000);
    ram16_set(0x7E8404, 0x0C00);
    ram16_set(0x7E8410, ram16(0x42));
    ram16_set(0x7E8418, ram16(0x44));
    ram16_set(0x7E847E, 0x00C0);
    ram16_set(0x7E8450, 0);
    ram16_set(0x7E8406, 5);
    ram16_set(0x7E842A, 5);
    ram16_set(0x7E840C, 0);
    ram16_set(0x7E840E, 0);
    ram16_set(0x7E8452, 0);
    ram16_set(0x7E8408, 2);
    ram16_set(0x7E846A, PeekLong16(0xC5D996 + x));
    ram8_set(0x7E8490, 0x24); ram8_set(0x7E8491, 0x91); ram8_set(0x7E8492, 0xC2);
    g_cpu->y = 0x90; g_cpu->x = x;
    g_cpu->a = (PeekLong16(0xC5D996 + x) & 0xFF00) | 0xC2;
    SetFlag(FC, 0); SetFlag(FN, 1); SetFlag(FZ, 0);
    Ret_RTL();
}

/* C1:33CD  Marks the object [$7C] (bit 1 set, bit 7 cleared); outside battle
 * mode turns every fuse cell (list $7E30F0, 4 bytes each) into tile/item $0E. */
static void sub_C133CD(void)
{
    Cpu *c = g_cpu;
    uint8_t b = (ind8(0x7C, 0) | 0x02) & 0x7F;
    ind8_set(0x7C, 0, b);
    c->a = (ram16(0xB9) & 0xFF00) | b;
    SetFlag(FN, 0); SetFlag(FZ, 0);
    if (!(ram16(0xB9) & 0x8000)) {
        uint16_t x = 0;
        for (;; x += 4) {
            uint16_t e = ram16(0x7E30F0 + x);
            c->a = e; c->x = x;
            if (e & 0x8000) { SetFlag(FN, 1); SetFlag(FZ, 0); break; }
            ram16_set(TileMap + e, 0x0E);
            ram16_set(CellItems + e, 0x0E);
            c->a = 0x0E;
        }
    }
    Ret_RTL();
}

/* C1:3B07  Copies the player-1 button-config ($7E80E0..) into $7E5ECE.. (or,
 * with bit 11 of Player1 set, a fixed pair); several bytes cleared. */
static void sub_C13B07(void)
{
    g_cpu->y = 0;
    for (int i = 0; i < 16; i++) ram16_set(0x7E5ECE + 2 * i, 0);
    if (ram16(Player1) & 0x0800) {
        uint8_t b = ram8(0x7E80E1);
        ram8_set(0x7E5ECF, b); ram8_set(0x7E5EDF, b);
        b = ram8(0x7E80E2);
        ram8_set(0x7E5ED0, b); ram8_set(0x7E5EE0, b);
        ram8_set(0x7E5ECE, 1); ram8_set(0x7E5EDE, 1);
        g_cpu->a = (ram16(Player1) & 0xFF00) | 1; g_cpu->x = 0x20;
        SetFlag(FN, 0); SetFlag(FZ, 0);
        Ret_RTL();
        return;
    }
    for (int i = 0; i < 16; i++) ram16_set(0x7E5ECE + 2 * i, ram16(0x7E80E0 + 2 * i));
    ram8_set(0x7E5EDE, ram8(0x7E5ECE));
    ram8_set(0x7E5EDF, ram8(0x7E5ECF));
    ram8_set(0x7E5EE0, ram8(0x7E5ED0));
    static const uint16_t z[] = { 0x5ED2, 0x5EE3, 0x5EE4, 0x5EE5, 0x5EE6, 0x5EE7, 0x5EEA, 0x5EEB };
    for (unsigned i = 0; i < sizeof z / sizeof z[0]; i++) ram8_set(0x7E0000 + z[i], 0);
    g_cpu->a = ram16(0x7E5ECE + 0x1E) & 0xFF00; g_cpu->x = 0x20;
    SetFlag(FN, 0); SetFlag(FZ, 1);
    Ret_RTL();
}

/* C1:3B9B  First call: $7E5DCC bit 15 set and the saved copy ($7E5ECE) goes
 * back to $7E80E0; otherwise sets the bit and loads default player values
 * (password index >= 5: 2/6/5, else 1/1/0). */
static void sub_C13B9B(void)
{
    uint16_t a = ram16(0x7E5DCC);
    if (a & 0x8000) {
        for (int i = 0; i < 16; i++) ram16_set(0x7E80E0 + 2 * i, ram16(0x7E5ECE + 2 * i));
        g_cpu->y = 0;
        Ret_RTL();
        return;
    }
    ram16_set(0x7E5DCC, a | 0x8000);
    cmp16(ram16(0x1C6A), 5);
    SetFlag(FC, fc);
    if (fc) {
        ram8_set(0x7E80E2, 5); ram8_set(0x7E80F2, 5);
        ram8_set(0x7E80E1, 6); ram8_set(0x7E80F1, 6);
        ram8_set(0x7E80E0, 2); ram8_set(0x7E80F0, 2);
        ram8_set(0x7E80F3, 1); ram8_set(0x7E80FE, 1);
    } else {
        ram8_set(0x7E80E2, 0); ram8_set(0x7E80F2, 0);
        ram8_set(0x7E80E1, 1); ram8_set(0x7E80F1, 1);
        ram8_set(0x7E80E0, 1); ram8_set(0x7E80F0, 1);
    }
    Ret_RTL();
}

/* Stage window record (ROM, 16 bytes at src): scroll origin, limits ($7E5D2C-36).
 * Leaves carry/overflow of the last sbc in fc/fv. */
static void window_load(uint32_t src)
{
    ram8_set(0x6A, src & 0xFF); ram8_set(0x6B, (src >> 8) & 0xFF); ram8_set(0x6C, (src >> 16) & 0xFF);
    uint16_t w = ind16(0x6A, 4);
    ram16_set(StageOriginX, w); ram16_set(0x7E5EFF, w);
    w = ind16(0x6A, 6);
    ram16_set(StageOriginY, w); ram16_set(0x7E5EF9, w);
    ram16_set(0x7E5D2C, ind16(0x6A, 8));
    ram16_set(0x7E5D2E, ind16(0x6A, 0xA));
    w = ind16(0x6A, 0xC);
    ram16_set(0x7E5D30, w);
    uint16_t r = sbc16(w, 0x100, 1);
    if (r & 0x8000) r = 0;
    ram16_set(0x7E5D34, r);
    w = ind16(0x6A, 0xE);
    ram16_set(0x7E5D32, w);
    r = sbc16(w, 0x100, 1);
    if (r & 0x8000) r = 0;
    ram16_set(0x7E5D36, r);
    g_cpu->y = 0xE; g_cpu->a = r;
    SetFlag(FN, 0); SetFlag(FZ, r == 0);
}

/* C1:3A13  The window of the second table entry (C5:DB74). */
static void sub_C13A13(void)
{
    window_load(0xC5DB74);
    store_cv();
    Ret_RTL();
}

/* C1:3978  Loads the stage's scroll window; when it is small (limits < $108
 * x $E8) also marks $7E5DE8 and loads the fixed window. */
static void sub_C13978(void)
{
    uint16_t k = idx3(ram16(0x1A));
    uint32_t src = PeekLong8(0xC5DE21 + k) | (uint32_t)PeekLong8(0xC5DE21 + k + 1) << 8 |
                   (uint32_t)PeekLong8(0xC5DE21 + k + 2) << 16;
    window_load(src);
    g_cpu->x = k + 2;
    ram16_set(0x7E5DE8, 0);
    g_cpu->a = ram16(0x7E5D30);
    cmp16(ram16(0x7E5D30), 0x108);
    SetNZ16((uint16_t)(ram16(0x7E5D30) - 0x108));
    if (!fc) {
        g_cpu->a = ram16(0x7E5D32);
        cmp16(ram16(0x7E5D32), 0xE8);
        SetNZ16((uint16_t)(ram16(0x7E5D32) - 0xE8));
        if (!fc) {
            ram16_set(0x7E5DE8, 0xFFFF);
            window_load(0xC5DB74);
        }
    }
    store_cv();
    Ret_RTL();
}

/* C1:3ACC  Stages of world digit >= 6: object $7E8000 gets tweaked fields. */
static void sub_C13ACC(void)
{
    Cpu *c = g_cpu;
    uint16_t s = ram16(0x1A) & 0xF;
    c->a = s;
    SetNZ16((uint16_t)(s - 6));
    SetFlag(FC, s >= 6);
    if (s >= 6) {
        ram16_set(0x7E806A, 0x1C);
        ram16_set(0x7E800E, (ram16(0x7E800E) | 0x3000) & 0x3FFF);
        ram16_set(0x7E800C, 0);
        ram16_set(0x7E806E, 0);
        uint16_t a = ram16(0x7E8004) & 0xFFDF;
        ram16_set(0x7E8004, a);
        c->a = a;
        SetNZ16(a);
    }
    Ret_RTL();
}

/* C1:3A7C  Player-1 start: defaults, tweaks, and the start position from the
 * stage's window record -> $7E8010/18 and $7E5D38/3A. */
static void sub_C13A7C(void)
{
    CallLong(0xC13B9B);
    CallLong(0xC13ACC);
    uint16_t k = idx3(ram16(0x1A));
    ram8_set(0x6A, PeekLong8(0xC5DE21 + k));
    ram8_set(0x6B, PeekLong8(0xC5DE21 + k + 1));
    ram8_set(0x6C, PeekLong8(0xC5DE21 + k + 2));
    uint16_t v = adc16(ind16(0x6A, 0), 8, 0);
    v = sbc16(v, ram16(StageOriginX), 1);
    ram16_set(0x7E8010, v); ram16_set(0x7E5D38, v);
    v = adc16(ind16(0x6A, 2), 8, 0);
    v = sbc16(v, ram16(StageOriginY), 1);
    ram16_set(0x7E8018, v); ram16_set(0x7E5D3A, v);
    g_cpu->y = 2; g_cpu->a = v; g_cpu->x = k + 2;
    store_cv();
    Ret_RTL();
}

/* C1:56EC  Stage start: timer from the stage table, HUD glyph words, and a
 * long list of per-stage variables cleared; PPU window/colour regs zeroed. */
static void sub_C156EC(void)
{
    ram16_set(0x7E5D3C, 0x01FF);
    ram16_set(0x7E5D3E, 0x01FF);
    ram16_set(0x7E5D42, ram16(0x1A));
    ram16_set(0x7E5C44, 0x10);
    uint16_t f = ram16(0xB9) | 1;
    ram16_set(0xB9, f);
    if (f & 0x1000) {
        ram16_set(0xB9, 0x9000);
        ram16_set(0x1A, ram16(0x7E5C6E));
        ram16_set(0x7E5D42, ram16(0x7E5C6E));
    }
    ram16_set(0xB9, ram16(0xB9) & 0xB7FF);
    ram16_set(0x16, 0);
    ram16_set(0xC0, 0);
    ram16_set(0x7E5C56, 0xFFFF);
    uint16_t m = PeekLong16(0xC1CED6 + (uint16_t)(ram16(0x1A) << 1));
    ram16_set(0x7E5E10, m);
    ram16_set(0x7E5C54, m);
    ram16_set(0x7E5E12, 0);
    ram16_set(0x7E5E14, 0);
    ram16_set(0x7E5E0A, PeekLong16(0xC5D432 + (uint16_t)(m << 1)));
    SetFlag(FC, m >> 15);
    ram16_set(0x7E5E0C, 0x288F);
    ram16_set(0x7E5E0E, 0x288F);
    static const uint16_t z[] = { 0x5CB4, 0x5CB6, 0x5CCE, 0x5CE0, 0x5CE4, 0x5CBE, 0x5D0E, 0x5D12,
        0x5D14, 0x5D54, 0x5D56, 0x5D58, 0x5D60, 0x5D70, 0x5D78, 0x5D0C, 0x5D7E, 0x5E20, 0x5E22,
        0x5E24, 0x5E2C, 0x5E30, 0x5E32, 0x5E36, 0x5E38, 0x5E3A, 0x5E3E, 0x5E40, 0x5E48 };
    for (unsigned i = 0; i < sizeof z / sizeof z[0]; i++) ram16_set(0x7E0000 + z[i], 0);
    ppu_w(0x2123, 0); ppu_w(0x2124, 0); ppu_w(0x2125, 0);
    ppu_w(0x212E, 0); ppu_w(0x212F, 0);
    ram8_set(0x30, 0); ram8_set(0x38, 0); ram8_set(0x3A, 0);
    ppu_w(0x420C, 0);
    static const uint16_t o[] = { 0x5CDE, 0x5CE2, 0x5CF2, 0x5CF4, 0x5CF6, 0x5CF8, 0x5CC4, 0x5CC6 };
    for (unsigned i = 0; i < sizeof o / sizeof o[0]; i++) ram16_set(0x7E0000 + o[i], 0xFFFF);
    g_cpu->a = 0xFFFF; g_cpu->x = (uint16_t)(m << 1); SetNZ16(0xFFFF);   /* callers push A and X */
    Ret_RTL();
}

/* C1:1356  HUD refresh: in a mode with bit 13 only C1:16D2, otherwise the HUD
 * pieces in turn (unless a VRAM upload is pending in $BB). */
static void sub_C11356(void)
{
    if (ram16(0xB9) & 0x2000) { CallLong(0xC116D2); Ret_RTL(); return; }
    if (ram8(0xBB)) { Ret_RTL(); return; }
    CallLong(0xC1195D);
    CallLong(0xC11730);
    CallLong(0xC115FF);
    CallLong(0xC11386);
    CallLong(0xC11459);
    CallLong(0xC1152C);
    Ret_RTL();
}

/* C1:2166  Random stage setup of the hidden-block list (stages of digit < 7):
 * for each word of the stage's ROM list picks a random $C2 cell (C1:21B8). */
static void sub_C12166(void)
{
    if ((ram16(0x1A) & 0xF) >= 7) { g_cpu->a = ram16(0x1A) & 0xF; SetNZ16((uint16_t)((ram16(0x1A) & 0xF) - 7)); SetFlag(FC, 1); Ret_RTL(); return; }
    CallLong(0xC12139);                  /* FindTileC2 */
    CallLong(0xC1210C);                  /* FindEmptyCells */
    ram16_set(0x7E3C48, 0xFFFF);
    uint16_t k = idx3(ram16(0x1A));
    ram8_set(0x97, PeekLong8(0xC5D5DA + k));
    ram8_set(0x98, PeekLong8(0xC5D5DA + k + 1));
    ram8_set(0x99, PeekLong8(0xC5D5DA + k + 2));
    ram16_set(0x5E, 0);
    g_cpu->x = k + 2;
    for (;;) {
        uint16_t w = ind16(0x97, 0);
        g_cpu->a = w;
        if (w == 0xFFFF) break;
        ram16_set(0x50, w);
        CallLong(0xC00CAA);              /* RandomPerFrame */
        CallLong(0xC121B8);
        ram16_set(0x97, ram16(0x97) + 2);
    }
    SetFlag(FC, 1); SetFlag(FZ, 1); SetFlag(FN, 0);
    Ret_RTL();
}

/* C1:480F (X = list index)  Adds the magnet found at Scratch6000+X (cell,
 * graphics cell) to the first free of the 4 slots at $7E5828 ($82 walks
 * them): +2 cell, +4 graphics cell, +6 tile, +8 direction from the tile.
 * Carry/overflow in fc/fv. */
static void magnet_add(uint16_t x)
{
    uint16_t y = 4;
    for (;;) {
        if ((int16_t)ind16(0x82, 0) < 0) break;
        ram16_set(0x82, adc16(ram16(0x82), 0x40, 0));
        if (--y == 0) { g_cpu->y = 0; g_cpu->a = ram16(0x82); SetFlag(FZ, 1); SetFlag(FN, 0); return; }
    }
    ind16_set(0x82, 0, 0);
    uint16_t v = ram16(Scratch6000 + x);
    ind16_set(0x82, 2, v);
    ram16_set(0x40, v);
    x += 2;
    ind16_set(0x82, 4, ram16(Scratch6000 + x));
    uint16_t t = ram16(TileMap + ram16(0x40));
    ind16_set(0x82, 6, t);
    uint16_t d = 0;
    cmp16(t, 0xD2);
    if (t != 0xD2) {
        d = 2; cmp16(t, 0xD5);
        if (t != 0xD5) {
            d = 4; cmp16(t, 0xE0);
            if (t != 0xE0) d = 6;
        }
    }
    ind16_set(0x82, 8, d);
    g_cpu->y = 8; g_cpu->a = d; g_cpu->x = d;
    SetFlag(FZ, 0); SetFlag(FN, 0);
}
static void sub_C1480F(void)
{
    fc = GetFlag(FC); fv = GetFlag(FV);
    magnet_add(g_cpu->x);
    store_cv();
    Ret_RTL();
}

/* C1:47E6  Lists the cells in Scratch6000 (4 bytes per entry, until a
 * negative word) as magnets. */
static void BuildMagnetList_core(void)
{
    ram8_set(0x82, 0x28); ram8_set(0x83, 0x58); ram8_set(0x84, 0x7E);
    ram16_set(0x42, 0);
    fc = GetFlag(FC); fv = GetFlag(FV);
    for (;;) {
        uint16_t x = ram16(0x42);
        g_cpu->a = ram16(Scratch6000 + x); g_cpu->x = x;
        SetNZ16(ram16(Scratch6000 + x));
        if ((int16_t)ram16(Scratch6000 + x) < 0) break;
        magnet_add(x);
        ram16_set(0x42, ram16(0x42) + 4);
    }
    store_cv();
}
static void BuildMagnetList(void) { BuildMagnetList_core(); Ret_RTL(); }

/* C1:476A  Empties the 4 magnet slots and fills them from the items $D2,
 * $D5, $E0, $E1 found in the cell map. */
static void InitMagnets(void)
{
    ram16_set(0x7E5828, 0xFFFF);
    ram16_set(0x7E5868, 0xFFFF);
    ram16_set(0x7E58A8, 0xFFFF);
    ram16_set(0x7E58E8, 0xFFFF);
    static const uint16_t item[] = { 0xD2, 0xD5, 0xE0, 0xE1 };
    for (int i = 0; i < 4; i++) {
        ram16_set(0x94, item[i]);
        ram16_set(0x97, 0x6000);
        ram8_set(0x99, 0x7F);
        CallLong(0xC03778);              /* FindItemInMap */
        CallLong(0xC147E6);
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

/* Tile-animation stream copy (C1:35A6 on): src = ROM stream pointer. fv holds the V flag. */
static void stream_core(uint32_t src)
{
    ram8_set(0x7F, src & 0xFF); ram8_set(0x80, (src >> 8) & 0xFF); ram8_set(0x81, src >> 16);
    ram8_set(0x7C, 0xF0); ram8_set(0x79, 0x00); ram8_set(0x7D, 0x2B); ram8_set(0x7A, 0x2C);
    ram8_set(0x7E, 0x7E); ram8_set(0x7B, 0x7E); ram8_set(0x78, 0x7E);
    uint16_t ahi = 0;
    for (;;) {
        uint8_t b = ind8(0x7F, 0);
        if (b == 0xFF) { g_cpu->y = 0; g_cpu->a = ahi | 0xFF; SetFlag(FC, 1); SetFlag(FZ, 1); SetFlag(FN, 0); SetFlag(FV, fv); Ret_RTL(); return; }
        ind8_set(0x7C, 0, b);
        ram16_set(0x7F, ram16(0x7F) + 1);
        ind8_set(0x7C, 1, ind8(0x7F, 0));
        ram16_set(0x7F, ram16(0x7F) + 1);
        ind8_set(0x7C, 2, ind8(0x7F, 0));
        ram16_set(0x7F, ram16(0x7F) + 1);
        ind8_set(0x7C, 3, 0);
        ind8_set(0x7C, 4, 0x10);
        ram16_set(0x76, ram16(0x79));
        for (;;) {
            b = ind8(0x7F, 0);
            ram16_set(0x7F, ram16(0x7F) + 1);
            ind8_set(0x76, 0, b);
            ram16_set(0x76, ram16(0x76) + 1);
            if (b == 0xFF) {
                ram16_set(0x7C, adc16(ram16(0x7C), 0x20, 0));
                ind16_set(0x7C, 0, 0x00FF);
                g_cpu->y = 4; g_cpu->a = 0x00FF;
                SetFlag(FN, 0); SetFlag(FZ, 0);
                store_cv();
                Ret_RTL();
                return;
            }
            if (b == 0xFE) break;
        }
        ram16_set(0x79, adc16(ram16(0x79), 0x20, 0));
        ram16_set(0x7C, adc16(ram16(0x7C), 0x20, 0));
        ahi = ram16(0x7C) & 0xFF00;
    }
}

/* C1:355A  Loads the stage's tile-animation stream (per world, ROM) into
 * $7E2C00.., records of 5 header bytes + data in $20-byte rows; ends with $FF. */
static void sub_C1355A(void)
{
    CallLong(0xC13547);
    fv = GetFlag(FV);
    uint16_t s = ram16(0x1A);
    uint32_t src;
    if ((s & 0xF) == 7) {
        ram8_set(0x7E5EEE, 0);
        src = 0xC5DE08;
    } else {
        uint16_t x = (s & 0xF0) >> 2;
        g_cpu->x = x + 2;
        ram8_set(0x7E5EEE, 0);
        src = PeekLong8(0xC5DD34 + x) | (uint32_t)PeekLong8(0xC5DD34 + x + 1) << 8 |
              (uint32_t)PeekLong8(0xC5DD34 + x + 2) << 16;
    }
    stream_core(src);
}

/* C1:3517  Same stream loader for the per-stage-digit table at C5:DCA4. */
static void sub_C13517(void)
{
    CallLong(0xC13547);
    fv = GetFlag(FV);
    uint16_t x = (uint16_t)((ram16(0x1A) & 0xF) << 2);
    g_cpu->x = x + 2;
    ram8_set(0x7E5EEE, 0);
    uint32_t src = PeekLong8(0xC5DCA4 + x) | (uint32_t)PeekLong8(0xC5DCA4 + x + 1) << 8 |
                   (uint32_t)PeekLong8(0xC5DCA4 + x + 2) << 16;
    stream_core(src);
}

/* C1:2675  Copies the cell lists of Scratch6000 (cell, graphics cell pairs
 * until a negative word) into the list at [$97]: 8-byte entries {0, cell, gfx},
 * ended by $FFFF. */
static void sub_C12675(void)
{
    fc = GetFlag(FC); fv = GetFlag(FV);
    ind16_set(0x97, 0, 0xFFFF);
    uint16_t x = 0;
    for (;;) {
        uint16_t a = ram16(Scratch6000 + x);
        g_cpu->a = a; g_cpu->x = x;
        if (a & 0x8000) break;
        ind16_set(0x97, 2, a);
        x += 2;
        ind16_set(0x97, 4, ram16(Scratch6000 + x));
        x += 2;
        ind16_set(0x97, 0, 0);
        ram16_set(0x97, adc16(ram16(0x97), 8, 0));
        ind16_set(0x97, 0, 0xFFFF);
        g_cpu->y = 4;
    }
    SetFlag(FN, 1); SetFlag(FZ, 0);
    store_cv();
    Ret_RTL();
}

/* Sets [$97] = 7E:addr and runs C1:2675. */
static void chain12675(uint16_t addr)
{
    ram8_set(0x97, addr & 0xFF); ram8_set(0x98, addr >> 8); ram8_set(0x99, 0x7E);
    CallLong(0xC12675);
}
static void sub_C12660(void) { chain12675(0x5AAC); Ret_RTL(); }
static void sub_C124A8(void) { chain12675(0x5AB4); Ret_RTL(); }
static void sub_C124F0(void) { chain12675(0x5ABC); Ret_RTL(); }
static void sub_C12543(void) { chain12675(0x5AC4); Ret_RTL(); }
static void sub_C125B3(void) { chain12675(0x5B56); Ret_RTL(); }
static void sub_C125F4(void) { chain12675(0x5AD4); Ret_RTL(); }

/* Lists the cells of tile `tile` into Scratch6000 (C0:37E2); returns whether
 * there are any; carry = (first word == $FFFF) as the compare leaves it. */
static int find_tile_list(uint16_t tile)
{
    ram16_set(0x94, tile);
    ram16_set(0x97, 0x6000);
    ram8_set(0x99, 0x7F);
    CallLong(0xC037E2);                  /* FindTileInMap */
    uint16_t a = ram16(Scratch6000);
    g_cpu->a = a;
    SetFlag(FC, a >= 0xFFFF); SetNZ16((uint16_t)(a + 1));
    return a != 0xFFFF;
}

/* C1:25C8  Tile $68 cells -> list $7E5AD4 (or $FFFF). */
static void sub_C125C8(void)
{
    if (find_tile_list(0x68)) CallLong(0xC125F4);
    else { g_cpu->a = 0xFFFF; ram16_set(0x7E5AD4, 0xFFFF); SetFlag(FN, 1); SetFlag(FZ, 0); }
    Ret_RTL();
}

/* C1:2609  Light switch: tile $64 or $6E cells -> SwitchState 1 and list. */
static void InitSwitchFlag(void)
{
    if (find_tile_list(0x64) || find_tile_list(0x6E)) {
        ram16_set(0x7E5AAC, 1);
        g_cpu->a = 1;
        CallLong(0xC12660);
    } else {
        g_cpu->a = 0xFFFF;
        ram16_set(0x7E5AAC, 0xFFFF);
        SetFlag(FN, 1); SetFlag(FZ, 0);
    }
    Ret_RTL();
}

/* C1:24BD  Tile $F5 cells -> W2HiddenBlockList. */
static void sub_C124BD(void)
{
    if (find_tile_list(0xF5)) {
        ram16_set(0x7E5ABC, 0);
        g_cpu->a = 0;
        CallLong(0xC124F0);
    } else {
        g_cpu->a = 0xFFFF;
        ram16_set(0x7E5ABC, 0xFFFF);
        SetFlag(FN, 1); SetFlag(FZ, 0);
    }
    Ret_RTL();
}

/* C1:2505  Stages with bit 6: tile $6A cells -> list $7E5AC4. */
static void sub_C12505(void)
{
    uint16_t a = ram16(0x1A) & 0x40;
    cmp16(a, 0x40);
    SetFlag(FC, fc); SetNZ16((uint16_t)(a - 0x40));
    g_cpu->a = a;
    if (a != 0x40) { Ret_RTL(); return; }
    if (find_tile_list(0x6A)) {
        ram16_set(0x7E5AC4, 0);
        g_cpu->a = 0;
        CallLong(0xC12543);
    } else {
        g_cpu->a = 0xFFFF;
        ram16_set(0x7E5AC4, 0xFFFF);
        SetFlag(FN, 1); SetFlag(FZ, 0);
    }
    Ret_RTL();
}

/* C1:2466  Stages with bit 5: hidden blocks (C1:24BD) and tile $6B buttons
 * -> W2ButtonList. */
static void sub_C12466(void)
{
    uint16_t a = ram16(0x1A) & 0x20;
    cmp16(a, 0x20);
    SetFlag(FC, fc); SetNZ16((uint16_t)(a - 0x20));
    g_cpu->a = a;
    if (a != 0x20) { Ret_RTL(); return; }
    CallLong(0xC124BD);
    if (find_tile_list(0x6B)) {
        ram16_set(0x7E5AB4, 0);
        g_cpu->a = 0;
        CallLong(0xC124A8);
    } else {
        g_cpu->a = 0xFFFF;
        ram16_set(0x7E5AB4, 0xFFFF);
        SetFlag(FN, 1); SetFlag(FZ, 0);
    }
    Ret_RTL();
}

/* C1:2451  Stage item lists: switch, tile $68, gold panels, buttons, ... */
static void sub_C12451(void)
{
    CallLong(0xC12609);
    CallLong(0xC125C8);
    CallLong(0xC12558);                  /* FindGoldPanels */
    CallLong(0xC12466);
    CallLong(0xC12505);
    Ret_RTL();
}

/* C1:3E11  Object [$6A] hits animation frame $C8 once (+2 bit 13): picks a
 * route word from C5:FC4B, sets bits and calls C0:AF76. */
static void sub_C13E11(void)
{
    Cpu *c = g_cpu;
    uint16_t a = obj_r(2);
    c->y = 2; c->a = a;
    SetFlag(FN, a >> 15); SetFlag(FZ, !(a & 0x2000));
    if (a & 0x2000) { Ret_RTL(); return; }
    uint16_t b = ind8(0x6A, 0xB4);
    c->y = 0xB4; c->a = b;
    cmp16(b, 0xC8);
    SetFlag(FC, fc); SetNZ16((uint16_t)(b - 0xC8));
    if (b != 0xC8) { Ret_RTL(); return; }
    obj_w(2, obj_r(2) | 0x2000);
    c->y = 0x7E;
    uint16_t v = obj_r(0x7E);
    cmp16(v, 0x200);
    uint16_t x;
    if (v == 0x200) {
        x = 0x1E; SetFlag(FC, 1);
    } else {
        c->y = 0x42;
        uint8_t m = ind8(0x6A, 0x42);
        x = (uint16_t)((m << 1) & 0xFF);
        SetFlag(FC, m >> 7);
    }
    uint16_t w = PeekLong16(0xC5FC4B + x);
    obj_w(0x6A, w); obj_w(0x6E, w);
    obj_w(0x0E, (obj_r(0x0E) | 0x2000) & 0x3FFF);
    obj_w(0x0C, 0);
    uint16_t f = obj_r(4) & 0xFFBF;
    obj_w(4, f);
    c->a = f; c->x = x; c->y = 4;
    CallLong(0xC0AF76);
    Ret_RTL();
}

/* C1:3ECD  Object [$6A] at animation frame $CA once (+2 bit 12): swaps a
 * word through the C5:EAF7 table and flips the low bits of +0. */
static void sub_C13ECD(void)
{
    Cpu *c = g_cpu;
    uint16_t a = obj_r(2);
    c->y = 2; c->a = a;
    SetFlag(FN, a >> 15); SetFlag(FZ, !(a & 0x1000));
    if (a & 0x1000) { Ret_RTL(); return; }
    uint16_t b = ind8(0x6A, 0xB4);
    c->y = 0xB4; c->a = b;
    cmp16(b, 0xCA);
    SetFlag(FC, fc); SetNZ16((uint16_t)(b - 0xCA));
    if (b != 0xCA) { Ret_RTL(); return; }
    obj_w(2, obj_r(2) | 0x1000);
    uint16_t x = obj_r(0x5E);
    obj_w(0x5E, PeekLong16(0xC5EAF7 + x));
    uint16_t z = obj_r(0) ^ 3;
    obj_w(0, z);
    c->y = 0x5E; c->x = x; c->a = z; SetNZ16(z);
    Ret_RTL();
}

/* C1:490B / C1:48F4  List the cells with item $E7 (to $7E2FF0) / $0E (to
 * $7E30F0) through C0:3778. */
static void item_list(uint16_t item, uint16_t dst)
{
    ram16_set(0x94, item);
    ram16_set(0x97, dst);
    ram8_set(0x99, 0x7E);
    g_cpu->a = item;
    CallLong(0xC03778);                  /* FindItemInMap */
}
static void sub_C1490B(void) { item_list(0xE7, 0x2FF0); Ret_RTL(); }
static void sub_C148F4(void) { item_list(0x0E, 0x30F0); Ret_RTL(); }
static void sub_C148E4(void)
{
    CallLong(0xC1490B);
    CallLong(0xC148F4);
    ram16_set(0x7E5D5C, 0);
    g_cpu->a = 0;
    Ret_RTL();
}

/* C1:5383  Player object frame pipeline. */
static void sub_C15383(void)
{
    CallLong(0xC15489);                  /* PlayerObjectUpdate */
    CallLong(0xC08230);
    CallLong(0xC0224A);                  /* ObjFrameReload */
    CallLong(0xC0A146);                  /* ObjScreenWrap */
    CallLong(0xC0A120);                  /* ObjTimerTick */
    Ret_RTL();
}

/* C1:2A93  Exit gate: find the $C9 cell, then create the gate object. */
static void sub_C12A93(void)
{
    CallLong(0xC12A9C);
    CallLong(0xC12ABF);
    Ret_RTL();
}

/* C1:19EE  HUD digit word $7E5E0A picked by the timer minute value. */
static void sub_C119EE(void)
{
    Cpu *c = g_cpu;
    uint16_t a = ram16(0x7E5C54);
    cmp16(a, 4);
    SetFlag(FC, fc); SetNZ16((uint16_t)(a - 4));
    c->a = a;
    if (a == 4) { Ret_RTL(); return; }
    uint16_t x = 0x2886;
    cmp16(a, 0);
    if (a != 0) {
        x = 0x2887; cmp16(a, 1);
        if (a != 1) {
            x = 0x2888; cmp16(a, 2);
            if (a != 2) x = 0x288A;
        }
    }
    SetFlag(FC, fc);
    ram16_set(0x7E5E0A, x);
    ram16_set(0x7E5E0C, 0x288F);
    ram16_set(0x7E5E0E, 0x288F);
    c->a = 0x288F; c->x = x; SetFlag(FN, 0); SetFlag(FZ, 0);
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

/* Sets $70-$72 from three ROM bytes at src (the music/sample pointer). */
static void snd_ptr_set(uint32_t src)
{
    ram8_set(0x70, PeekLong8(src));
    ram8_set(0x71, PeekLong8(src + 1));
    ram8_set(0x72, PeekLong8(src + 2));
}

/* C1:0399  Stage-start music of the stage's world digit (table C5:D560). */
static void sub_C10399(void)
{
    Cpu *c = g_cpu;
    uint16_t w = PeekLong16(0xC5D560 + (uint16_t)((ram16(0x1A) & 0xF) << 1));
    c->a = w;
    uint16_t x = idx3(w);
    snd_ptr_set(0xC5D58C + x);
    c->x = x + 2;
    SetFlag(FC, 0);
    c->a = (w & 0xFF00) | PeekLong8(0xC5D58C + x + 2);
    CallLong(0xC3A385);
    c->a = 1;
    ram16_set(0x40, 1); ram16_set(0x42, 0);
    CallLong(0xC3A4B5);
    Ret_RTL();
}

/* C1:0E8D  Music for the stage's world (table C5:D580). */
static void sub_C10E8D(void)
{
    Cpu *c = g_cpu;
    uint16_t w = PeekLong16(0xC5D580 + (uint16_t)((ram16(0x1A) & 0xF0) >> 3));
    c->a = w;
    uint16_t x = idx3(w);
    snd_ptr_set(0xC5D58C + x);
    c->x = x + 2;
    SetFlag(FC, 0);
    c->a = (w & 0xFF00) | PeekLong8(0xC5D58C + x + 2);
    CallLong(0xC3A385);
    c->a = 1;
    ram16_set(0x40, 1); ram16_set(0x42, 0);
    CallLong(0xC3A4B5);
    Ret_RTL();
}

/* C1:0319  Start-of-stage music: worlds 6 and 7 use fixed sound pointers
 * (command 1), the others the C5:D580 table (command 3). */
static void sub_C10319(void)
{
    Cpu *c = g_cpu;
    uint16_t s = ram16(0x1A) & 0xF;
    cmp16(s, 6);
    uint16_t cmd;
    if (s == 6 || (cmp16(s, 7), s == 7)) {
        uint32_t pp = s == 6 ? 0xC3A2DF : 0xC3A2EB;   /* immediate bytes, not ROM data */
        ram8_set(0x70, pp & 0xFF); ram8_set(0x71, (pp >> 8) & 0xFF); ram8_set(0x72, pp >> 16);
        c->a = 0xC3;
        SetFlag(FC, 1);
        cmd = 1;
    } else {
        uint16_t w = PeekLong16(0xC5D580 + (uint16_t)((ram16(0x1A) & 0xF0) >> 3));
        c->a = w;
        uint16_t x = idx3(w);
        snd_ptr_set(0xC5D58C + x);
        c->x = x + 2;
        SetFlag(FC, 0);
        c->a = (w & 0xFF00) | PeekLong8(0xC5D58C + x + 2);
        cmd = 3;
    }
    CallLong(0xC3A385);
    c->a = cmd;
    ram16_set(0x40, cmd); ram16_set(0x42, 0);
    CallLong(0xC3A4B5);
    Ret_RTL();
}

/* C1:3C17  Stage start tail: sound state, player start, battle defaults. */
static void sub_C13C17(void)
{
    Cpu *c = g_cpu;
    CallLong(0xC01D7A);
    CallLong(0xC01D63);
    uint16_t f = ram16(0xB9);
    c->a = f;
    if (f & 0x1000) {
        ram16_set(0xB9, 0x9000);
        c->a = 0x9000;
        CallLong(0xC13A7C);
        CallLong(0xC10245);
        Ret_RTL();
        return;
    }
    CallLong(0xC13A7C);
    ram8_set(0x7E80F6, 0);
    ram16_set(0x7E805E, 0);
    ram16_set(0x7E8004, ram16(0x7E8004) & 0xFFFC);
    ram16_set(0x7E810C, 0x0FFF); ram16_set(0x7E820C, 0x0FFF); ram16_set(0x7E830C, 0x0FFF);
    static const uint16_t o[] = { 0x8110, 0x8210, 0x8310, 0x8118, 0x8218, 0x8318 };
    for (unsigned i = 0; i < 6; i++) ram16_set(0x7E0000 + o[i], 0x01FF);
    c->a = 0x01FF; SetFlag(FN, 0); SetFlag(FZ, 0);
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

/* jsl AnimDrawFrame (CC:73ED), with the exact A the original leaves (the
 * shared native hook ignores A): the high byte is that of $6D when the frame
 * has pieces (the last 16-bit op is $6D + 4), else the entry one; the low
 * byte is the new delay $7F000D,x. */
static void anim_draw(void)
{
    Cpu *c = g_cpu;
    uint16_t x = c->x, ahi = c->a & 0xFF00;
    uint32_t st = 0x7F0000 + x;
    unsigned lo = (uint8_t)(ram8(st + 0xC) << 2) + ram8(st + 8);
    uint32_t p = ((uint32_t)ram8(st + 0xA) << 16) |
                 ((uint32_t)(uint8_t)(ram8(st + 9) + (lo > 0xFF)) << 8) | (lo & 0xFF);
    uint32_t q = PeekLong8(p) | (uint32_t)PeekLong8(p + 1) << 8 | (uint32_t)PeekLong8(p + 2) << 16;
    int pieces = PeekLong8(q) != 0;
    CallLong(0xCC73ED);
    if (pieces) ahi = ram16(0x6D) & 0xFF00;
    c->a = ahi | ram8(st + 0xD);
}
static void LDA16(uint16_t v) { g_cpu->a = v; SetNZ16(v); }
static void LDA8(uint8_t v) { g_cpu->a = (g_cpu->a & 0xFF00) | v; SetNZ8(v); }
/* lda #$ptr / sta $7F0000,x / sep #$20 / lda #$CC / sta $7F0002,x */
static void task_set(uint16_t ptr)
{
    Cpu *c = g_cpu;
    SetM8(0); LDA16(ptr); ram16_set(0x7F0000 + c->x, ptr);
    SetM8(1); LDA8(0xCC); ram8_set(0x7F0002 + c->x, 0xCC);
}
/* rep #$20 / lda #$ptr / sta $6A / sep #$20 / lda #$CC / sta $6C / jsl FindRecord */
static void find_record(uint16_t ptr)
{
    SetM8(0); LDA16(ptr); ram16_set(0x6A, ptr);
    SetM8(1); LDA8(0xCC); ram8_set(0x6C, 0xCC);
    CallLong(0xCC78F0);
}
/* rep #$20 / lda #$v / sta [$70] */
static void store70(uint16_t v) { SetM8(0); LDA16(v); ind16_set(0x70, 0, v); }

/* CC:1F52  Options-style menu task: counts $7F4026 every 4th frame; with
 * $7F4004 clear, a button press ($1080) in $7F402E moves to the next task
 * (CC:20BE, or CC:1FCA when $1CC7 = 2) with sound $12, otherwise it moves the
 * menu cursor of the list at $1CC7. */
static void sub_CC1F52(void)
{
    Cpu *c = g_cpu;
    SetM8(0);
    uint16_t v = ram16(0x7F4006);
    c->a = v & 3; SetNZ16(c->a);
    if (!(v & 3)) {
        uint16_t t = (uint16_t)(ram16(0x7F4026) + 1);
        ram16_set(0x7F4026, t);
        c->a = t; SetNZ16(t);
    }
    SetM8(1);
    {
        uint8_t b = ram8(0x7F4004);
        c->a = (c->a & 0xFF00) | b; SetNZ8(b);
        if (b) { Ret_RTL(); return; }
    }
    SetM8(0);
    c->a = ram16(0x7F402E); SetFlag(FZ, !(c->a & 0x1080)); SetFlag(FN, c->a >> 15);
    if (c->a & 0x1080) {
        uint16_t m = ram16(0x1CC7);
        c->a = m; cmp16(m, 2); SetFlag(FC, fc); SetNZ16((uint16_t)(m - 2));
        c->a = 0x20BE;
        if (m == 2) c->a = 0x1FCA;
        ram16_set(0x7F0000 + c->x, c->a);
        SetM8(1);
        ram8_set(0x7F0002 + c->x, 0xCC);
        c->a = (c->a & 0xFF00) | 0xCC; SetFlag(FN, 1); SetFlag(FZ, 0);
        CallLong(0xCC8193);              /* Sound12 */
        Ret_RTL();
        return;
    }
    ram16_set(0x70, 0x1CC7);
    SetM8(1);
    ram8_set(0x72, 0);
    SetM8(0);
    ram16_set(0x46, 0);
    c->a = 0; SetFlag(FN, 0); SetFlag(FZ, 1);
    CallLong(0xCC6A8A);                  /* MenuCursorMove */
    Ret_RTL();
}


/* CC:2550  Menu cursor-arrow task: in its first frame ($7F0000 = $249C)
 * links the records C:26E4/26E3 to the handlers 2659/26BD and switches to
 * CC:2616; draws, applies the x flip, and every +$22 frames toggles the
 * flip bits and re-links the record. */
static void sub_CC2550(void)
{
    Cpu *c = g_cpu;
    uint16_t x;
    SetM8(0);
    {
        uint16_t t = ram16(0x7F0000);
        LDA16(t); cmp16(t, 0x249C); SetFlag(FC, fc); SetNZ16((uint16_t)(t - 0x249C));
        if (t == 0x249C) {
            find_record(0x26E4);
            if (!GetFlag(FC)) store70(0x2659);
            find_record(0x26E3);
            if (!GetFlag(FC)) store70(0x26BD);
            task_set(0x2616);
        }
    }
    anim_draw();                         /* AnimDrawFrame */
    x = c->x;
    SetM8(0); LDA16(ram16(0x7F0020 + x)); ram16_set(0x40, c->a);
    CallLong(0xCC7E75);                  /* FixAddXFlip */
    x = c->x;
    SetM8(0);
    {
        uint16_t t = (uint16_t)(ram16(0x7F0022 + x) - 1);
        LDA16(t); ram16_set(0x7F0022 + x, t);
        if (t) { Ret_RTL(); return; }
    }
    LDA16(ram16(0x7F0024 + x)); ram16_set(0x7F0022 + x, c->a);
    SetM8(1);
    {
        uint8_t b = ram8(0x7F000E + x) ^ 0x40;
        LDA8(ram8(0x7F000E + x)); LDA8(b); ram8_set(0x7F000E + x, b);
        uint8_t f = ram8(0x7F001F + x);
        LDA8(f); f ^= 0x80; LDA8(f); ram8_set(0x7F001F + x, f);
        if (f & 0x80) {
            find_record(0x26E3);
            if (GetFlag(FC)) { Ret_RTL(); return; }
            store70(0x267F);
        } else {
            find_record(0x26E4);
            if (GetFlag(FC)) { Ret_RTL(); return; }
            store70(0x261B);
        }
    }
    Ret_RTL();
}

/* CC:26E3 / CC:26E4  Animation object task: draw the frame. */
static void sub_CC26E3(void) { anim_draw(); Ret_RTL(); }

/* The mechanically generated hooks gen_xxxxxx (HOOKS_C1A_GEN), translated from the ROM at
 * build time by tools/sbm2/gen_c1a.py; not kept in git. */
#include "game_c1a_gen.inc"

#define HOOKS_C1A \
    HOOKS_C1A_GEN \
    { 0xCC2550, "sub_CC2550", sub_CC2550, FX, 0, 0 }, \
    { 0xCC26E3, "sub_CC26E3", sub_CC26E3, 0, 0, 0 }, \
    { 0xCC26E4, "sub_CC26E4", sub_CC26E3, 0, 0, 0 }, \
    { 0xCC1F52, "sub_CC1F52", sub_CC1F52, FX, 0, 0 }, \
    { 0xC10CE6, "sub_C10CE6", sub_C10CE6, FM | FX, 0, NO_SHADOW }, \
    { 0xC10D01, "sub_C10CE6@D01", sub_C10CE6, 0, 0, NO_SHADOW }, \
    { 0xC10D19, "sub_C10CE6@D19", sub_C10CE6, 0, 0, NO_SHADOW }, \
    { 0xC10D27, "sub_C10CE6@D27", sub_C10CE6, 0, 0, NO_SHADOW }, \
    { 0xC10D2B, "sub_C10CE6@D2B", sub_C10CE6, 0, 0, NO_SHADOW }, \
    { 0xC10D2F, "sub_C10CE6@D2F", sub_C10CE6, 0, 0, NO_SHADOW }, \
    { 0xC10D33, "sub_C10CE6@D33", sub_C10CE6, 0, 0, NO_SHADOW }, \
    { 0xC10D37, "sub_C10CE6@D37", sub_C10CE6, 0, 0, NO_SHADOW }, \
    { 0xC10D3B, "sub_C10CE6@D3B", sub_C10CE6, 0, 0, NO_SHADOW }, \
    { 0xC10D4E, "sub_C10CE6@D4E", sub_C10CE6, 0, 0, NO_SHADOW }, \
    { 0xC10D5B, "sub_C10CE6@D5B", sub_C10CE6, 0, 0, NO_SHADOW }, \
    { 0xC10D5F, "sub_C10CE6@D5F", sub_C10CE6, 0, 0, NO_SHADOW }, \
    { 0xC10D63, "sub_C10CE6@D63", sub_C10CE6, 0, 0, NO_SHADOW }, \
    { 0xC10D72, "sub_C10CE6@D72", sub_C10CE6, 0, 0, NO_SHADOW }, \
    { 0xC10C73, "sub_C10C73", sub_C10C73, FM | FX, 0, 0 }, \
    { 0xC10CAF, "sub_C10CAF", sub_C10CAF, FM | FX, 0, 0 }, \
    { 0xC105F7, "sub_C105F7", sub_C105F7, FM | FX, 0, 0 }, \
    { 0xC10156, "sub_C10156", sub_C10156, FM | FX, 0, 0 }, \
    { 0xC10169, "sub_C10169", sub_C10169, FM | FX, 0, 0 }, \
    { 0xC101A0, "sub_C101A0", sub_C101A0, FM | FX, 0, 0 }, \
    { 0xC101D7, "sub_C101D7", sub_C101D7, FM | FX, 0, 0 }, \
    { 0xC1020E, "sub_C1020E", sub_C1020E, FM | FX, 0, 0 }, \
    { 0xC10087, "sub_C10087", sub_C10087, 0, 0, 0 }, \
    { 0xC100A2, "sub_C100A2", sub_C100A2, 0, 0, 0 }, \
    { 0xC106D8, "sub_C106D8", sub_C106D8, FM | FX, 0, 0 }, \
    { 0xC116D2, "sub_C116D2", sub_C116D2, FM | FX, 0, 0 }, \
    { 0xC11D41, "sub_C11D41", sub_C11D41, FM | FX, 0, 0 }, \
    { 0xC121B8, "sub_C121B8", sub_C121B8, FM | FX, 0, 0 }, \
    { 0xC12200, "sub_C12200", sub_C12200, FM | FX, 0, 0 }, \
    { 0xC1223D, "sub_C1223D", sub_C1223D, FM | FX, 0, 0 }, \
    { 0xC12DDF, "sub_C12DDF", sub_C12DDF, FM | FX, 0, 0 }, \
    { 0xC10DE8, "sub_C10DE8", sub_C10DE8, FM | FX, 0, 0 }, \
    { 0xC10EEE, "sub_C10EEE", sub_C10EEE, FM | FX, 0, 0 }, \
    { 0xC10C3C, "sub_C10C3C", sub_C10C3C, FM | FX, 0, 0 }, \
    { 0xC12EC4, "FindFreeObject", FindFreeObjectHook, FM | FX, 0, 0 }, \
    { 0xC12B7C, "sub_C12B7C", sub_C12B7C, FM | FX, 0, 0 }, \
    { 0xC12BF7, "sub_C12BF7", sub_C12BF7, FM | FX, 0, 0 }, \
    { 0xC12C25, "sub_C12C25", sub_C12C25, FM | FX, 0, 0 }, \
    { 0xC12D9E, "sub_C12D9E", sub_C12D9E, FM | FX, 0, 0 }, \
    { 0xC12C52, "EnemyInitFromRecord", EnemyInitFromRecord, FM | FX, 0, 0 }, \
    { 0xC12CF1, "sub_C12CF1", sub_C12CF1, FM | FX, 0, 0 }, \
    { 0xC12F2E, "sub_C12F2E", sub_C12F2E, FM | FX, 0, 0 }, \
    { 0xC12B33, "sub_C12B33", sub_C12B33, FM | FX, 0, 0 }, \
    { 0xC12ABF, "SpawnExitGateObject", SpawnExitGateObject, FM | FX, 0, 0 }, \
    { 0xC133CD, "sub_C133CD", sub_C133CD, FM | FX, 0, 0 }, \
    { 0xC13B07, "sub_C13B07", sub_C13B07, FM | FX, 0, 0 }, \
    { 0xC13B9B, "sub_C13B9B", sub_C13B9B, FM | FX, 0, 0 }, \
    { 0xC13A13, "sub_C13A13", sub_C13A13, FM | FX, 0, 0 }, \
    { 0xC13978, "sub_C13978", sub_C13978, FM | FX, 0, 0 }, \
    { 0xC13ACC, "sub_C13ACC", sub_C13ACC, FM | FX, 0, 0 }, \
    { 0xC13A7C, "sub_C13A7C", sub_C13A7C, FM | FX, 0, 0 }, \
    { 0xC156EC, "sub_C156EC", sub_C156EC, FM | FX, 0, 0 }, \
    { 0xC11356, "sub_C11356", sub_C11356, FM | FX, 0, 0 }, \
    { 0xC12166, "sub_C12166", sub_C12166, FM | FX, 0, 0 }, \
    { 0xC1480F, "sub_C1480F", sub_C1480F, FM | FX, 0, 0 }, \
    { 0xC147E6, "BuildMagnetList", BuildMagnetList, FM | FX, 0, 0 }, \
    { 0xC1476A, "InitMagnets", InitMagnets, FM | FX, 0, 0 }, \
    { 0xC1278C, "AllocBombSlot", AllocBombSlot, FM | FX, 0, 0 }, \
    { 0xC127B2, "sub_C127B2", sub_C127B2, FM | FX, 0, 0 }, \
    { 0xC1355A, "sub_C1355A", sub_C1355A, FM | FX, 0, 0 }, \
    { 0xC12675, "sub_C12675", sub_C12675, FM | FX, 0, 0 }, \
    { 0xC12660, "sub_C12660", sub_C12660, FM | FX, 0, 0 }, \
    { 0xC124A8, "sub_C124A8", sub_C124A8, FM | FX, 0, 0 }, \
    { 0xC124F0, "sub_C124F0", sub_C124F0, FM | FX, 0, 0 }, \
    { 0xC12543, "sub_C12543", sub_C12543, FM | FX, 0, 0 }, \
    { 0xC125B3, "sub_C125B3", sub_C125B3, FM | FX, 0, 0 }, \
    { 0xC125F4, "sub_C125F4", sub_C125F4, FM | FX, 0, 0 }, \
    { 0xC125C8, "sub_C125C8", sub_C125C8, FM | FX, 0, 0 }, \
    { 0xC12609, "InitSwitchFlag", InitSwitchFlag, FM | FX, 0, 0 }, \
    { 0xC124BD, "sub_C124BD", sub_C124BD, FM | FX, 0, 0 }, \
    { 0xC12505, "sub_C12505", sub_C12505, FM | FX, 0, 0 }, \
    { 0xC12466, "sub_C12466", sub_C12466, FM | FX, 0, 0 }, \
    { 0xC12451, "sub_C12451", sub_C12451, FM | FX, 0, 0 }, \
    { 0xC13E11, "sub_C13E11", sub_C13E11, FM | FX, 0, 0 }, \
    { 0xC13ECD, "sub_C13ECD", sub_C13ECD, FM | FX, 0, 0 }, \
    { 0xC1490B, "sub_C1490B", sub_C1490B, FM | FX, 0, 0 }, \
    { 0xC148F4, "sub_C148F4", sub_C148F4, FM | FX, 0, 0 }, \
    { 0xC148E4, "sub_C148E4", sub_C148E4, FM | FX, 0, 0 }, \
    { 0xC15383, "sub_C15383", sub_C15383, FM | FX, 0, 0 }, \
    { 0xC12A93, "sub_C12A93", sub_C12A93, FM | FX, 0, 0 }, \
    { 0xC119EE, "sub_C119EE", sub_C119EE, FM | FX, 0, 0 }, \
    { 0xC10734, "sub_C10734", sub_C10734, FM | FX, 0, 0 }, \
    { 0xC10B76, "sub_C10B76", sub_C10B76, FM | FX, 0, 0 }, \
    { 0xC10399, "sub_C10399", sub_C10399, FM | FX, 0, 0 }, \
    { 0xC10E8D, "sub_C10E8D", sub_C10E8D, FM | FX, 0, 0 }, \
    { 0xC10319, "sub_C10319", sub_C10319, FM | FX, 0, 0 }, \
    { 0xC13C17, "sub_C13C17", sub_C13C17, FM | FX, 0, 0 }, \
    { 0xC13517, "sub_C13517", sub_C13517, FM | FX, 0, 0 },
