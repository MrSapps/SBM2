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

/* lda [$6A],y with an 8-bit accumulator, then rep #$20 and and #$00FF. */
static uint16_t st_ldy8(uint16_t y)
{
    Cpu *c = g_cpu;
    c->y = y;
    c->a = ind8(0x6A, y);
    SetNZ16(c->a);
    return c->a;
}

/* C1:3F90  Object offscreen test: with the active bit (15 of +0) set, rounds
 * the screen x/y (+$10/+$18) to bytes; moves the object between "on screen"
 * (bit 12) and, when a flagged object leaves, either marks it (bit 13) or
 * wipes its record. */
static void ObjOffscreen(void)
{
    uint16_t a = ind16(0x6A, 0), v;
    xlda(a);
    if (!(a & 0x8000)) { Ret_RTL(); return; }
    v = xl16(0x10) & 0xFF; xlda(v); ind16_set(0x6A, 0x10, v);
    v = xl16(0x18) & 0xFF; xlda(v); ind16_set(0x6A, 0x18, v);
    a = ind16(0x6A, 0); xlda(a); xbit(a, 0x1000);
    if (!(a & 0x1000)) {
        v = xl16(0x18); xcmp(v, 0x200);
        if (v >= 0x200) { Ret_RTL(); return; }
        xcmp(v, 0xF0);
        if (v >= 0xF0) { xcmp(v, 0x1F8); if (v < 0x1F8) { Ret_RTL(); return; } }
        v = xl16(0x10); xcmp(v, 0x200);
        if (v >= 0x200) { Ret_RTL(); return; }
        xcmp(v, 0x110);
        if (v >= 0x110) { xcmp(v, 0x1E8); if (v < 0x1E8) { Ret_RTL(); return; } }
        a = ind16(0x6A, 0); xlda(a);
        a |= 0x1000; xlda(a);
        a &= 0xDFFF; xlda(a);
        ind16_set(0x6A, 0, a);
        Ret_RTL();
        return;
    }
    v = xl16(0x18); xcmp(v, 0x200);
    int gone = 0;
    if (v >= 0x200) gone = 1;
    else {
        xcmp(v, 0xF0);
        if (v >= 0xF0) { xcmp(v, 0x1F8); if (v < 0x1F8) gone = 1; }
    }
    if (!gone) {
        v = xl16(0x10); xcmp(v, 0x200);
        if (v >= 0x200) gone = 1;
        else {
            xcmp(v, 0x110);
            if (v < 0x110) { Ret_RTL(); return; }
            xcmp(v, 0x1E8);
            if (v >= 0x1E8) { Ret_RTL(); return; }
        }
    }
    a = xl16(4); xbit(a, 0x400);
    if (!(a & 0x400)) {
        for (int i = 0; i < 0x80; i++) ind16_set(0x6A, 2 * i, 0);
        g_cpu->x = 0; g_cpu->y = 0x100; xlda(0);
        SetFlag(FZ, 1); SetFlag(FN, 0);
        Ret_RTL();
        return;
    }
    a = ind16(0x6A, 0); xlda(a);
    a |= 0x2000; xlda(a);
    a &= 0xEFFF; xlda(a);
    ind16_set(0x6A, 0, a);
    Ret_RTL();
}

/* C1:3D8D  Active player-type object landing check: clears bit 12 of +2 when
 * not moving, otherwise runs the helpers and restarts the movement. */
static void sub_C13D8D(void)
{
    Cpu *c = g_cpu;
    uint16_t a;
    a = st_ldy(2);
    if (!(a & 0x8000)) {
        a = st_ldy(0x52);
        if (a & 0x08) goto go;
        c->y = 0xB4;
        a = ind8(0x6A, 0xB4);
        c->a = (c->a & 0xFF00) | a;
        if (a & 0x80) {
            a = st_ldy(0x52);
            if (!(a & 1)) { CallLong(0xC0838C); goto go; }
        }
    }
    a = st_ldy(2);
    ind16_set(0x6A, 2, a & 0xEFFF);
    c->a = a & 0xEFFF;
    Ret_RTL();
    return;
go:
    CallLong(0xC13F4F);
    CallLong(0xC13F07);
    a = st_ldy8(0xB4);
    if (a & 0x80) { Ret_RTL(); return; }
    cmp16(a, 0x43);
    SetFlag(FC, fc);
    if (a == 0x43) { Ret_RTL(); return; }
    CallLong(0xC0456D);
    a = st_ldy(0x5E);
    c->y = 0x6A; ind16_set(0x6A, 0x6A, a);
    a = st_ldy(0x56);
    c->y = 0x50; ind16_set(0x6A, 0x50, a);
    c->y = 0x52; c->a = 0; ind16_set(0x6A, 0x52, 0);
    a = st_ldy(0x0E);
    a = (a | 0x3000) & 0x3FFF;
    c->a = a;
    ind16_set(0x6A, 0x0E, a);
    Ret_RTL();
}

/* C1:3D83  Runs sub_C13D8D for an active object. */
static void sub_C13D83(void)
{
    Cpu *c = g_cpu;
    c->a = ind16(0x6A, 0);
    SetNZ16(c->a);
    if (c->a & 0x8000) CallLong(0xC13D8D);
    Ret_RTL();
}

/* C1:0652  Player 1's target cell word $7E2720 = cell + step of the held
 * direction (right +2, left -2, down +$80, up -$80), or 0 if none. */
