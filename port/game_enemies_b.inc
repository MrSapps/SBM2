/* Routines translated by the enemies_b work item (see docs/port-parallel.md).
 * Included by game.c after the shared helpers, so obj_r/obj_w/ppu_w/adc16 ... are visible. */
#define EB_BOMBLIST 0x7E2960
#define EB_PLAYER1_CELL 0x7E80A8
#define EB_CELLITEMS 0x7FD000


/* C1:BD92 ChaseAnimFromDir  Direction (+$6C) changed since +$DA: remember it, clear
 * +$68 bit 15 and +$50, and pick the walking animation $0A/$0E/$0C/$08 (right/left/down/up).
 * Carry = (+$6C >= +$DA) from the compare. */
static void ChaseAnimFromDir(void)
{
    Cpu *c = g_cpu;
    uint16_t d = obj_r(0x6C), old = obj_r(0xDA);
    c->a = d; c->y = 0xDA;
    SetNZ16(cmp16(d, old));
    SetFlag(FC, fc);
    if (d != old) {
        obj_w(0xDA, d);
        obj_w(0x68, obj_r(0x68) & 0x7FFF);
        obj_w(0x50, 0);
        uint16_t x = (d & 1) ? 0x0A : (d & 2) ? 0x0E : (d & 4) ? 0x0C : 0x08;
        obj_w(0x6A, x);
        c->a = x; c->x = x; c->y = 0x6A; SetNZ16(0x6A);
    }
    Ret_RTL();
}

/* C1:CB53 Enemy93ChaseAnim  Same as ChaseAnimFromDir without clearing +$50. */
static void Enemy93ChaseAnim(void)
{
    Cpu *c = g_cpu;
    uint16_t d = obj_r(0x6C), old = obj_r(0xDA);
    c->a = d; c->y = 0xDA;
    SetNZ16(cmp16(d, old));
    SetFlag(FC, fc);
    if (d != old) {
        obj_w(0xDA, d);
        obj_w(0x68, obj_r(0x68) & 0x7FFF);
        uint16_t x = (d & 1) ? 0x0A : (d & 2) ? 0x0E : (d & 4) ? 0x0C : 0x08;
        obj_w(0x6A, x);
        c->a = x; c->x = x; c->y = 0x6A; SetNZ16(0x6A);
    }
    Ret_RTL();
}

/* C1:CB92 Enemy93SpeedUp  After each of the first 3 hits (+$BE): speed state in +$50/+$46/+$48,
 * +$BE += 1, +$68 bit 15 cleared. Carry ends set. */
static void Enemy93SpeedUp(void)
{
    uint16_t n = obj_r(0xBE);
    g_cpu->a = n; g_cpu->y = 0xBE; SetNZ16(n - 3);
    SetFlag(FC, 1);
    if (n >= 3) { Ret_RTL(); return; }
    if (n == 0) { obj_w(0x50, 1); obj_w(0x46, 1); obj_w(0x48, 0); }
    else        { obj_w(0x50, 2); obj_w(0x46, 1); obj_w(0x48, 0x8000); }
    obj_w(0xBE, n + 1);
    obj_w(0x68, obj_r(0x68) & 0x7FFF);
    g_cpu->a = obj_r(0x68); g_cpu->y = 0x68; SetNZ16(g_cpu->a);
    Ret_RTL();
}

/* C1:CAEF Enemy93  generic + x-ray sight -> chaser; faster after a hit. */
static void Enemy93(void)
{
    Cpu *c = g_cpu;
    CallLong(0xC150A4);
    CallLong(0xC165D2);
    uint16_t f = obj_r(0xC0);
    c->a = f; c->y = 0xC0; SetNZ16(f); SetFlag(FZ, !(f & 0x1000));
    if (f & 0x1000) {
        SetFlag(FZ, !(f & 0x0800));
        if (!(f & 0x0800)) { Ret_RTL(); return; }
        f &= 0xC000;
        obj_w(0xC0, f);
        c->a = f; SetNZ16(f);
        CallLong(0xC1CB92);
        CallLong(0xC163F6);
    }
    f = obj_r(0xD0);
    c->a = f; c->y = 0xD0; SetNZ16(f); SetFlag(FZ, !(f & 0x80));
    if (!(f & 0x80)) {
        CallLong(0xC18AEB);
        if (GetFlag(FC)) {
            f |= 0x80;
            obj_w(0xD0, f);
            c->a = f; c->y = 0xD0; SetNZ16(f);
        }
        f = obj_r(0xC0);
        c->a = f; c->y = 0xC0; SetNZ16(f); SetFlag(FZ, !(f & 0x8000));
        if (f & 0x8000) { CallLong(0xC16366); Ret_RTL(); return; }
        CallLong(0xC16571);
        CallLong(0xC16466);
        if (!GetFlag(FC)) CallLong(0xC163F6);
        Ret_RTL();
        return;
    }
    CallLong(0xC1CB53);
    JumpLong(0xC18843);
}

/* C1:BF59 Enemy92StartAttack  Starts the lunge: direction (+$6C) -> animation (+$6A),
 * step in cells (+$BE), stop, hp byte +$43 = $FF (old one kept in +$BB), +$BC = +$DA = 0. */
static void Enemy92StartAttack(void)
{
    uint16_t d = obj_r(0x6C), x, y;
    if (d & 1)      { x = 0x14; y = 0x0002; }
    else if (d & 2) { x = 0x18; y = 0xFFFE; }
    else if (d & 4) { x = 0x16; y = 0x0080; }
    else            { x = 0x12; y = 0xFF80; }
    ram16_set(0x40, y);
    obj_w(0x6A, x);
    obj_w(0xBE, y);
    g_cpu->a = y; g_cpu->x = x; ea_ldy(0xBE);
    CallLong(0xC1C6CE);
    obj_w(0x50, 0); obj_w(0x0C, 0); obj_w(0x68, 0);
    uint8_t hp = ind8(0x6A, 0x43);
    ram8_set(0x40, hp);
    ind8_set(0x6A, 0x43, 0xFF);
    ind8_set(0x6A, 0xBB, hp);
    obj_w(0xBC, 0);
    obj_w(0xDA, 0);
    g_cpu->a = 0; g_cpu->x = x; ea_ldy(0xDA);
    Ret_RTL();
}

/* C1:BE71 Enemy92AttackHit  During attack frames $3E-$54 (+$DA) look 3 cells ahead
 * (step +$BE) for P1: remember cell (+$DE) and tile (+$DC), tile $01 there, +$D0 bit 1. */