static void sub_C10652(void)
{
    Cpu *c = g_cpu;
    ram8_set(0x6A, 0); ram8_set(0x6B, 0x80); ram8_set(0x6C, 0x7E);
    CallLong(0xC0A8D3);
    c->a = ram16(0x7E5BFC);
    SetNZ16(c->a);
    if (!c->a) {
        c->a = 0;
        ram16_set(0x7E2720, 0);
        SetNZ16(0);
        Ret_RTL();
        return;
    }
    uint16_t a = c->a;
    uint16_t x = 2;
    if (!(a & 0x100)) {
        x = 0xFFFE;
        if (!(a & 0x200)) {
            x = 0x80;
            if (!(a & 0x400)) x = 0xFF80;
        }
    }
    c->x = x;
    c->y = 0xA8;
    load_cv();
    c->a = adc16(x, ind16(0x6A, 0xA8), 0);
    ram16_set(0x7E2720, c->a);
    SetNZ16(c->a);
    store_cv();
    Ret_RTL();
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

/* C1:53D4  Timer at +$0C: counts down (0 or reaching 0 calls sub_C0249D); the
 * value $0FFF is the "frozen" marker that clears bit 15 of +$68 for a
 * bomb-like state. */
static void sub_C153D4(void)
{
    uint16_t a = xl16(0x0C);
    if (a != 0) {
        xcmp(a, 0x0FFF);
        if (a == 0x0FFF) {
            a = xl16(0x7E); xbit(a, 0x40);
            if (a & 0x40) { Ret_RTL(); return; }
            a = xl16(0x6A); xcmp(a, 8);
            if (a < 8) { Ret_RTL(); return; }
            xcmp(a, 0x10);
            if (a >= 0x10) { Ret_RTL(); return; }
            a = xl16(0x68); a &= 0x7FFF; xlda(a);
            ind16_set(0x6A, 0x68, a);
            Ret_RTL();
            return;
        }
        a--; xlda(a);
        ind16_set(0x6A, 0x0C, a);
        if (a != 0) { Ret_RTL(); return; }
    }
    CallLong(0xC0249D);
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

/* C1:4DBB  Active object: draws its sprite pieces unless bit 13 is set. */
static void sub_C14DBB(void)
{
    uint16_t a = ind16(0x6A, 0);
    xlda(a);
    if (!(a & 0x8000)) { Ret_RTL(); return; }
    a = xl16(0); xbit(a, 0x2000);
    if (!(a & 0x2000)) CallLong(0xC14DCF);
    Ret_RTL();
}

/* C1:1D94  HUD digits to VRAM $5C2F (the 4-glyph item/timer cell), unless the
 * HUD is hidden (bit 15 of $7E5E20); stage-clear style $0A shows C1:1E1D. */
static void sub_C11D94(void)
{
    Cpu *c = g_cpu;
    uint16_t a = ram16(0x7E5E20);
    xlda(a);
    if (a & 0x8000) { Ret_RTL(); return; }
    a = ram16(0x7E5C54);
    xlda(a); xcmp(a, 0x0A);
    if (a == 0x0A) { CallLong(0xC11E1D); Ret_RTL(); return; }
    uint16_t hi = c->a & 0xFF00;
    ppu_w(0x2116, 0x2F);
    ppu_w(0x2117, 0x5C);
    ppu_w(0x2118, ram8(0x7E5E0A));
    ppu_w(0x2119, 0x28);
    ppu_w(0x2118, 0x82);
    ppu_w(0x2119, 0x28);
    ppu_w(0x2118, ram8(0x7E5E0C));
    ppu_w(0x2119, 0x28);
    ppu_w(0x2118, ram8(0x7E5E0E));
    ppu_w(0x2119, 0x28);
    c->a = hi | 0x28;
    SetNZ8(0x28);
    SetM8(0);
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

/* C1:4E82  Enemy path start: unless +$68 is negative, looks up the route for
 * +$50 (table pointers at +$90..+$92), copies the word at the position +$6A
 * to +$70/+$72, clears the timer +$0C and sets bit 15 of +$68. */
static void sub_C14E82(void)
{
    Cpu *c = g_cpu;
    uint16_t a = xl16(0x68);
    if (a & 0x8000) { Ret_RTL(); return; }
    a = xl16(0x50);
    CallLong(0xC01DCB);
    a = adc16(c->a, 0x90, 0);
    xlda(a);
    SetFlag(FC, fc); SetFlag(FV, fv);
    ram8_set(0x76, ind8(0x6A, a));
    ram8_set(0x77, ind8(0x6A, a + 1));
    ram8_set(0x78, ind8(0x6A, a + 2));
    a = ind16(0x6A, 0x6A);
    uint16_t w = ind16(0x76, a);
    ind16_set(0x6A, 0x70, w);
    ind8_set(0x6A, 0x72, ram8(0x78));
    ind16_set(0x6A, 0x0C, 0);
    a = xl16(0x68);
    a |= 0x8000; xlda(a);
    ind16_set(0x6A, 0x68, a);
    Ret_RTL();
}

/* C1:4281  Jumps to the world's update routine (table C5:D452, 4 bytes per
 * world, index = stage & $F0). */
static void WorldStageUpdate(void)
{
    Cpu *c = g_cpu;
    uint16_t x = (ram16(ST_STAGE) & 0xF0) >> 2;
    uint32_t e = 0xC5D452 + x;
    uint8_t lo = PeekLong8(e), hi = PeekLong8(e + 1), bank = PeekLong8(e + 2);
    ram8_set(0x7F, lo); ram8_set(0x80, hi); ram8_set(0x81, bank);
    c->x = x + 2;
    c->a = bank;
    SetNZ8(bank);
    SetFlag(FC, 0);   /* the last lsr shifted out a 0 */
    SetM8(0);
    JumpLong((uint32_t)bank << 16 | hi << 8 | lo);
}

/* C1:3D54  Stage type 6 only: ends the cutscene lock; carry set while a
 * scripted sequence ($7E5E48) is running. */
static void sub_C13D54(void)
{
    uint16_t a = ram16(ST_STAGE) & 0x0F;
    xlda(ram16(ST_STAGE)); xlda(a); xcmp(a, 6);
    if (a != 6) { SetFlag(FC, 0); Ret_RTL(); return; }
    a = ram16(0x7E5E48); xlda(a);
    if (!a) {
        xlda(0);
        ram16_set(0x7E5E38, 0);
        SetFlag(FC, 0);
        Ret_RTL();
        return;
    }
    xlda(0);
    ram16_set(0x7E806C, 0);
    ram16_set(0x7E806E, 0);
    xlda(0xFFFF);
    ram16_set(0x7E5E38, 0xFFFF);
    SetFlag(FC, 1);
    Ret_RTL();
}

/* C1:3C7F  Stage timer: carry set while the (cutscene-style) wait lasts. */
static void sub_C13C7F(void)
{
    uint16_t a = ram16(0x7E5E40), n;
    xlda(a);
    if (a & 0x8000) { SetFlag(FC, 0); Ret_RTL(); return; }
    a = ram16(ST_STAGE) & 0x0F;
    xlda(ram16(ST_STAGE)); xlda(a); xcmp(a, 6);
    if (a >= 6) {
        int end;
        n = ram16(0x7E5E3E) + 1;
        xlda(n);
        ram16_set(0x7E5E3E, n);
        a = ram16(ST_STAGE) & 0x0F;
        xlda(ram16(ST_STAGE)); xlda(a); xcmp(a, 7);
        if (a == 7) {
            a = ram16(ST_STAGE) & 0xF0;
            xlda(ram16(ST_STAGE)); xlda(a);
            xcmp(a, 0x140);
            uint16_t x = a >> 3;
            xlda(x); SetFlag(FC, 0);
            xldx(x);
            uint16_t lim = PeekLong16(0xC1CEB8 + x);
            xlda(lim); xcmp(lim, n);
            end = lim < n;
        } else {
            xlda(n); xcmp(n, 0xC0);
            end = n >= 0xC0;
        }
        if (!end) {
            xlda(0xFFFF);
            ram16_set(0x7E5E38, 0xFFFF);
            SetFlag(FC, 1);
            Ret_RTL();
            return;
        }
        xlda(0x0800);
        ram16_set(0x7E806E, 0x0800);
    }
    xlda(0x8000);
    ram16_set(0x7E5E40, 0x8000);
    xlda(0);
    ram16_set(0x7E5E38, 0);
    SetFlag(FC, 0);
    Ret_RTL();
}

/* C1:3CE7  Per-frame stage object update for player 1 (the object loop). */
static void sub_C13CE7(void)
{
    Cpu *c = g_cpu;
    CallLong(0xC1540F);          /* BuildObjLists */
    CallLong(0xC10592);          /* PlayerTargetCells */
    CallLong(0xC020FA);          /* ClearOamBuffer */
    ram8_set(0x6A, 0); ram8_set(0x6B, 0x80); ram8_set(0x6C, 0x7E);
    c->a = 0x18;
    ram16_set(0x7E8008, 0x18);
    CallLong(0xC0A4F7);
    CallLong(0xC13C7F);
    if (!GetFlag(FC)) {
        CallLong(0xC13D54);
        if (!GetFlag(FC)) {
            CallLong(0xC022E2);
            CallLong(0xC03686);
            CallLong(0xC14031);  /* PlayerTileHandler */
            c->a = 0;
            SetNZ16(0);
            CallLong(0xC14281);  /* WorldStageUpdate */
            CallLong(0xC15489);
            CallLong(0xC13D83);
            CallLong(0xC02945);
            CallLong(0xC10652);
        }
    }
    CallLong(0xC0224A);
    CallLong(0xC13F90);
    CallLong(0xC0A120);
    Ret_RTL();
}

/* C1:5489  Player object update: hit checks, motion, platform drift, tile
 * update, per-player sprite helpers. */
static void sub_C15489(void)
{
    Cpu *c = g_cpu;
    c->a = ind16(0x6A, 0);
    if (c->a & 0x0800) { CallLong(0xC0A7FA); Ret_RTL(); return; }
    uint16_t a = st_ldy(0x52);
    if (a & 1) {
        a = st_ldy(0x52);
        if (!(a & 0x0800)) {
            CallLong(0xC0A834);
            CallLong(0xC15518);   /* PlayerEnemyContact */
            CallLong(0xC0A5C9);   /* PlayerHitCheck */
            CallLong(0xC0A570);   /* ObjFlashTick */
            Ret_RTL();
            return;
        }
    } else {
        CallLong(0xC0A5C9);
        CallLong(0xC15518);
        CallLong(0xC0C01C);       /* PlayerMotionUpdate */
    }
    CallLong(0xC0A2B8);
    CallLong(0xC0A380);           /* ObjMove */
    CallLong(0xC15643);           /* ObjDrift */
    CallLong(0xC0A228);
    CallLong(0xC0A570);
    CallLong(0xC0A6FD);
    c->a = st_ldy(0x18);
    ram16_set(0x4C, c->a);
    c->a = st_ldy(0x10);
    ram16_set(0x4A, c->a);
    CallLong(0xC0A515);           /* TileGfxIndexAtXY */
    c->a = ram16(0x46);
    c->y = 0xAA;
    ind16_set(0x6A, 0xAA, c->a);
    CallLong(0xC0BEA6);           /* ObjTileUpdate */
    a = st_ldy(0x7E);
    c->a = a & 0xFF00;
    if (c->a) { Ret_RTL(); return; }
    a = st_ldy(0x52);
    if (a & 0x0800) { Ret_RTL(); return; }
    CallLong(0xC0A98E);
    CallLong(0xC0986A);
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

/* World palette animation (C1:42A5, 42FD, 4355, 43AD, 4410): not in stage 7;
 * every `reload` frames cycles through `mod` frames of 16 colours (from the
 * ROM table `src`) into the palette buffer $7E2420 + dst. Carry ends up set
 * only when the frame counter wrapped. */
static void pal_anim(uint16_t reload, uint16_t mod, uint32_t src, uint16_t dst)
{
    Cpu *c = g_cpu;
    uint16_t a = ram16(ST_STAGE) & 0x0F;
    xlda(ram16(ST_STAGE)); xlda(a);
    xcmp(a, 7);
    if (a == 7) { Ret_RTL(); return; }
    a = ram16(0x7E5D54);
    xlda(a);
    if (a != 0) {
        a--;
        xlda(a);
        if (a != 0) { ram16_set(0x7E5D54, a); Ret_RTL(); return; }
    }
    xlda(reload);
    ram16_set(0x7E5D54, reload);
    uint16_t n = ram16(0x7E5D56) + 1;
    xlda(n);
    xcmp(n, mod);
    if (n == mod) n = 0;
    ram16_set(0x7E5D56, n);
    uint16_t d40 = n << 5, d42 = dst;
    for (int i = 0; i < 16; i++) {
        uint16_t w = PeekLong16(src + d40);
        ram16_set(0x7E2420 + d42, w);
        c->a = w;
        c->x = d42;
        d40 += 2;
        d42 += 2;
    }
    ram16_set(0x40, d40);
    ram16_set(0x42, d42);
    c->y = 0;
    SetNZ16(0);          /* dey */
    SetFlag(FC, 0);      /* the last asl shifted out a 0 */
    Ret_RTL();
}
static void sub_C142A5(void) { pal_anim(0x10, 4, 0xC1DD5C, 0x40); }
static void sub_C142FD(void) { pal_anim(0x0C, 2, 0xC1DDDC, 0x60); }
static void sub_C14355(void) { pal_anim(0x10, 2, 0xC1DE1C, 0x40); }
static void sub_C143AD(void) { pal_anim(0x10, 4, 0xC1DE5C, 0x40); }
static void sub_C14410(void) { pal_anim(0x10, 4, 0xC1DEDC, 0x40); }

/* Magnet slots (C1:44DD, 44C9, 44B5, 44A1): [$97] = the slot record at
 * $7E5828/5868/58A8/58E8; an active one (bit 15 clear) runs MagnetUpdate. */
static void magnet_slot(uint8_t lo)
{
    Cpu *c = g_cpu;
    ram8_set(0x97, lo); ram8_set(0x98, 0x58); ram8_set(0x99, 0x7E);
    c->a = ind16(0x97, 0);
    SetNZ16(c->a);
    if (!(c->a & 0x8000)) CallLong(0xC144F6);   /* MagnetUpdate */
    Ret_RTL();
}
static void sub_C144DD(void) { magnet_slot(0x28); }
static void sub_C144C9(void) { magnet_slot(0x68); }
static void sub_C144B5(void) { magnet_slot(0xA8); }
static void sub_C144A1(void) { magnet_slot(0xE8); }

/* C1:4474  World 1 (magnets): first frame finds the power spots and sets up
 * the magnets; then updates the four magnet slots. */
static void World1Update(void)
{
    Cpu *c = g_cpu;
    c->a = ram16(0x7E5D58);
    if (!(c->a & 1)) {
        CallLong(0xC03761);      /* FindPowerSpots */
        CallLong(0xC1476A);      /* InitMagnets */
        c->a = ram16(0x7E5D58) | 1;
        ram16_set(0x7E5D58, c->a);
    }
    CallLong(0xC144DD);
    CallLong(0xC144C9);
    CallLong(0xC144B5);
    CallLong(0xC144A1);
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

/* C1:486A  World 2 (furnace): first frame sets the machine up, then palette
 * animation, the furnace/fuse/button logic every frame. */
static void World2Update(void)
{
    Cpu *c = g_cpu;
    c->a = ram16(0x7E5D58);
    if (!(c->a & 1)) {
        CallLong(0xC148E4);
        c->a = ram16(0x7E5D58) | 1;
        ram16_set(0x7E5D58, c->a);
    }
    CallLong(0xC142A5);
    CallLong(0xC05A73);
    CallLong(0xC1499B);   /* World2BombInFurnace */
    CallLong(0xC14922);   /* World2FuseIgnite */
    CallLong(0xC14897);   /* World2ButtonCheck */
    Ret_RTL();
}

/* C1:4897  World 2: the button cell's graphics ($1CC8 = pressed) raises the
 * furnace gate (once): sound $4C, button cell $E2, new graphics. */
static void World2ButtonCheck(void)
{
    Cpu *c = g_cpu;
    uint16_t a = ram16(0x7E5AB4);
    xlda(a);
    if (a & 0x8000) { Ret_RTL(); return; }
    a = ram16(0x7E5E30); xlda(a); xbit(a, 1);
    if (a & 1) { Ret_RTL(); return; }
    uint16_t x = ram16(0x7E5AB8);
    xlda(x); c->x = x;
    a = PeekLong16(TileGfxMap + x); xlda(a);
    xcmp(a, 0x1CC8);
    if (a != 0x1CC8) { Ret_RTL(); return; }
    a = ram16(0x7E5E30); xlda(a);
    a |= 1; xlda(a);
    ram16_set(0x7E5E30, a);
    xlda(0x4C);
    ram16_set(0x40, 0x4C);
    ram16_set(0x42, 0);
    CallLong(0xC3A4B5);
    x = ram16(0x7E5ABE); xlda(x); c->x = x;
    xlda(0xE2);
    ram16_set(TileMap + x, 0xE2);
    x = ram16(0x7E5AC0); xlda(x); c->x = x;
    xlda(0x1C0E);
    ram16_set(TileGfxMap + x, 0x1C0E);
    Ret_RTL();
}

/* C1:4922  World 2: while the machine is lit ($7E5D5C bit 0), every $280
 * frames turns the fuse cells into fuse tiles and sounds $6A. */
static void World2FuseIgnite(void)
{
    Cpu *c = g_cpu;
    uint16_t a = ram16(0x7E5D5C);
    xlda(a); xbit(a, 1);
    if (!(a & 1)) { Ret_RTL(); return; }
    a = ram16(0x7E5D5E); xlda(a);
    if (a) {
        a--; xlda(a);
        if (a) { ram16_set(0x7E5D5E, a); Ret_RTL(); return; }
    }
    ram16_set(0x7E5D5E, 0x0280);
    ram8_set(0x7E2BF0, ram8(0x7E2BF0) & 0xFD);
    ram8_set(0x7E2C10, ram8(0x7E2C10) & 0xFD);
    ram8_set(0x7E2C30, ram8(0x7E2C30) & 0xFD);
    uint16_t x = 0;
    for (;;) {
        uint16_t cell = ram16(0x7E30F0 + x);
        if (cell & 0x8000) break;
        ram16_set(TileMap + cell, 1);
        ram16_set(CellItems + cell, 1);
        x += 2;
        cell = ram16(0x7E30F0 + x);
        ram16_set(TileGfxMap + cell, ram16(TileGfxMap2 + cell));
        x += 2;
    }
    c->x = x;
    xlda(0x6A);
    ram16_set(0x40, 0x6A);
    ram16_set(0x42, 0);
    CallLong(0xC3A4B5);
    Ret_RTL();
}

/* C1:49D2  Is the bomb [$82]'s cell ($0A) in the list of furnace cells
 * ($7E2FF0, 4 bytes each)? Carry set: yes (starts the machine). */
static void sub_C149D2(void)
{
    Cpu *c = g_cpu;
    uint16_t cell = ind16(0x82, 0x0A);
    c->y = 0x0A;
    ram16_set(0x40, cell);
    uint16_t x = 0;
    for (;;) {
        uint16_t e = ram16(0x7E2FF0 + x);
        xlda(e);
        c->x = x;
        if (e & 0x8000) { SetFlag(FC, 0); Ret_RTL(); return; }
        xcmp(e, cell);
        if (e == cell) break;
        x += 4;
    }
    ram16_set(0x7E5D5E, 0x40);
    uint16_t a = ram16(0x7E5D5C); xlda(a);
    a |= 1; xlda(a);
    ram16_set(0x7E5D5C, a);
    SetFlag(FC, 1);
    Ret_RTL();
}

/* C1:499B  World 2: a lit bomb ($4000) inside the furnace starts the machine. */
static void World2BombInFurnace(void)
{
    Cpu *c = g_cpu;
    uint16_t a = ram16(0x7E5D5C);
    xlda(a); xbit(a, 1);
    if (a & 1) { Ret_RTL(); return; }
    ram8_set(0x84, 0x7F);
    ram16_set(0x1C, 0);
    for (;;) {
        uint16_t x = ram16(0x1C);
        c->x = x;
        uint16_t b = ram16(0x7E2960 + x);
        xlda(b);
        xcmp(b, 0xFFFF);
        if (b == 0xFFFF) break;
        ram16_set(0x82, b);
        a = ind16(0x82, 0); xlda(a); xbit(a, 0x4000);
        if (a & 0x4000) {
            CallLong(0xC149D2);
            if (GetFlag(FC)) break;
        }
        ram16_set(0x1C, ram16(0x1C) + 2);
    }
    Ret_RTL();
}

/* C1:4A02  World 3. */
static void World3Update(void)
{
    g_cpu->a = 0xFFFF;
    ram16_set(0x7E5D60, 0xFFFF);
    CallLong(0xC142FD);
    CallLong(0xC05A73);
    CallLong(0xC06376);
    Ret_RTL();
}

/* C1:4A16  World 4. */
static void World4Update(void)
{
    CallLong(0xC14355);
    CallLong(0xC14A1F);
    Ret_RTL();
}

/* C1:4A1F  World 4: the cell graphics $0B26 at $7E5AC8 (once) sounds $4C and
 * spawns the platform object. */
static void sub_C14A1F(void)
{
    Cpu *c = g_cpu;
    uint16_t a = ram16(0x7E5AC4);
    xlda(a);
    if (a & 0x8000) { Ret_RTL(); return; }
    a = ram16(0x7E5E30); xlda(a); xbit(a, 2);
    if (a & 2) { Ret_RTL(); return; }
    uint16_t x = ram16(0x7E5AC8);
    xlda(x); c->x = x;
    a = PeekLong16(TileGfxMap + x); xlda(a);
    xcmp(a, 0x0B26);
    if (a != 0x0B26) { Ret_RTL(); return; }
    a = ram16(0x7E5E30); xlda(a);
    a |= 2; xlda(a);
    ram16_set(0x7E5E30, a);
    xlda(0x4C);
    ram16_set(0x40, 0x4C);
    ram16_set(0x42, 0);
    CallLong(0xC3A4B5);
    CallLong(0xC14AD7);
    Ret_RTL();
}

/* C1:4B06  World 5: traps, crumble floor, palette animation. */
static void World5Update(void)
{
    uint16_t a = ram16(0x7E5D58);
    xlda(a); xbit(a, 1);
    if (!(a & 1)) {
        CallLong(0xC14D5E);   /* FindTraps */
        CallLong(0xC14BED);
        a = ram16(0x7E5D58); xlda(a);
        a |= 1; xlda(a);
        ram16_set(0x7E5D58, a);
    }
    a = ram16(0x7E5AAC);
    xlda(a); xcmp(a, 0xFFFF);
    int d = (a == 0xFFFF);
    if (!d) { xbit(a, 1); d = (a & 1) != 0; }
    CallLong(d ? 0xC143AD : 0xC14410);
    CallLong(0xC14C4A);       /* TrapUpdate */
    CallLong(0xC14B43);       /* CrumbleUpdate */
    Ret_RTL();
}

/* C1:4B43  Crumble floor: a flagged ($8000) tile $25 that player 1 has left
 * gets its next CrumbleStep. */
static void CrumbleUpdate(void)
{
    Cpu *c = g_cpu;
    load_cv();
    uint16_t p = 0x59AA;
    ram8_set(0x97, 0xAA); ram8_set(0x98, 0x59); ram8_set(0x99, 0x7E);
    for (;;) {
        uint16_t a = ram16(0x7E0000 | p);
        xlda(a);
        xcmp(a, 0xFFFF);
        if (a == 0xFFFF) break;
        xbit(a, 1);
        if (!(a & 1)) {
            xbit(a, 0x8000);
            if (a & 0x8000) {
                uint16_t cell = ram16(0x7E0000 | (uint16_t)(p + 2));
                c->y = 2;
                xlda(cell);
                uint16_t pc = ram16(Player1 + OBJ_CELL);
                xcmp(cell, pc);
                if (cell != pc) {
                    c->x = cell;
                    uint16_t t = PeekLong16(TileMap + cell);
                    xlda(t);
                    t &= 0x3F; xlda(t);
                    xcmp(t, 0x25);
                    if (t == 0x25) CallLong(0xC14B8B);
                }
            }
        }
        p = adc16(ram16(0x97), 8, 0);
        ram16_set(0x97, p);
    }
    store_cv();
    Ret_RTL();
}

/* C1:4B8B  $25 -> $65 (cracked) -> $D3 (hole) for the crumble entry at [$97]. */
static void CrumbleStep(void)
{
    Cpu *c = g_cpu;
    uint16_t a = ind16(0x97, 0) & 0x7FFF;
    xlda(a);
    ind16_set(0x97, 0, a);
    xbit(a, 0x4000);
    if (!(a & 0x4000)) {
        a |= 0x4000; xlda(a);
        ind16_set(0x97, 0, a);
        uint16_t x = ind16(0x97, 4);
        ram16_set(TileGfxMap + x, 0x1828);
        ram16_set(TileGfxMap2 + x, 0x1828);
        x = ind16(0x97, 2);
        uint16_t t = ram16(TileMap + x) | 0x40;
        ram16_set(TileMap + x, t);
        ram16_set(CellItems + x, t);
        c->a = t; c->x = x; c->y = 2;
        SetNZ16(t);
    } else {
        a = ind16(0x97, 0) | 1;
        ind16_set(0x97, 0, a);
        uint16_t x = ind16(0x97, 4);
        ram16_set(TileGfxMap + x, 0x1826);
        ram16_set(TileGfxMap2 + x, 0x1826);
        x = ind16(0x97, 2);
        ram16_set(TileMap + x, 0xD3);
        ram16_set(CellItems + x, 0xD3);
        c->a = 0xD3; c->x = x; c->y = 2;
        SetNZ16(0xD3);
    }
    Ret_RTL();
}

/* C1:4D37  Clears bit 15 of every trap entry ($7E5928, 8 bytes each). */
static void sub_C14D37(void)
{
    Cpu *c = g_cpu;
    load_cv();
    ram8_set(0x97, 0x28); ram8_set(0x98, 0x59); ram8_set(0x99, 0x7E);
    uint16_t p = 0x5928;
    for (;;) {
        uint16_t a = ram16(0x7E0000 | p);
        c->a = a;
        xcmp(a, 0xFFFF);
        if (a == 0xFFFF) break;
        ram16_set(0x7E0000 | p, a & 0x7FFF);
        p = adc16(ram16(0x97), 8, 0);
        ram16_set(0x97, p);
    }
    store_cv();
    Ret_RTL();
}

/* C1:4CAB  Traps: marks the entries ($8000) whose tile $63 cell is next to
 * player 1; entries whose tile changed get bit 0 (done). */
static void sub_C14CAB(void)
{
    Cpu *c = g_cpu;
    CallLong(0xC14D37);
    ram8_set(0x97, 0x28); ram8_set(0x98, 0x59); ram8_set(0x99, 0x7E);
    CallLong(0xC0BEA6);          /* ObjTileUpdate */
    uint16_t p1 = ram16(Player1 + OBJ_CELL);
    xlda(p1);
    ram16_set(0x40, p1);
    uint16_t c42 = adc16(p1, 2, 0);
    ram16_set(0x42, c42);
    uint16_t c44 = adc16(p1, 0xFFFE, 0);
    ram16_set(0x44, c44);
    uint16_t c46 = adc16(p1, 0xFF80, 0);
    ram16_set(0x46, c46);
    uint16_t c48 = adc16(p1, 0x80, 0);
    ram16_set(0x48, c48);
    int cc = fc, vv = fv;
    ram16_set(0x5E, 0x10);
    for (;;) {
        uint16_t p = ram16(0x97);
        uint16_t a = ram16(0x7E0000 | p);
        xlda(a);
        xcmp(a, 0xFFFF);
        if (a == 0xFFFF) { SetFlag(FV, vv); Ret_RTL(); return; }
        xbit(a, 1);
        if (!(a & 1)) {
            c->y = 2;
            uint16_t x = ram16(0x7E0000 | (uint16_t)(p + 2));
            xlda(x); c->x = x;
            uint16_t t = PeekLong16(TileMap + x);
            xlda(t);
            xcmp(t, 0x63);
            if (t != 0x63) {
                a = ram16(0x7E0000 | p); xlda(a);
                a |= 1; xlda(a);
                ram16_set(0x7E0000 | p, a);
            } else {
                xlda(x);
                xcmp(x, c42);
                int hit = (x == c42);
                if (!hit) { xcmp(x, c44); hit = (x == c44); }
                if (!hit) { xcmp(x, c46); hit = (x == c46); }
                if (!hit) { xcmp(x, c48); hit = (x == c48); }
                if (hit) {
                    a = ram16(0x7E0000 | p); xlda(a);
                    a |= 0x8000; xlda(a);
                    ram16_set(0x7E0000 | p, a);
                }
            }
        }
        p = adc16(ram16(0x97), 8, 0);
        cc = fc; vv = fv;
        ram16_set(0x97, p);
        uint16_t n = ram16(0x5E) - 1;
        ram16_set(0x5E, n);
        c->a = p;
        SetNZ16(n);
        SetFlag(FC, cc); SetFlag(FV, vv);
        if (n == 0) break;
    }
    Ret_RTL();
}

/* C1:4C77  One trap entry [$97]: unless done, shows it armed or blinking. */
static void sub_C14C77(void)
{
    Cpu *c = g_cpu;
    uint16_t a = ind16(0x97, 0);
    xlda(a); xbit(a, 1);
    if (a & 1) { Ret_RTL(); return; }
    xbit(a, 0x8000);
    uint16_t x = ind16(0x97, 4);
    c->y = 4;
    xlda(x);
    c->x = x;
    uint16_t g;
    if (!(a & 0x8000)) {
        g = 0x1808;
        xlda(g);
    } else {
        c->y = 0x1B8E; SetNZ16(0x1B8E);
        uint16_t fr = ram16(0x32);
        xlda(fr); xbit(fr, 2);
        if (fr & 2) { c->y = 0x1BA0; SetNZ16(0x1BA0); }
        g = c->y;
        xlda(g);
    }
    ram16_set(TileGfxMap + x, g);
    Ret_RTL();
}

/* C1:4C4A  Traps: refresh the near markers, then every trap entry. */
static void TrapUpdate(void)
{
    Cpu *c = g_cpu;
    CallLong(0xC14CAB);
    ram8_set(0x97, 0x28); ram8_set(0x98, 0x59); ram8_set(0x99, 0x7E);
    load_cv();
    for (;;) {
        c->y = 0;
        uint16_t a = ind16(0x97, 0);
        c->a = a;
        xcmp(a, 0xFFFF);
        if (a == 0xFFFF) break;
        store_cv();
        CallLong(0xC14C77);
        load_cv();
        uint16_t p = adc16(ram16(0x97), 8, 0);
        ram16_set(0x97, p);
    }
    store_cv();
    Ret_RTL();
}

/* cmp with the carry set in the live P at once. */
static uint16_t cmpC16(uint16_t a, uint16_t b)
{
    uint16_t d = cmp16(a, b);
    SetFlag(FC, fc);
    return d;
}

/* C1:9490  The exit object's timer ($0C) reached $0FFF: the exit cell's item
 * byte becomes the tile again. */
static void sub_C19490(void)
{
    Cpu *c = g_cpu;
    uint16_t a = st_ldy(0x0C);
    xcmp(a, 0x0FFF);
    if (a != 0x0FFF) { Ret_RTL(); return; }
    uint16_t x = st_ldy(0xA8);
    c->x = x;
    SetNZ16(x);
    a = ram16(CellItems + x);
    xlda(a);
    a &= 0x7F;
    xlda(a);
    ram16_set(TileMap + x, a);
    ram16_set(CellItems + x, a);
    Ret_RTL();
}

/* C1:94B1  Player 1 pushed up into the exit cell above ($806E bit 11 while
 * on stage tile type 1): snaps its y to the cell centre. */
static void sub_C194B1(void)
{
    Cpu *c = g_cpu;
    uint16_t a = ram8(0x7E80B4);
    xlda(a);
    xcmp(a, 1);
    if (a != 1) { Ret_RTL(); return; }
    a = ram16(0x7E806E);
    xlda(a); xbit(a, 0x0800);
    if (!(a & 0x0800)) { Ret_RTL(); return; }
    a = ram16(0x7E8018); xlda(a);
    a = st_adc(a, 0xFFF8);
    ram16_set(0x4C, a);
    a = ram16(0x7E8010); xlda(a);
    ram16_set(0x4A, a);
    CallLong(0xC0BFE2);          /* MapTileAtXY */
    xlda(c->x);
    uint16_t o = st_ldy(0xA8);
    xcmp(c->x, o);
    if (c->x != o) { Ret_RTL(); return; }
    a = ram16(Player1 + OBJ_CELL); xlda(a);
    CallLong(0xC0EE1C);          /* CellCentreXY */
    a = ram16(0x44); xlda(a);
    ram16_set(0x7E8018, a);
    Ret_RTL();
}

/* C1:9601  The exit is opening: sound $4B once, then a counter; when it
 * runs out (or in worlds 1 and 3 at once) the exit object ($C0 bit 15) fires
 * and the player is told to walk in. */
static void sub_C19601(void)
{
    uint16_t a = ram16(0x7E5DDA);
    xlda(a);
    if (!(a & 0x8000)) {
        a |= 0x8000; xlda(a);
        ram16_set(0x7E5DDA, a);
        xlda(0x4B);
        ram16_set(0x40, 0x4B);
        ram16_set(0x42, 0);
        CallLong(0xC3A4B5);
    }
    a = ram16(ST_STAGE) & 0xF0;
    xlda(ram16(ST_STAGE)); xlda(a); xcmp(a, 0x10);
    int open_ = (a == 0x10);
    if (!open_) { xcmp(a, 0x30); open_ = (a == 0x30); }
    if (!open_) {
        a = ram16(0x7E5DD8) + 1; xlda(a);
        ram16_set(0x7E5DD8, a);
        xcmp(a, 0x40);
        if (a < 0x40) { Ret_RTL(); return; }
        xlda(0x71);
        ram16_set(0x40, 0x71);
        ram16_set(0x42, 0);
        CallLong(0xC3A4B5);
    }
    a = xl16(0xC0); a |= 0x8000; xlda(a);
    ind16_set(0x6A, 0xC0, a);
    xlda(0);
    ram16_set(0x7E840C, 0);
    ram16_set(0x7E8468, 0);
    a = ram16(0x7E846A); xlda(a);
    a++; xlda(a); a++; xlda(a);
    ram16_set(0x7E846A, a);
    Ret_RTL();
}

/* C1:9661  Player 1 on the exit's cell and within 8 pixels of its centre: the
 * player is captured by the exit (carry set), otherwise carry clear. */
static void sub_C19661(void)
{
    Cpu *c = g_cpu;
    uint16_t a = st_ldy(0xA8);
    uint16_t cell = ram16(Player1 + OBJ_CELL);
    xcmp(a, cell);
    if (a != cell) { SetFlag(FC, 0); Ret_RTL(); return; }
    load_cv();
    for (int pass = 0; pass < 2; pass++) {
        a = st_ldy(pass ? 0x18 : 0x10);
        a = sbc16(a, ram16(pass ? 0x7E8018 : 0x7E8010), 1);
        xlda(a); SetFlag(FC, fc); SetFlag(FV, fv);
        if (a & 0x8000) { a = ~a; xlda(a); a++; xlda(a); }
        xcmp(a, 8);
        if (a >= 8) { SetFlag(FC, 0); Ret_RTL(); return; }
    }
    int v = fv;
    a = st_ldy(0xC0) | 0x4000; xlda(a);
    ind16_set(0x6A, 0xC0, a);
    a = ram16(0x7E8060) | 0x8000; xlda(a);
    ram16_set(0x7E8060, a);
    ram16_set(0x7E8062, ram16(0x6A));
    ram16_set(0x7E8010, ind16(0x6A, 0x10));
    ram16_set(0x7E8018, ind16(0x6A, 0x18));
    c->y = 0x18;
    ram16_set(0x7E8050, 8);
    ram16_set(0x7E800E, (ram16(0x7E800E) | 0x3000) & 0x3FFF);
    ram16_set(0x7E800C, 0x0FFF);
    ram16_set(0x7E806E, 0);
    ram16_set(0x7E8014, 0);
    ram16_set(0x7E8016, 0);
    ram16_set(0x7E801C, 0);
    ram16_set(0x7E801E, 0);
    c->a = 0;
    SetNZ16(0);
    SetFlag(FC, 1);
    SetFlag(FV, v);
    Ret_RTL();
}

/* C1:94F6  The exit object's per-frame logic: blocked exit (negative
 * Exit_Blocked) captures the player at the end and turns enemies on the exit
 * cell into the exit guard; an open exit counts down (C1:9601). */
static void sub_C194F6(void)
{
    Cpu *c = g_cpu;
    c->a = ram16(Exit_Blocked);
    if (!(c->a & 0x8000)) {
        uint16_t a = st_ldy(0xC0);
        if (a & 0x8000) { CallLong(0xC19490); Ret_RTL(); return; }
        c->a = ram16(Exit_PanelState);
        if (!(c->a & 0x8000)) { CallLong(0xC194B1); Ret_RTL(); return; }
        CallLong(0xC19601);
        Ret_RTL();
        return;
    }
    CallLong(0xC194B1);
    c->a = 0;
    ram16_set(0x7E5DD8, 0);
    ram16_set(0x7E5DDA, 0);
    c->a = ram16(ST_STAGE) & 0x0F;
    cmpC16(c->a, 6);
    if (fc) { Ret_RTL(); return; }
    uint16_t a = st_ldy8(0xB4);
    cmpC16(a, 1);
    if (a != 1) { Ret_RTL(); return; }
    ram16_set(0x7E8404, ram16(0x7E8404) | 0x20);
    ram8_set(0x7E84B9, 0xC0);
    ram8_set(0x99, 0x7E);
    ram16_set(0x22, 0);
    for (;;) {
        uint16_t x = ram16(0x22);
        c->x = x;
        a = ram16(0x7E2620 + x);
        c->a = a;
        cmpC16(a, 0xFFFF);
        if (a == 0xFFFF) { Ret_RTL(); return; }
        ram16_set(0x97, a);
        a = ind16(0x97, 4);
        c->y = 4;
        c->a = a;
        int skip = 1;
        if ((a & 0x8000) && (a & 0x2000)) {
            skip = 0;
            uint16_t xx = 0;
            for (;;) {
                uint16_t w = PeekLong16(0xC5D554 + xx);
                c->a = w;
                c->x = xx;
                if (w & 0x8000) break;
                c->y = 0x7E;
                cmpC16(w, ind16(0x97, 0x7E));
                if (w == ind16(0x97, 0x7E)) { skip = 1; break; }
                xx += 2;
            }
        }
        if (!skip) {
            a = (ind16(0x97, 4) & 0x1FFF) | 0x20;
            ind16_set(0x97, 4, a);
            ind8_set(0x97, 0xB9, 0x80);
            for (int i = 0; i < 0x13; i++) ind16_set(0x97, 0xBA + 2 * i, 0);
            ind16_set(0x97, 0x46, ind16(0x97, 0x56));
            ind16_set(0x97, 0x48, ind16(0x97, 0x58));
            ind8_set(0x97, 0x43, ind8(0x97, 0x55));
            a = ind16(0x97, 0x38);
            ind16_set(0x97, 0xA8, a);
            ind16_set(0x97, 0x4C, a);
            c->a = a;
            c->y = 0x4C;
            CallLong(0xC0EE1C);
            ind16_set(0x97, 0x10, ram16(0x42));
            ind16_set(0x97, 0x18, ram16(0x44));
            Ret_RTL();
            return;
        }
        ram16_set(0x22, ram16(0x22) + 2);
    }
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

/* HUD glyph run into VRAM at `addr`: tile bytes first..first+n-1 with attr $20. */
static void st_vram_run(uint16_t addr, uint8_t first, int n)
{
    ppu_w(0x2116, addr & 0xFF);
    ppu_w(0x2117, addr >> 8);
    for (int i = 0; i < n; i++) {
        ppu_w(0x2118, first + i);
        ppu_w(0x2119, 0x20);
    }
}

/* C1:07F1  Pause text: shows the "pause" glyph rows in the HUD while the pause
 * latch (bit 0 of $7E5E36) is set, else clears the rows. */
static void sub_C107F1(void)
{
    Cpu *c = g_cpu;
    c->a = ram16(0x7E5E36);
    if (!(c->a & 1)) { CallLong(0xC108B8); Ret_RTL(); return; }
    st_vram_run(0x5D8C, 0xE8, 8);
    st_vram_run(0x5DAC, 0xF8, 8);
    c->a = (c->a & 0xFF00) | 0x20;
    SetM8(0);
    Ret_RTL();
}

/* C1:1E1D  HUD cell at VRAM $5C2F: glyphs $83, $C2, $C3, $83 (palette $28). */
static void sub_C11E1D(void)
{
    Cpu *c = g_cpu;
    static const uint8_t g[4] = { 0x83, 0xC2, 0xC3, 0x83 };
    ppu_w(0x2116, 0x2F);
    ppu_w(0x2117, 0x5C);
    for (int i = 0; i < 4; i++) {
        ppu_w(0x2118, g[i]);
        ppu_w(0x2119, 0x28);
    }
    c->a = (c->a & 0xFF00) | 0x28;
    SetNZ8(0x28);
    SetM8(0);
    Ret_RTL();
}

/* C1:363E  Stage-end wait: with the pad idle / counter run out, or the
 * player 1 object in its end state, sets bit 14 of the game-mode flags. */
static void sub_C1363E(void)
{
    uint16_t a = ram16(0xB9);
    int to_wait = 1;     /* 1: C1:3654, 2: C1:3675, 3: C1:3684 */
    xlda(a); xbit(a, 0x1000);
    if (a & 0x1000) {
        a = ram16(0xC3); xlda(a);
        if (a) to_wait = 2;
        else {
            a = ram16(0x7E5C6C) - 1; xlda(a);
            ram16_set(0x7E5C6C, a);
            if (!a) to_wait = 2;
        }
    }
    if (to_wait == 1) {
        a = ram16(0x7E8002); xlda(a); xbit(a, 0x4000);
        if (a & 0x4000) to_wait = 2;
        else {
            CallLong(0xC00A27);
            a = ram16(Player1); xlda(a); xbit(a, 0x0800);
            if (!(a & 0x0800)) { Ret_RTL(); return; }
            a = ram16(0x7E800C); xlda(a); xcmp(a, 0x0FFF);
            if (a != 0x0FFF) { Ret_RTL(); return; }
            to_wait = 3;
        }
    }
    if (to_wait == 2) {
        a = ram16(0x7E5E5C); xlda(a);
        if (a) {
            a--; xlda(a);
            if (a) { ram16_set(0x7E5E5C, a); Ret_RTL(); return; }
        }
    }
    a = ram16(0xB9); xlda(a);
    a |= 0x4000; xlda(a);
    ram16_set(0xB9, a);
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
    { 0xC10E6C, "sub_C10E6C", sub_C10E6C, FM | FX, 0, 0 }, \
    { 0xC10D73, "sub_C10D73", sub_C10D73, FM | FX, 0, 0 }, \
    { 0xC17000, "ObjectClearHook", ObjectClearHook, FM | FX, 0, 0 }, \
    { 0xC13547, "sub_C13547", sub_C13547, FM | FX, 0, 0 }, \
    { 0xC107F1, "sub_C107F1", sub_C107F1, FM | FX, 0, 0 }, \
    { 0xC11E1D, "sub_C11E1D", sub_C11E1D, FM | FX, 0, 0 }, \
    { 0xC1363E, "sub_C1363E", sub_C1363E, FM | FX, 0, 0 }, \
    { 0xC100BD, "sub_C100BD", sub_C100BD, FM | FX, 0, 0 }, \
    { 0xC15B3E, "sub_C15B3E", sub_C15B3E, FM | FX, 0, 0 }, \
    { 0xC1232C, "sub_C1232C", sub_C1232C, FM | FX, 0, 0 }, \
    { 0xC1239D, "Check8FPanels", Check8FPanels, FM | FX, 0, 0 }, \
    { 0xC123ED, "sub_C123ED", sub_C123ED, FM | FX, 0, 0 }, \
    { 0xC12413, "KillAllType8F", KillAllType8F, FM | FX, 0, 0 }, \
    { 0xC19490, "sub_C19490", sub_C19490, FM | FX, 0, 0 }, \
    { 0xC194B1, "sub_C194B1", sub_C194B1, FM | FX, 0, 0 }, \
    { 0xC19601, "sub_C19601", sub_C19601, FM | FX, 0, 0 }, \
    { 0xC19661, "sub_C19661", sub_C19661, FM | FX, 0, 0 }, \
    { 0xC194F6, "sub_C194F6", sub_C194F6, FM | FX, 0, 0 }, \
    { 0xC1486A, "World2Update", World2Update, FM | FX, 0, 0 }, \
    { 0xC14897, "World2ButtonCheck", World2ButtonCheck, FM | FX, 0, 0 }, \
    { 0xC14922, "World2FuseIgnite", World2FuseIgnite, FM | FX, 0, 0 }, \
    { 0xC149D2, "sub_C149D2", sub_C149D2, FM | FX, 0, 0 }, \
    { 0xC1499B, "World2BombInFurnace", World2BombInFurnace, FM | FX, 0, 0 }, \
    { 0xC14A02, "World3Update", World3Update, FM | FX, 0, 0 }, \
    { 0xC14A16, "World4Update", World4Update, FM | FX, 0, 0 }, \
    { 0xC14A1F, "sub_C14A1F", sub_C14A1F, FM | FX, 0, 0 }, \
    { 0xC14B06, "World5Update", World5Update, FM | FX, 0, 0 }, \
    { 0xC14B43, "CrumbleUpdate", CrumbleUpdate, FM | FX, 0, 0 }, \
    { 0xC14B8B, "CrumbleStep", CrumbleStep, FM | FX, 0, 0 }, \
    { 0xC14D37, "sub_C14D37", sub_C14D37, FM | FX, 0, 0 }, \
    { 0xC14CAB, "sub_C14CAB", sub_C14CAB, FM | FX, 0, 0 }, \
    { 0xC14C77, "sub_C14C77", sub_C14C77, FM | FX, 0, 0 }, \
    { 0xC14C4A, "TrapUpdate", TrapUpdate, FM | FX, 0, 0 }, \
    { 0xC142A5, "sub_C142A5", sub_C142A5, FM | FX, 0, 0 }, \
    { 0xC142FD, "sub_C142FD", sub_C142FD, FM | FX, 0, 0 }, \
    { 0xC14355, "sub_C14355", sub_C14355, FM | FX, 0, 0 }, \
    { 0xC143AD, "sub_C143AD", sub_C143AD, FM | FX, 0, 0 }, \
    { 0xC14410, "sub_C14410", sub_C14410, FM | FX, 0, 0 }, \
    { 0xC144DD, "sub_C144DD", sub_C144DD, FM | FX, 0, 0 }, \
    { 0xC144C9, "sub_C144C9", sub_C144C9, FM | FX, 0, 0 }, \
    { 0xC144B5, "sub_C144B5", sub_C144B5, FM | FX, 0, 0 }, \
    { 0xC144A1, "sub_C144A1", sub_C144A1, FM | FX, 0, 0 }, \
    { 0xC14474, "World1Update", World1Update, FM | FX, 0, 0 }, \
    { 0xC1334B, "sub_C1334B", sub_C1334B, FM | FX, 0, 0 }, \
    { 0xC1581C, "sub_C1581C", sub_C1581C, FM | FX, 0, 0 }, \
    { 0xC1226F, "sub_C1226F", sub_C1226F, FM | FX, 0, 0 }, \
    { 0xC14E82, "sub_C14E82", sub_C14E82, FM | FX, 0, 0 }, \
    { 0xC14281, "WorldStageUpdate", WorldStageUpdate, FM | FX, 0, 0 }, \
    { 0xC13D54, "sub_C13D54", sub_C13D54, FM | FX, 0, 0 }, \
    { 0xC13C7F, "sub_C13C7F", sub_C13C7F, FM | FX, 0, 0 }, \
    { 0xC13CE7, "sub_C13CE7", sub_C13CE7, FM | FX, 0, IGN_X /* only the stage frame lists call it; X is whatever bombs left */ }, \
    { 0xC15489, "sub_C15489", sub_C15489, FM | FX, 0, 0 }, \
    { 0xC15518, "PlayerEnemyContact", Enemy_PlayerContact, FM | FX, 0, 0 }, \
    { 0xC1348D, "sub_C1348D", sub_C1348D, FM | FX, 0, 0 }, \
    { 0xC136A3, "sub_C136A3", sub_C136A3, FM | FX, 0, 0 }, \
    { 0xC13733, "sub_C13733", sub_C13733, FM | FX, 0, 0 }, \
    { 0xC1368C, "sub_C1368C", sub_C1368C, FM | FX, 0, 0 }, \
    { 0xC13830, "sub_C13830", sub_C13830, FM | FX, 0, 0 }, \
    { 0xC137EF, "sub_C137EF", sub_C137EF, FM | FX, 0, 0 }, \
    { 0xC13F90, "ObjOffscreen", ObjOffscreen, FM | FX, 0, 0 }, \
    { 0xC13D8D, "sub_C13D8D", sub_C13D8D, FM | FX, 0, 0 }, \
    { 0xC13D83, "sub_C13D83", sub_C13D83, FM | FX, 0, 0 }, \
    { 0xC10652, "sub_C10652", sub_C10652, FM | FX, 0, 0 }, \
    { 0xC1210C, "sub_C1210C", sub_C1210C, FM | FX, 0, 0 }, \
    { 0xC153D4, "sub_C153D4", sub_C153D4, FM | FX, 0, 0 }, \
    { 0xC10B2C, "sub_C10B2C", sub_C10B2C, FM | FX, 0, 0 }, \
    { 0xC10A04, "sub_C10A04", sub_C10A04, FM | FX, 0, 0 }, \
    { 0xC10A4E, "sub_C10A4E", sub_C10A4E, FM | FX, 0, 0 }, \
    { 0xC10A98, "sub_C10A98", sub_C10A98, FM | FX, 0, 0 }, \
    { 0xC10AE2, "sub_C10AE2", sub_C10AE2, FM | FX, 0, 0 }, \
    { 0xC109C3, "sub_C109C3", sub_C109C3, FM | FX, 0, 0 }, \
    { 0xC10971, "sub_C10971", sub_C10971, FM | FX, 0, 0 }, \
    { 0xC14DBB, "sub_C14DBB", sub_C14DBB, FM | FX, 0, 0 }, \
    { 0xC11D94, "sub_C11D94", sub_C11D94, FM | FX, 0, 0 },