static void Enemy92AttackHit(void)
{
    Cpu *c = g_cpu;
    uint16_t d0 = obj_r(0xD0);
    ea_ldbit(d0, 0xD0, 2);
    if (d0 & 2) { Ret_RTL(); return; }
    uint16_t t = obj_r(0xDA);
    ea_ld(t, 0xDA);
    ea_cmp(t, 0x3E);
    if (t < 0x3E) { Ret_RTL(); return; }
    ea_cmp(t, 0x55);
    if (t >= 0x55) { Ret_RTL(); return; }
    uint16_t step = obj_r(0xBE), cell = obj_r(0xA8), n = 3;
    ram16_set(0x40, step);
    ram16_set(0x42, cell);
    ram16_set(0x44, n);
    c->a = 3; c->y = 0xA8; SetNZ16(3);
    uint16_t p1 = ram16(EB_PLAYER1_CELL);
    for (;;) {
        cell = adc16(ram16(0x42), ram16(0x40), 0);
        SetFlag(FV, fv);
        ram16_set(0x42, cell);
        c->a = cell;
        ea_cmp(cell, p1);
        if (cell == p1) {
            c->x = cell;
            obj_w(0xDE, cell);
            obj_w(0xDC, ram16(TileMap + cell));
            ram16_set(TileMap + cell, 1);
            uint16_t d2 = obj_r(0xD0) | 2;
            obj_w(0xD0, d2);
            c->a = d2; c->y = 0xD0; SetNZ16(d2);
            break;
        }
        n--;
        ram16_set(0x44, n);
        SetNZ16(n);
        if (n == 0) {
            obj_w(0xDE, 0);
            c->a = 0; c->y = 0xDE; SetNZ16(0);
            break;
        }
    }
    Ret_RTL();
}

/* C1:BEDF  While +$0C != $0FFF: AttackHit (carry set). At $0FFF: attack over, fields
 * reset, the tile under P1 restored from CellItems; carry clear. */
static void Enemy92Attack(void)
{
    Cpu *c = g_cpu;
    uint16_t v = obj_r(0x0C);
    ea_ld(v, 0x0C);
    ea_cmp(v, 0x0FFF);
    if (v != 0x0FFF) {
        CallLong(0xC1BE71);
        SetFlag(FC, 1);
        Ret_RTL();
        return;
    }
    obj_w(0xC0, 0); obj_w(0xD0, 0); obj_w(0xBC, 0);
    obj_w(0x4C, obj_r(0xA8));
    ind8_set(0x6A, 0x43, ind8(0x6A, 0xBB));
    obj_w(0x50, 0); obj_w(0x0C, 0); obj_w(0x68, 0); obj_w(0x6A, 8);
    uint16_t cell = obj_r(0xDE);
    c->a = cell; c->y = 0xDE; SetNZ16(cell);
    if (cell) {
        uint16_t dc = obj_r(0xDC), fd = ram16(EB_CELLITEMS + cell);
        c->x = cell; c->a = dc; c->y = 0xDC;
        SetNZ16(cmp16(dc, fd));
        if (dc != fd) { c->a = fd; SetNZ16(fd); }
        ram16_set(TileMap + cell, c->a);
    }
    SetFlag(FC, 0);
    Ret_RTL();
}

/* C1:BE1E  Carry set = the frame is taken by the lunge. +$C0 bit 12: nothing. Attack
 * running (+$D0 bit 0): +$DA++ and Enemy92Attack. Else wait +$BC up to $C0 frames, then at a
 * cell centre start the attack. */
static void Enemy92Pre(void)
{
    Cpu *c = g_cpu;
    uint16_t f = obj_r(0xC0);
    ea_ldbit(f, 0xC0, 0x1000);
    if (f & 0x1000) { SetFlag(FC, 0); Ret_RTL(); return; }
    f = obj_r(0xD0);
    ea_ldbit(f, 0xD0, 1);
    if (f & 1) {
        uint16_t d = obj_r(0xDA) + 1;
        obj_w(0xDA, d);
        c->a = d; c->y = 0xDA; SetNZ16(d);
        CallLong(0xC1BEDF);
        Ret_RTL();
        return;
    }
    uint16_t w = obj_r(0xBC);
    ea_ld(w, 0xBC);
    ea_cmp(w, 0xC0);
    if (w < 0xC0) { obj_w(0xBC, w + 1); c->a = w + 1; SetNZ16(w + 1); SetFlag(FC, 0); Ret_RTL(); return; }
    {
        uint16_t v46 = obj_r(0x46), xi = (uint16_t)(v46 << 1), tv = PeekLong16(0xC5D900 + xi);
        ram16_set(0x52, tv);
        c->a = tv; c->x = xi; c->y = 0x46; SetNZ16(tv); SetFlag(FC, (v46 >> 15) & 1);
    }
    CallLong(0xC19BFB);
    if (!GetFlag(FC)) { Ret_RTL(); return; }
    CallLong(0xC1BF59);
    {
        uint16_t d2 = obj_r(0xD0) | 1;
        obj_w(0xD0, d2);
        c->a = d2; c->y = 0xD0; SetNZ16(d2);
    }
    SetFlag(FC, 1);
    Ret_RTL();
}

/* C1:BDD9 Enemy92  lunge every $C0 f: 3 cells ahead, no wall check. */
static void Enemy92(void)
{
    Cpu *c = g_cpu;
    CallLong(0xC150A4);
    CallLong(0xC165D2);
    CallLong(0xC1BE1E);
    if (GetFlag(FC)) { Ret_RTL(); return; }
    uint16_t f = obj_r(0xC0);
    ea_ldbit(f, 0xC0, 0x1000);
    if (f & 0x1000) {
        SetFlag(FZ, !(f & 0x0800));
        if (!(f & 0x0800)) { Ret_RTL(); return; }
        f &= 0xC000;
        obj_w(0xC0, f);
        c->a = f; SetNZ16(f);
        CallLong(0xC163F6);
    }
    f = obj_r(0xC0);
    ea_ldbit(f, 0xC0, 0x8000);
    if (f & 0x8000) { CallLong(0xC16366); Ret_RTL(); return; }
    CallLong(0xC16571);
    CallLong(0xC16466);
    if (!GetFlag(FC)) CallLong(0xC163F6);
    Ret_RTL();
}

/* C1:B389 Enemy95EatBomb  The bomb in cell $40 (found through BombList) that is not
 * flagged ($5000) and has +4 >= 4 is removed unexploded: cell restored, C0:E303/E432. */
static void Enemy95EatBomb(void)
{
    Cpu *c = g_cpu;
    ram8_set(0x84, 0x7F);
    ram16_set(0x42, 0);
    c->x = 0; SetNZ16(0);
    for (;;) {
        uint16_t x = ram16(0x42);
        uint16_t b = ram16(EB_BOMBLIST + x);
        c->x = x; SetNZ16(x);
        c->a = b; SetNZ16(cmp16(b, 0xFFFF)); SetFlag(FC, fc);
        if (b == 0xFFFF) break;
        ram16_set(0x82, b);
        c->y = 0x0A;
        uint16_t cv = ind16(0x82, 0x0A);
        c->a = cv; SetNZ16(cmp16(cv, ram16(0x40))); SetFlag(FC, fc);
        if (cv == ram16(0x40)) {
            uint16_t f = ind16(0x82, 0) & 0x5000;
            c->a = f; SetNZ16(f);
            if (f) break;
            uint16_t b4 = ind8(0x82, 4);
            c->a = b4; c->y = 4; SetNZ16(cmp16(b4, 4)); SetFlag(FC, fc);
            if (b4 < 4) break;
            ram16_set(0x42, ind16(0x82, 0x0A));
            ram16_set(0x44, ind16(0x82, 2));
            c->a = ind16(0x82, 2); c->y = 2; SetNZ16(c->a);
            CallLong(0xC0DDF7);
            CallLong(0xC0E303);
            ram8_set(0x70, 0x00); ram8_set(0x71, 0x80); ram8_set(0x72, 0x7E);
            c->a = (uint16_t)((c->a & 0xFF00) | 0x7E);
            CallLong(0xC0E432);
            ind16_set(0x82, 0, 0);
            c->a = 0; SetNZ16(0);
            break;
        }
        ram16_set(0x42, x + 2);
        SetNZ16(x + 2);
    }
    Ret_RTL();
}

/* C1:B3F7 Enemy95SeekBomb  On a bomb tile: eat it; else near a cell centre (box $52 from
 * C5:D900 by +$46) run the five direction/seek helpers. */
static void Enemy95SeekBomb(void)
{
    Cpu *c = g_cpu;
    uint16_t f = obj_r(0xC0);
    ea_ldbit(f, 0xC0, 0x1000);
    if (f & 0x1000) { Ret_RTL(); return; }
    uint16_t cell = obj_r(0xA8);
    ram16_set(0x40, cell);
    uint16_t tile = ram16(TileMap + cell);
    c->x = cell; c->a = tile; c->y = 0xA8;
    SetNZ16(cmp16(tile, 0x43)); SetFlag(FC, fc);
    if (tile == 0x43) { CallLong(0xC1B389); Ret_RTL(); return; }
    {
        uint16_t v46 = obj_r(0x46), xi = (uint16_t)(v46 << 1), tv = PeekLong16(0xC5D900 + xi);
        ram16_set(0x52, tv);
        c->a = tv; c->x = xi; c->y = 0x46; SetNZ16(tv); SetFlag(FC, (v46 >> 15) & 1);
    }
    CallLong(0xC19BFB);
    if (!GetFlag(FC)) { Ret_RTL(); return; }
    CallLong(0xC1B792);
    CallLong(0xC1B695);
    CallLong(0xC1B6E6);
    CallLong(0xC1B737);
    CallLong(0xC1B440);
    Ret_RTL();
}

/* C1:B347 Enemy95  bomb eater: flame check, common tick, seek bomb, then the walker tail. */
static void Enemy95(void)
{
    Cpu *c = g_cpu;
    CallLong(0xC150A4);
    CallLong(0xC165D2);
    CallLong(0xC1B3F7);
    uint16_t f = obj_r(0xC0);
    ea_ldbit(f, 0xC0, 0x1000);
    if (f & 0x1000) {
        SetFlag(FZ, !(f & 0x0800));
        if (!(f & 0x0800)) { Ret_RTL(); return; }
        f &= 0xC000;
        obj_w(0xC0, f);
        c->a = f; SetNZ16(f);
        CallLong(0xC163F6);
    }
    f = obj_r(0xC0);
    ea_ldbit(f, 0xC0, 0x8000);
    if (f & 0x8000) { CallLong(0xC1B61D); Ret_RTL(); return; }
    CallLong(0xC16571);
    CallLong(0xC16466);
    if (!GetFlag(FC)) CallLong(0xC163F6);
    Ret_RTL();
}

/* C1:BAF2 Enemy91AttackHit  P1 in a neighbour cell of the enemy: remember cell (+$EE) and
 * its tile (+$EC), put tile $01 there, +$BE bit 1. */
static void Enemy91AttackHit(void)
{
    Cpu *c = g_cpu;
    uint16_t be = obj_r(0xBE);
    ea_ldbit(be, 0xBE, 2);
    if (be & 2) { Ret_RTL(); return; }
    uint16_t base = obj_r(0xA8);
    ram16_set(0x40, base);
    c->a = base; c->y = 0xA8; SetNZ16(base);
    static const uint16_t d[4] = { 0x0002, 0xFFFE, 0x0080, 0xFF80 };
    uint16_t p1 = ram16(EB_PLAYER1_CELL);
    for (int i = 0; i < 4; i++) {
        uint16_t sum = adc16(base, d[i], 0);
        SetFlag(FV, fv);
        c->a = sum; c->x = sum;
        ea_cmp(sum, p1);
        if (sum == p1) {
            obj_w(0xEE, sum);
            obj_w(0xEC, ram16(TileMap + sum));
            ram16_set(TileMap + sum, 1);
            uint16_t nb = obj_r(0xBE) | 2;
            obj_w(0xBE, nb);
            c->a = nb; c->y = 0xBE; SetNZ16(nb);
            break;
        }
    }
    Ret_RTL();
}

/* C1:BB5E  While +$0C != $0FFF: AttackHit, carry set. At $0FFF the attack ends: fields
 * reset, the tile under P1 restored; carry clear. */
static void Enemy91Attack(void)
{
    Cpu *c = g_cpu;
    uint16_t v = obj_r(0x0C);
    ea_ld(v, 0x0C);
    ea_cmp(v, 0x0FFF);
    if (v != 0x0FFF) {
        CallLong(0xC1BAF2);
        SetFlag(FC, 1);
        Ret_RTL();
        return;
    }
    obj_w(0xBE, 0); obj_w(0xD0, 0); obj_w(0xC0, 0); obj_w(0x68, 0); obj_w(0xDA, 0);
    obj_w(0x4C, obj_r(0xA8));
    ind8_set(0x6A, 0x43, ind8(0x6A, 0xBB));
    uint16_t cell = obj_r(0xEE);
    ea_ld(cell, 0xEE);
    if (cell) {
        uint16_t t = obj_r(0xEC);
        ea_ld(t, 0xEC);
        ea_cmp(t, 1);
        int doit = 1;
        if (t == 1) doit = 0;
        else {
            ea_cmp(t, 0x43);
            if (t == 0x43) {
                CallLong(0xC1BBD9);
                if (!GetFlag(FC)) doit = 0;
            }
        }
        if (doit) {
            uint16_t fd = ram16(EB_CELLITEMS + cell);
            c->x = cell; c->a = t; c->y = 0xEC;
            SetNZ16(cmp16(t, fd));
            if (t != fd) { c->a = fd; SetNZ16(fd); }
            ram16_set(TileMap + cell, c->a);
        }
    }
    SetFlag(FC, 0);
    Ret_RTL();
}

/* C1:BAD2  Carry set = this frame is taken by an attack (+$BE bit 0 -> Enemy91Attack). */
static void Enemy91Pre(void)
{
    uint16_t f = obj_r(0xC0);
    ea_ldbit(f, 0xC0, 0x1000);
    if (f & 0x1000) { SetFlag(FC, 0); Ret_RTL(); return; }
    f = obj_r(0xBE);
    ea_ldbit(f, 0xBE, 1);
    if (f & 1) { CallLong(0xC1BB5E); Ret_RTL(); return; }
    CallLong(0xC1BC12);
    Ret_RTL();
}

/* C1:BC12 Enemy91TryAttack  P1 alive, near a cell centre: look 4 cells right/left/down/up. */
static void Enemy91TryAttack(void)
{
    Cpu *c = g_cpu;
    uint16_t pf = ram16(0x7E8000);
    c->a = pf; SetNZ16(pf); SetFlag(FZ, !(pf & 0x0800));
    if (pf & 0x0800) { SetFlag(FC, 0); Ret_RTL(); return; }
    {
        uint16_t v46 = obj_r(0x46), xi = (uint16_t)(v46 << 1), tv = PeekLong16(0xC5D900 + xi);
        ram16_set(0x52, tv);
        c->a = tv; c->x = xi; c->y = 0x46; SetNZ16(tv); SetFlag(FC, (v46 >> 15) & 1);
    }
    CallLong(0xC19BFB);
    if (!GetFlag(FC)) { Ret_RTL(); return; }
    ram16_set(0x5C, obj_r(0xA8));
    c->a = obj_r(0xA8); c->y = 0xA8; SetNZ16(c->a);
    CallLong(0xC1BCC1); if (GetFlag(FC)) { Ret_RTL(); return; }
    CallLong(0xC1BCF8); if (GetFlag(FC)) { Ret_RTL(); return; }
    CallLong(0xC1BC4E); if (GetFlag(FC)) { Ret_RTL(); return; }
    CallLong(0xC1BC85);
    Ret_RTL();
}

/* C1:BA6B Enemy91  x-ray chaser. */
static void Enemy91(void)
{
    Cpu *c = g_cpu;
    CallLong(0xC150A4);
    CallLong(0xC165D2);
    CallLong(0xC1BAD2);
    if (GetFlag(FC)) { Ret_RTL(); return; }
    uint16_t f = obj_r(0xC0);
    ea_ldbit(f, 0xC0, 0x1000);
    if (f & 0x1000) {
        SetFlag(FZ, !(f & 0x0800));
        if (!(f & 0x0800)) { Ret_RTL(); return; }
        f &= 0xC000;
        obj_w(0xC0, f);
        c->a = f; SetNZ16(f);
        CallLong(0xC163F6);
    }
    f = obj_r(0xD0);
    ea_ldbit(f, 0xD0, 0x80);
    if (!(f & 0x80)) {
        CallLong(0xC18AEB);
        if (GetFlag(FC)) {
            f |= 0x80;
            obj_w(0xD0, f);
            c->a = f; c->y = 0xD0; SetNZ16(f);
        }
        f = obj_r(0xC0);
        ea_ldbit(f, 0xC0, 0x8000);
        if (f & 0x8000) { CallLong(0xC16366); Ret_RTL(); return; }
        CallLong(0xC16571);
        CallLong(0xC16466);
        if (!GetFlag(FC)) CallLong(0xC163F6);
        Ret_RTL();
        return;
    }
    CallLong(0xC1BD92);
    JumpLong(0xC18843);
}

/* --- boss code (bank CC): X = the boss object in low WRAM ($001000...), D = 0 --- */
#define BX16(x, off) ram16((uint16_t)((x) + (off)))
#define BX16_SET(x, off, v) ram16_set((uint16_t)((x) + (off)), (v))



/* Box test: the box [$6D] (x0, x1, y0, y1 relative to the boss at X) against the point
 * (px, py) (+$1000 bias); carry set = inside. $46 = last compare value. */
static void BossBoxTest(uint16_t x, uint16_t px, uint16_t py, int hits)
{
    Cpu *c = g_cpu;
    uint32_t box = ram16(0x6D) | (uint32_t)ram8(0x6F) << 16;
    load_cv();
    if (hits) c->y = 0x10;
    uint16_t lim = adc16(px, 0x1000, 0);
    ram16_set(0x46, lim);
    uint16_t v = adc16(BX16(x, 0x11), PeekLong16(box), 0);
    SetFlag(FV, fv);
    c->a = v; SetNZ16(cmp16(v, lim)); SetFlag(FC, fc);
    if (v >= lim) goto no;
    c->y = 2;
    v = adc16(BX16(x, 0x11), PeekLong16(box + 2), 0);
    SetFlag(FV, fv);
    v--;
    c->a = v; SetNZ16(cmp16(v, lim)); SetFlag(FC, fc);
    if (v < lim) goto no;
    if (hits) c->y = 0x18;
    lim = adc16(py, 0x1000, 0);
    SetFlag(FV, fv);
    ram16_set(0x46, lim);
    c->y = 4;
    v = adc16(BX16(x, 0x14), PeekLong16(box + 4), 0);
    SetFlag(FV, fv);
    c->a = v; SetNZ16(cmp16(v, lim)); SetFlag(FC, fc);
    if (v >= lim) goto no;
    c->y = 6;
    v = adc16(BX16(x, 0x14), PeekLong16(box + 6), 0);
    SetFlag(FV, fv);
    v--;
    c->a = v; SetNZ16(cmp16(v, lim)); SetFlag(FC, fc);
    if (v < lim) goto no;
    SetFlag(FC, 1);
    return;
no:
    SetFlag(FC, 0);
}

/* CC:A573 BoxHasP1  Box [$6D] against P1's position ($7E8010 / $7E8018); carry = inside. */
static void BoxHasP1(void)
{
    SetM8(0);
    BossBoxTest(g_cpu->x, ram16(0x7E8010), ram16(0x7E8018), 0);
    Ret_RTL();
}

/* CC:9775  Same against the object at [$70] (+$10 / +$18). */
static void BossBoxHitsObj(void)
{
    SetM8(0);
    BossBoxTest(g_cpu->x, ind16(0x70, 0x10), ind16(0x70, 0x18), 1);
    Ret_RTL();
}

/* CC:9F42  Copies the controller's position ($1011/$1014) to the object. */
static void BossFollowCtl(void)
{
    SetM8(0);
    uint16_t x = g_cpu->x;
    BX16_SET(x, 0x11, ram16(0x1011));
    BX16_SET(x, 0x14, ram16(0x1014));
    g_cpu->a = ram16(0x1014);
    SetNZ16(g_cpu->a);
    Ret_RTL();
}

/* C1:BFFD  Shot B2 vs the other objects ($7E2620 list): one in the same cell that is a
 * hostile (+$7E type) or a flame-affected one removes the shot ([$6A] = 0) and/or hurts it
 * (C1:1E54). Carry set = a blocking object (+$C0 bit 12) ends the search. */
static void EnemyShotHit(void)
{
    Cpu *c = g_cpu;
    ram8_set(0x84, 0x7E);
    ram16_set(0x5C, 0x0A);
    c->a = 0x0A; c->x = 0x0A; SetNZ16(0x0A);
    uint16_t self = ram16(0x6A);
    for (;;) {
        uint16_t i = ram16(0x5C);
        uint16_t o = ram16(0x7E2620 + i);
        c->x = i; SetNZ16(i);
        c->a = o; SetNZ16(cmp16(o, 0xFFFF)); SetFlag(FC, fc);
        if (o == 0xFFFF) { SetFlag(FC, 1); Ret_RTL(); return; }
        SetNZ16(cmp16(o, self)); SetFlag(FC, fc);
        if (o != self) {
            ram16_set(0x82, o);
            uint16_t ca = ind16(0x82, 0xA8), cb = obj_r(0xA8);
            c->a = ca; c->y = 0xA8;
            SetNZ16(cmp16(ca, cb)); SetFlag(FC, fc);
            if (ca == cb) {
                uint16_t v4 = ind16(0x82, 4);
                c->a = v4; c->y = 4; SetNZ16(v4); SetFlag(FZ, !(v4 & 0x2000));
                if (!(v4 & 0x2000)) {
                    uint16_t t = ind16(0x82, 0x7E);
                    c->a = t & 0x0F00; c->y = 0x7E; SetNZ16(t & 0x0F00);
                    if (t & 0x0F00) { obj_w(0, 0); c->a = 0; SetNZ16(0); Ret_RTL(); return; }
                    c->a = t; SetNZ16(t); SetFlag(FZ, !(t & 0x40));
                    if (!(t & 0x40)) {
                        int clear_self = 1;
                        SetNZ16(cmp16(t, 0x90)); SetFlag(FC, fc);
                        int is90 = (t == 0x90);
                        if (!is90) { SetNZ16(cmp16(t, 0x98)); SetFlag(FC, fc); is90 = (t == 0x98); }
                        if (is90) {
                            uint16_t be = ind16(0x82, 0xBE);
                            c->a = be; c->y = 0xBE; SetNZ16(be); SetFlag(FZ, !(be & 0x4000));
                            clear_self = !(be & 0x4000);
                        }
                        if (clear_self) { obj_w(0, 0); c->a = 0; SetNZ16(0); }
                        uint16_t f = ind16(0x82, 0xC0);
                        c->a = f; c->y = 0xC0; SetNZ16(f); SetFlag(FZ, !(f & 0x1000));
                        if (f & 0x1000) { SetFlag(FC, 1); Ret_RTL(); return; }
                        uint16_t k = ind16(0x82, 0x7E) & 0x3F;
                        c->a = k; c->y = 0x7E; SetNZ16(k);
                        SetNZ16(cmp16(k, 0x1A)); SetFlag(FC, fc);
                        int hit = 0;
                        if (k < 0x1A) hit = 1;
                        else {
                            SetNZ16(cmp16(k, 0x24)); SetFlag(FC, fc);
                            if (k >= 0x24) {
                                SetNZ16(cmp16(k, 0x29)); SetFlag(FC, fc);
                                if (k < 0x29) hit = 1;
                            }
                        }
                        if (hit) { CallLong(0xC11E54); Ret_RTL(); return; }
                    }
                }
            }
        }
        {
            uint16_t nv = (uint16_t)(i + 2);
            ram16_set(0x5C, nv);
            SetNZ16(nv);
        }
    }
}

/* C1:BFDE  The shot's tile test: a solid ($80) or bomb ($43) tile removes it, else EnemyShotHit. */
static void EnemyShotTile(void)
{
    Cpu *c = g_cpu;
    uint16_t cell = obj_r(0xA8);
    uint16_t tile = ram16(TileMap + cell);
    c->x = cell; c->a = tile; c->y = 0xA8; SetNZ16(tile);
    SetFlag(FZ, !(tile & 0x80));
    if (!(tile & 0x80)) {
        SetNZ16(cmp16(tile, 0x43));
        SetFlag(FC, fc);
        if (tile != 0x43) { CallLong(0xC1BFFD); Ret_RTL(); return; }
    }
    c->a = 0; SetNZ16(0);
    obj_w(0, 0);
    Ret_RTL();
}

/* C1:BFD5 EnemyShotB2  A shooter's shot: common tick, then the tile test. */
static void EnemyShotB2(void)
{
    CallLong(0xC165D2);
    CallLong(0xC1BFDE);
    Ret_RTL();
}

/* C1:C186 Enemy90TryShoot  P1 alive: +$DE counts up to $40 (reload), then at a cell centre
 * look along the four directions for P1 (C1:C397/C3CE/C405/C43C start the shot); carry set = shooting. */
static void Enemy90TryShoot(void)
{
    Cpu *c = g_cpu;
    uint16_t pf = ram16(0x7E8000);
    c->a = pf; SetNZ16(pf); SetFlag(FZ, !(pf & 0x0800));
    if (pf & 0x0800) { SetFlag(FC, 0); Ret_RTL(); return; }
    uint16_t n = obj_r(0xDE);
    c->a = n; c->y = 0xDE; SetNZ16(cmp16(n, 0x40)); SetFlag(FC, fc);
    if (n < 0x40) { obj_w(0xDE, n + 1); c->a = n + 1; SetNZ16(n + 1); SetFlag(FC, 0); Ret_RTL(); return; }
    {
        uint16_t v46 = obj_r(0x46), xi = (uint16_t)(v46 << 1), tv = PeekLong16(0xC5D900 + xi);
        ram16_set(0x52, tv);
        c->a = tv; c->x = xi; c->y = 0x46; SetNZ16(tv); SetFlag(FC, (v46 >> 15) & 1);
    }
    CallLong(0xC19BFB);
    if (!GetFlag(FC)) { Ret_RTL(); return; }
    ram16_set(0x5C, obj_r(0xA8));
    c->a = obj_r(0xA8); c->y = 0xA8; SetNZ16(c->a);
    CallLong(0xC1C397); if (GetFlag(FC)) { Ret_RTL(); return; }
    CallLong(0xC1C3CE); if (GetFlag(FC)) { Ret_RTL(); return; }
    CallLong(0xC1C405); if (GetFlag(FC)) { Ret_RTL(); return; }
    CallLong(0xC1C43C);
    Ret_RTL();
}

/* C1:C1D1 Enemy90SpawnShot  X = direction mask ($4C): a free object becomes an $B2 shot at
 * the shooter's position, copying its tile/palette fields. Carry set = no free slot. */
static void Enemy90SpawnShot(void)
{
    Cpu *c = g_cpu;
    ram16_set(0x4C, c->x);
    CallLong(0xC12EC4);
    if (GetFlag(FC)) { Ret_RTL(); return; }
    CallLong(0xC17000);
    ind16_set(0x85, 0, 0x9000);
    ind16_set(0x85, 4, 0x0C00);
    ind16_set(0x85, 0x10, obj_r(0x10));
    ind16_set(0x85, 0x18, obj_r(0x18));
    CallLong(0xC1C2FE);
    uint16_t v = obj_r(0x2A);
    ind16_set(0x85, 0x2A, v);
    ind16_set(0x85, 6, v);
    ind16_set(0x85, 0x7E, 0xB2);
    ind16_set(0x85, 0x88, obj_r(0x88));
    ind16_set(0x85, 0x50, 0); ind16_set(0x85, 0x0C, 0); ind16_set(0x85, 0x0E, 0);
    ind16_set(0x85, 0x52, 0); ind16_set(0x85, 0x68, 0);
    ind16_set(0x85, 8, 1);
    ind16_set(0x85, 0x6A, 0x10);
    for (int i = 0; i < 3; i++) ind8_set(0x85, 0x90 + i, ind8(0x6A, 0x90 + i));
    for (int i = 0; i < 8; i++) ind16_set(0x85, 0xC0 + 2 * i, 0);
    c->x = 0; c->y = 0xD0; c->a = 0; SetNZ16(0);
    Ret_RTL();
}

/* C1:C13F  Shooter step: while not shooting (+$D0 bit 0) Enemy90TryShoot; carry set = busy.
 * The shot over (+$0C == $0FFF): +$C0 = +$D0 = +$DE = 0, +$4C = +$A8, hp byte +$43 = 1. */
static void Enemy90Shoot(void)
{
    Cpu *c = g_cpu;
    uint16_t d = obj_r(0xD0);
    ea_ldbit(d, 0xD0, 1);
    if (!(d & 1)) {
        CallLong(0xC1C186);
        if (!GetFlag(FC)) { Ret_RTL(); return; }
    }
    uint16_t v = obj_r(0x0C);
    c->a = v; c->y = 0x0C;
    SetNZ16(cmp16(v, 0x0FFF));
    if (v == 0x0FFF) {
        uint16_t cell = obj_r(0xA8);
        obj_w(0xC0, 0); obj_w(0xD0, 0); obj_w(0xDE, 0);
        obj_w(0x4C, cell);
        ind8_set(0x6A, 0x43, 1);
        c->a = (uint16_t)((cell & 0xFF00) | 1); c->y = 0x43; SetNZ8(1);
    }
    SetFlag(FC, 1);
    Ret_RTL();
}

/* C1:C091 Enemy90  shooter ($B2 shots); after a blast hit becomes a mount. */
static void Enemy90(void)
{
    Cpu *c = g_cpu;
    uint16_t v = obj_r(0xBE);
    {
        uint16_t d = obj_r(0xD0) & 0x0F;
        c->a = d; c->y = 0xD0; SetNZ16(d);
        if (d) goto walker;
    }
    v = obj_r(0xBE);
    ea_ld(v, 0xBE);
    if (v & 0x8000) {
        CallLong(0xC165D2);
        CallLong(0xC1C6EE);
        v = obj_r(0xBE);
        ea_ldbit(v, 0xBE, 0x4000);
        if (!(v & 0x4000)) CallLong(0xC150A4);
        Ret_RTL();
        return;
    }
    SetFlag(FZ, !(v & 1));
    if (v & 1) {
        uint16_t t = obj_r(0x0C);
        ea_ld(t, 0x0C);
        ea_cmp(t, 0x0FFF);
        if (t == 0x0FFF) {
            CallLong(0xC1C6CE);
            CallLong(0xC1C790);
            CallLong(0xC1C87A);
        }
    } else {
        uint16_t b4 = ind8(0x6A, 0xB4);
        c->a = b4; c->y = 0xB4;
        ea_cmp(b4, 1);
        if (b4 != 1) goto walker;
        uint16_t nb = obj_r(0xBE) | 1;
        obj_w(0xBE, nb);
        c->a = nb; c->y = 0xBE; SetNZ16(nb);
        CallLong(0xC1C8E0);
        uint16_t v4 = obj_r(0x04) | 0x20;
        obj_w(0x04, v4);
        ind8_set(0x6A, 0xB9, 0xFF);
        c->a = (uint16_t)((v4 & 0xFF00) | 0xFF); c->y = 0xB9; SetNZ8(0xFF);
    }
    CallLong(0xC15643);
    CallLong(0xC0A570);
    Ret_RTL();
    return;
walker:
    CallLong(0xC165D2);
    CallLong(0xC1C13F);
    if (GetFlag(FC)) { Ret_RTL(); return; }
    {
        uint16_t f = obj_r(0xC0);
        ea_ldbit(f, 0xC0, 0x8000);
        if (f & 0x8000) { CallLong(0xC16366); Ret_RTL(); return; }
    }
    CallLong(0xC16571);
    CallLong(0xC16466);
    if (!GetFlag(FC)) CallLong(0xC163F6);
    Ret_RTL();
}

/* C1:CD39 Enemy8ETryStep  The cell one step on (+$A8 + +$4A, kept in $46) becomes the target
 * (+$4C) unless it is $C6/$C5/$43/$01 or holds an enemy. Carry set = blocked. */
static void Enemy8ETryStep(void)
{
    Cpu *c = g_cpu;
    uint16_t cell = adc16(obj_r(0xA8), obj_r(0x4A), 0);
    SetFlag(FV, fv);
    ram16_set(0x46, cell);
    uint16_t tile = ram16(TileMap + cell);
    c->x = cell; c->a = tile; c->y = 0x4A;
    if (tile == 0xC6 || tile == 0xC5 || tile == 0x43 || tile == 0x01) {
        SetNZ16(0); SetFlag(FC, 1); Ret_RTL(); return;
    }
    SetNZ16(cmp16(tile, 1)); SetFlag(FC, fc);
    CallLong(0xC16554);
    if (GetFlag(FC)) { Ret_RTL(); return; }
    obj_w(0x4C, ram16(0x46));
    c->a = ram16(0x46); c->y = 0x4C; SetNZ16(c->a);
    SetFlag(FC, 0);
    Ret_RTL();
}

/* C1:CC2D Enemy8EMoveStep  A move step of the soft-block passer: snap, then keep going until
 * the target (+$4C) is reached or blocked ($43/$C6/$C5); at the target near a cell centre try the next
 * step; stopping: +$4E = $20, +$C0 keeps bits 8-14. */
static void Enemy8EMoveStep(void)
{
    Cpu *c = g_cpu;
    CallLong(0xC177AD);
    uint16_t target = obj_r(0x4C);
    uint16_t tile = ram16(TileMap + target);
    c->x = target; c->a = tile; c->y = 0x4C;
    if (!(tile == 0x43 || tile == 0xC6 || tile == 0xC5)) {
        uint16_t here = obj_r(0xA8);
        c->a = here; c->y = 0x4C;
        SetNZ16(cmp16(here, target));
        SetFlag(FC, fc);
        if (here != target) { Ret_RTL(); return; }
        {
            uint16_t v46 = obj_r(0x46), xi = (uint16_t)(v46 << 1), tv = PeekLong16(0xC5D900 + xi);
            ram16_set(0x52, tv);
            c->a = tv; c->x = xi; c->y = 0x46; SetNZ16(tv); SetFlag(FC, (v46 >> 15) & 1);
        }
        CallLong(0xC19BFB);
        if (!GetFlag(FC)) { Ret_RTL(); return; }
        CallLong(0xC1CD39);
        if (!GetFlag(FC)) { Ret_RTL(); return; }
    }
    obj_w(0x4E, 0x20);
    c->a = 0x20; c->y = 0x4E; SetNZ16(0x20);
    CallLong(0xC18074);
    {
        uint16_t f = obj_r(0xC0) & 0x7F00;
        obj_w(0xC0, f);
        c->a = f; c->y = 0xC0; SetNZ16(f);
    }
    Ret_RTL();
}

/* C1:CC87 Enemy8EPickDir  Direction choice: when P1 is seen along a row/column ($5D96 = 8,
 * $5D98 = 0 for the scan) head for him ($50 bits), else count +$4E down (carry set =
 * still waiting) then a random one. The direction needs a free next cell: carry set = none;
 * on success +$4C/+$4A/+$6A/+$6C are set and C1:64FE notes the cells; carry clear. */
static void Enemy8EPickDir(void)
{
    Cpu *c = g_cpu;
    uint16_t a;
    ram16_set(0x7E5D96, 8);
    ram16_set(0x7E5D98, 0);
    c->a = 0; SetNZ16(0);
    CallLong(0xC18AF9);
    if (GetFlag(FC)) {
        uint16_t f = ram16(0x50);
        uint16_t x = (f & 8) ? 0 : (f & 4) ? 1 : (f & 2) ? 2 : 3;
        a = x;
    } else {
        uint16_t v = obj_r(0x4E);
        ea_ld(v, 0x4E);
        if (v != 0) {
            v--;
            c->a = v; SetNZ16(v);
            if (v != 0) { obj_w(0x4E, v); SetFlag(FC, 1); Ret_RTL(); return; }
        }
        CallLong(0xC164D6);
        a = ram16(0x400);
    }
    uint16_t x = (a & 3) << 2;
    ram16_set(0x5E, x);
    uint16_t y = PeekLong16(0xC5D910 + x);
    uint16_t t = obj_r(y);
    c->x = x; c->y = y; c->a = t; SetNZ16(t);
    if (t == 0xC6 || t == 0xC5 || t == 0x43 || t == 0x01) { SetNZ16(0); SetFlag(FC, 1); Ret_RTL(); return; }
    x += 2;
    y = PeekLong16(0xC5D910 + x);
    ram16_set(0x46, obj_r(y));
    c->x = x; c->y = y; c->a = obj_r(y); SetNZ16(c->a);
    CallLong(0xC16554);
    if (GetFlag(FC)) { Ret_RTL(); return; }
    obj_w(0x50, 0);
    obj_w(0x4C, ram16(0x46));
    x = ram16(0x5E);
    obj_w(0x6A, PeekLong16(0xC5D920 + x));
    obj_w(0x4A, PeekLong16(0xC5D930 + x));
    x += 2;
    obj_w(0x6C, PeekLong16(0xC5D920 + x));
    c->a = PeekLong16(0xC5D920 + x); c->x = x; c->y = 0x6C; SetNZ16(c->a);
    CallLong(0xC164FE);
    SetFlag(FC, 0);
    Ret_RTL();
}

/* C1:CBE7 Enemy8E  passes soft blocks; only $C5/$C6/$43/$01 block. */
static void Enemy8E(void)
{
    Cpu *c = g_cpu;
    CallLong(0xC150A4);
    CallLong(0xC165D2);
    uint16_t f = obj_r(0xC0);
    ea_ldbit(f, 0xC0, 0x1000);
    if (f & 0x1000) {
        SetFlag(FZ, !(f & 0x0800));
        if (!(f & 0x0800)) { Ret_RTL(); return; }
        f &= 0xC000;
        obj_w(0xC0, f);
        c->a = f; SetNZ16(f);
        CallLong(0xC163F6);
    }
    f = obj_r(0xC0);
    ea_ldbit(f, 0xC0, 0x8000);
    if (f & 0x8000) { CallLong(0xC1CC2D); Ret_RTL(); return; }
    CallLong(0xC16571);
    CallLong(0xC1CC87);
    if (GetFlag(FC)) { Ret_RTL(); return; }
    CallLong(0xC163F6);
    obj_w(0xBE, 0);
    c->a = 0; c->y = 0xBE; SetNZ16(0);
    Ret_RTL();
}

/* C1:C5D2  Carry set when cell $46 is the cell ($7E26A0 / $7E2720 lists) of an object in the
 * $7E2620 list (from the third entry). */
static void Enemy98CellTaken(void)
{
    Cpu *c = g_cpu;
    uint16_t x = 8;
    c->x = x; SetNZ16(x);
    for (;;) {
        uint16_t o = ram16(0x7E2620 + x);
        c->x = x; c->a = o; SetNZ16(0);
        if (o == 0xFFFF) { SetFlag(FC, 0); Ret_RTL(); return; }
        uint16_t v1 = ram16(0x7E26A0 + x);
        c->a = v1; SetNZ16(cmp16(v1, ram16(0x46))); SetFlag(FC, fc);
        if (v1 == ram16(0x46)) { SetFlag(FC, 1); Ret_RTL(); return; }
        uint16_t v2 = ram16(0x7E2720 + x);
        c->a = v2; SetNZ16(cmp16(v2, ram16(0x46))); SetFlag(FC, fc);
        if (v2 == ram16(0x46)) { SetFlag(FC, 1); Ret_RTL(); return; }
        x += 2;
        SetNZ16(x);
    }
}

/* C1:C59E Enemy98PickCell  Starting at a random even index ($0400 & $FE) of the cell list at
 * $7FE100 find a free cell (bits 6-7 of its $7FE000 flags clear, nobody on it): +$A8 = that cell. */
static void Enemy98PickCell(void)
{
    Cpu *c = g_cpu;
    uint16_t i = ram16(0x400) & 0xFE;
    ram16_set(0x40, i);
    c->a = i; SetNZ16(i);
    for (;;) {
        c->x = i; SetNZ16(i);
        uint16_t cell = ram16(0x7FE100 + i);
        ram16_set(0x46, cell);
        uint16_t fl = ram16(0x7FE000 + cell);
        c->x = cell; c->a = fl; SetNZ16(fl); SetFlag(FZ, !(fl & 0xC0));
        if (!(fl & 0xC0)) {
            CallLong(0xC1C5D2);
            if (!GetFlag(FC)) {
                obj_w(0xA8, ram16(0x46));
                c->a = ram16(0x46); c->y = 0xA8; SetNZ16(0xA8);
                Ret_RTL(); return;
            }
        }
        i = (i + 2) & 0xFE;
        ram16_set(0x40, i);
        c->a = i; SetNZ16(i);
    }
}

/* C1:C523 Enemy98Pre  Carry set = the frame is taken by the hide/reappear cycle: when not
 * busy (+$BE bit 15/0 clear) +$BC counts to $1C0; then: both +$D0 bits 0,1 set -> C56F step
 * (+$BA counts to $C0, then pick a cell / finish), else start hiding. */
static void Enemy98Pre(void)
{
    Cpu *c = g_cpu;
    uint16_t be = obj_r(0xBE);
    ea_ld(be, 0xBE);
    if (be & 0x8000) { SetFlag(FC, 0); Ret_RTL(); return; }
    SetFlag(FZ, !(be & 1));
    if (be & 1) { SetFlag(FC, 0); Ret_RTL(); return; }
    uint16_t n = obj_r(0xBC) + 1;
    obj_w(0xBC, n);
    c->a = n; c->y = 0xBC;
    ea_cmp(n, 0x1C0);
    if (n < 0x1C0) { SetFlag(FC, 0); Ret_RTL(); return; }
    uint16_t d0 = obj_r(0xD0);
    c->a = d0 & 3; c->y = 0xD0;
    ea_cmp(d0 & 3, 3);
    uint16_t x;
    if ((d0 & 3) == 3) {
        uint16_t m = obj_r(0xBA) + 1;
        obj_w(0xBA, m);
        c->a = m; c->y = 0xBA;
        ea_cmp(m, 0xC0);
        if (m >= 0xC0) {
            x = obj_r(0xD0);
            ea_ldbit(x, 0xD0, 4);
            if (!(x & 4)) {
                CallLong(0xC1C59E);
                CallLong(0xC1C633);
            }
            x = obj_r(0xD0);
            ea_ldbit(x, 0xD0, 8);
            if (!(x & 8)) CallLong(0xC1C5F6);
        }
        SetFlag(FC, 1);
        Ret_RTL();
        return;
    }
    x = obj_r(0xD0);
    ea_ldbit(x, 0xD0, 1);
    if (!(x & 1)) CallLong(0xC1C68C);
    x = obj_r(0xD0);
    ea_ldbit(x, 0xD0, 2);
    if (!(x & 2)) CallLong(0xC1C66C);
    SetFlag(FC, 1);
    Ret_RTL();
}

/* C1:C473 Enemy98  teleporter: hides every $1C0 f, reappears $C0 f later. Same frame as
 * Enemy90 (C1:C13F -> C1:C523; C1:C91D instead of C1:C87A). */
static void Enemy98(void)
{
    Cpu *c = g_cpu;
    uint16_t v = obj_r(0xBE);
    ea_ld(v, 0xBE);
    if (v & 0x8000) {
        CallLong(0xC165D2);
        CallLong(0xC1C6EE);
        v = obj_r(0xBE);
        ea_ldbit(v, 0xBE, 0x4000);
        if (!(v & 0x4000)) CallLong(0xC150A4);
        Ret_RTL();
        return;
    }
    {
        uint16_t d = obj_r(0xD0) & 0x0F;
        c->a = d; c->y = 0xD0; SetNZ16(d);
        if (d) goto walker;
    }
    v = obj_r(0xBE);
    ea_ldbit(v, 0xBE, 1);
    if (v & 1) {
        uint16_t t = obj_r(0x0C);
        ea_ld(t, 0x0C);
        ea_cmp(t, 0x0FFF);
        if (t == 0x0FFF) {
            CallLong(0xC1C6CE);
            CallLong(0xC1C790);
            CallLong(0xC1C91D);
        }
    } else {
        uint16_t b4 = ind8(0x6A, 0xB4);
        c->a = b4; c->y = 0xB4;
        ea_cmp(b4, 1);
        if (b4 != 1) goto walker;
        uint16_t nb = obj_r(0xBE) | 1;
        obj_w(0xBE, nb);
        c->a = nb; c->y = 0xBE; SetNZ16(nb);
        CallLong(0xC1C8E0);
        uint16_t v4 = obj_r(0x04) | 0x20;
        obj_w(0x04, v4);
        ind8_set(0x6A, 0xB9, 0xFF);
        c->a = (uint16_t)((v4 & 0xFF00) | 0xFF); c->y = 0xB9; SetNZ8(0xFF);
    }
    CallLong(0xC15643);
    CallLong(0xC0A570);
    Ret_RTL();
    return;
walker:
    CallLong(0xC165D2);
    CallLong(0xC1C523);
    if (GetFlag(FC)) { Ret_RTL(); return; }
    {
        uint16_t f = obj_r(0xC0);
        ea_ldbit(f, 0xC0, 0x8000);
        if (f & 0x8000) { CallLong(0xC16366); Ret_RTL(); return; }
    }
    CallLong(0xC16571);
    CallLong(0xC16466);
    if (!GetFlag(FC)) CallLong(0xC163F6);
    Ret_RTL();
}






#define HOOKS_ENEMIES_B \
    { 0xC1525E, "CarriedCopyTiles",   Enemy_CarriedTiles, FM | FX, 0, 0 }, \
    { 0xC151BE, "CarriedDrop",        Enemy_DropCarried, FM | FX, 0, 0 }, \
    { 0xC1CD39, "Enemy8ETryStep",    Enemy8ETryStep,    FM | FX, 0, 0 }, \
    { 0xC1CC2D, "Enemy8EMoveStep",   Enemy8EMoveStep,   FM | FX, 0, 0 }, \
    { 0xC1CC87, "Enemy8EPickDir",    Enemy8EPickDir,    FM | FX, 0, 0 }, \
    { 0xC1CBE7, "Enemy8E",           Enemy8E,           FM | FX, 0, 0 }, \
    { 0xC1C5D2, "Enemy98CellTaken",  Enemy98CellTaken,  FM | FX, 0, 0 }, \
    { 0xC1C59E, "Enemy98PickCell",   Enemy98PickCell,   FM | FX, 0, 0 }, \
    { 0xC1C523, "Enemy98Pre",        Enemy98Pre,        FM | FX, 0, 0 }, \
    { 0xC1C473, "Enemy98",           Enemy98,           FM | FX, 0, 0 }, \
    { 0xC1BFFD, "EnemyShotHit",      EnemyShotHit,      FM | FX, 0, 0 }, \
    { 0xC1BFDE, "EnemyShotTile",     EnemyShotTile,     FM | FX, 0, 0 }, \
    { 0xC1BFD5, "EnemyShotB2",       EnemyShotB2,       FM | FX, 0, 0 }, \
    { 0xC1C186, "Enemy90TryShoot",   Enemy90TryShoot,   FM | FX, 0, 0 }, \
    { 0xC1C1D1, "Enemy90SpawnShot",  Enemy90SpawnShot,  FM | FX, 0, 0 }, \
    { 0xC1C13F, "Enemy90Shoot",      Enemy90Shoot,      FM | FX, 0, 0 }, \
    { 0xC1C091, "Enemy90",           Enemy90,           FM | FX, 0, 0 }, \
    { 0xCCA573, "BoxHasP1",          BoxHasP1,          FX, 0, 0 }, \
    { 0xCC9775, "BossBoxHitsObj",    BossBoxHitsObj,    FX, 0, 0 }, \
    { 0xCC9F42, "BossFollowCtl",     BossFollowCtl,     FX, 0, 0 }, \
    { 0xC1BD92, "ChaseAnimFromDir",  ChaseAnimFromDir,  FM | FX, 0, 0 }, \
    { 0xC1CB53, "Enemy93ChaseAnim",  Enemy93ChaseAnim,  FM | FX, 0, 0 }, \
    { 0xC1CB92, "Enemy93SpeedUp",    Enemy93SpeedUp,    FM | FX, 0, 0 }, \
    { 0xC1CAEF, "Enemy93",           Enemy93,           FM | FX, 0, 0 }, \
    { 0xC1BF59, "Enemy92StartAttack", Enemy92StartAttack, FM | FX, 0, 0 }, \
    { 0xC1BE71, "Enemy92AttackHit",  Enemy92AttackHit,  FM | FX, 0, 0 }, \
    { 0xC1BEDF, "Enemy92Attack",     Enemy92Attack,     FM | FX, 0, 0 }, \
    { 0xC1BE1E, "Enemy92Pre",        Enemy92Pre,        FM | FX, 0, 0 }, \
    { 0xC1BDD9, "Enemy92",           Enemy92,           FM | FX, 0, 0 }, \
    { 0xC1B389, "Enemy95EatBomb",   Enemy95EatBomb,   FM | FX, 0, 0 }, \
    { 0xC1B3F7, "Enemy95SeekBomb",  Enemy95SeekBomb,  FM | FX, 0, 0 }, \
    { 0xC1B347, "Enemy95",          Enemy95,          FM | FX, 0, 0 }, \
    { 0xC1BAF2, "Enemy91AttackHit", Enemy91AttackHit, FM | FX, 0, 0 }, \
    { 0xC1BB5E, "Enemy91Attack",    Enemy91Attack,    FM | FX, 0, 0 }, \
    { 0xC1BAD2, "Enemy91Pre",       Enemy91Pre,       FM | FX, 0, 0 }, \
    { 0xC1BC12, "Enemy91TryAttack", Enemy91TryAttack, FM | FX, 0, 0 }, \
    { 0xC1BA6B, "Enemy91",          Enemy91,          FM | FX, 0, 0 },
