/* Routines translated by the enemies_a work item (see docs/port-parallel.md).
 * Functions first, then a macro listing the hook table entries.
 * Included by game.c after the shared helpers, so obj_r/obj_w/ppu_w/adc16 ... are visible.
 *
 * Common object fields (object at [$6A]): +$0C animation timer, +$46/+$48 speed,
 * +$4A cell step, +$4C target cell, +$4E wait, +$50 flag, +$68 anim flags,
 * +$6A animation, +$6C direction, +$A8 cell, +$BC/+$BE counters, +$C0 AI flags
 * (bit 15 moving, 12 hurt, 11 hurt recovered, 3/2/1/0 attack stages),
 * +$D0 chase flags (bit 7 chasing, 6 step done, 5 started leg, 15 detour). */

/* carry := a >= b (cmp) */
static void ea_cmp(uint16_t a, uint16_t b) { SetFlag(FC, a >= b); SetNZ16((uint16_t)(a - b)); }
/* lda [$6A],y : A, Y and N/Z of the loaded word */
static void ea_ld(uint16_t a, uint16_t y) { g_cpu->a = a; g_cpu->y = y; SetNZ16(a); }
/* lda [$6A],y ; bit #mask : Z from the mask, N from the loaded word */
static void ea_ldbit(uint16_t a, uint16_t y, uint16_t mask) { ea_ld(a, y); SetFlag(FZ, !(a & mask)); }
/* ldy #y (16-bit) as the last register write */
static void ea_ldy(uint16_t y) { g_cpu->y = y; SetNZ16(y); }

/* C1:6B4D  Clears the movement fields (+$4A..$4E, +$6C/$6E, +$AC/$AE, +$BA..$BE, +$C0..$DF). */
static void EnemyType24Clear(void)
{
    static const uint8_t offs[] = { 0x4A, 0x4C, 0x4E, 0x6C, 0x6E, 0xAC, 0xAE, 0xBA, 0xBC, 0xBE };
    for (unsigned i = 0; i < sizeof offs; i++) obj_w(offs[i], 0);
    for (uint16_t y = 0xC0; y < 0xE0; y += 2) obj_w(y, 0);
    g_cpu->a = 0; g_cpu->x = 0; g_cpu->y = 0xE0; SetNZ16(0);
    Ret_RTL();
}

/* C1:67FD  Carry set (and the hurt/animation ticks run) while $7E5E48 is nonzero. */
static void EnemyType24Gate(void)
{
    if (ram16(0x7E5E48) == 0) { SetFlag(FC, 0); g_cpu->a = 0; SetNZ16(0); Ret_RTL(); return; }
    CallLong(0xC0BEA6);
    CallLong(0xC0A570);
    CallLong(0xC16813);
    SetFlag(FC, 1);
    Ret_RTL();
}

/* C1:6CBE / 6C9E / 6C5E / 6C7E  Is the pixel 6 right / 6 left / 6 up / 6 down of the
 * object's position tile $C6?  Carry set = yes. */
static void EnemyType24Probe(int dx, int dy)
{
    uint16_t x = obj_r(0x10), y = obj_r(0x18);
    if (dx) {
        x = adc16(x, (uint16_t)dx, 0); ram16_set(0x4A, x);
        SetFlag(FC, fc); SetFlag(FV, fv);
        ram16_set(0x4C, y);
        g_cpu->a = y; ea_ldy(0x18); SetNZ16(y);
    } else {
        y = adc16(y, (uint16_t)dy, 0); ram16_set(0x4C, y);
        SetFlag(FC, fc); SetFlag(FV, fv);
        ram16_set(0x4A, x);
        g_cpu->a = x; ea_ldy(0x10); SetNZ16(x);
    }
    CallLong(0xC0BFE2);
    uint16_t t = g_cpu->a;
    g_cpu->x = t;
    ea_cmp(t, 0xC6);
    SetFlag(FC, t == 0xC6);
    Ret_RTL();
}
static void EnemyType24ProbeR(void) { EnemyType24Probe(6, 0); }
static void EnemyType24ProbeL(void) { EnemyType24Probe(-6, 0); }
static void EnemyType24ProbeU(void) { EnemyType24Probe(0, -6); }
static void EnemyType24ProbeD(void) { EnemyType24Probe(0, 6); }

/* C1:6BF4  When the tile at the cell + step ... or any of four probes sees a $C6 tile,
 * the AI resets and the +$BA.. fields at [$97] are cleared. */
static void EnemyType24Tiles(void)
{
    uint16_t a = obj_r(0xA8);
    ram16_set(0x40, a);
    uint16_t cell = adc16(a, a, 0);   /* A still holds +$A8 (ldy #$4A loads no value) */
    SetFlag(FC, fc); SetFlag(FV, fv);
    g_cpu->x = cell;
    g_cpu->a = ram16(TileMap + cell);
    g_cpu->y = 0x4A;
    ea_cmp(g_cpu->a, 0xC6);
    CallLong(0xC16CBE);
    if (!GetFlag(FC)) {
        CallLong(0xC16C9E);
        if (!GetFlag(FC)) {
            CallLong(0xC16C5E);
            if (!GetFlag(FC)) {
                CallLong(0xC16C7E);
                if (!GetFlag(FC)) { Ret_RTL(); return; }
            }
        }
    }
    CallLong(0xC1C6CE);
    obj_w(0xD0, 0); obj_w(0xC0, 0); obj_w(0x68, 0); obj_w(0xDA, 0);
    obj_w(0x4C, obj_r(0xA8));
    g_cpu->a = 0; g_cpu->x = 0;
    for (uint16_t y = 0xBA, n = 0; n < 0x13; n++, y += 2) ind16_set(0x97, y, 0);
    g_cpu->y = 0xBA + 0x26; SetNZ16(0);
    Ret_RTL();
}

/* C1:6CDE  Keeps $7E5E22 (frames on one cell) and $7E5E24 (that cell); after $C0
 * frames the cell gets the mark $FFFF in $7F8000 ($7E5E26 remembers it). */
static void EnemyType24Linger(void)
{
    Cpu *c = g_cpu;
    uint16_t f = obj_r(0xC0);
    ea_ldbit(f, 0xC0, 0x1000);
    if (f & 0x1000) { Ret_RTL(); return; }
    uint16_t cell = obj_r(0xA8);
    ea_ld(cell, 0xA8);
    ea_cmp(cell, ram16(0x7E5E24));
    if (cell != ram16(0x7E5E24)) {
        ram16_set(0x7E5E24, cell);
        ram16_set(0x7E5E22, 0);
        uint16_t m = ram16(0x7E5E26);
        if (m) {
            c->x = m;
            ram16_set(0x7F8000 + m, 0);
        }
        c->a = 0; SetNZ16(0);
        Ret_RTL();
        return;
    }
    uint16_t n = ram16(0x7E5E22) + 1;
    ram16_set(0x7E5E22, n);
    c->a = n;
    ea_cmp(n, 0xC0);
    if (n < 0xC0) { ram16_set(0x7E5E26, 0); c->a = 0; SetNZ16(0); Ret_RTL(); return; }
    uint16_t m = ram16(0x7E5E26);
    c->a = m; SetNZ16(m);
    if (m) { Ret_RTL(); return; }
    ram16_set(0x7E5E26, cell);
    ea_ldy(0xA8);
    c->x = cell; c->a = 0xFFFF; SetNZ16(0xFFFF);
    ram16_set(0x7F8000 + cell, 0xFFFF);
    Ret_RTL();
}

/* C1:6D96  Type 36/38 side check: +$50 = 1 -> C1:6E46; else (not hurt, on a $43
 * tile) scans the list at $7E2960 for a live object at this cell, then C1:715A. */
static void EnemyType24Contact(void)
{
    Cpu *c = g_cpu;
    uint16_t v = obj_r(0x50);
    ea_ld(v, 0x50);
    if (v) {
        ea_cmp(v, 1);
        if (v == 1) CallLong(0xC16E46);
        Ret_RTL();
        return;
    }
    uint16_t f = obj_r(0xC0);
    ea_ldbit(f, 0xC0, 0x1000);
    if (f & 0x1000) { Ret_RTL(); return; }
    uint16_t cell = obj_r(0xA8);
    uint16_t tile = ram16(TileMap + cell);
    c->x = cell; ea_ld(tile, 0xA8);
    ea_cmp(tile, 0x43);
    if (tile != 0x43) { Ret_RTL(); return; }
    ram8_set(0x99, 0x7F);
    ram16_set(0x50, 0);
    c->a = (uint16_t)((tile & 0xFF00) | 0x7F);
    for (;;) {
        uint16_t x = ram16(0x50);
        uint16_t w = ram16(0x7E2960 + x);
        c->x = x; SetNZ16(x);
        c->a = w; SetNZ16(w);
        ea_cmp(w, 0xFFFF);
        if (w == 0xFFFF) { Ret_RTL(); return; }
        ram16_set(0x97, w);
        uint16_t b = ind8(0x97, 4);
        c->y = 4;
        c->a = b; SetNZ16(b);
        ea_cmp(b, 2);
        if (b >= 2) {
            uint16_t word = ind16(0x97, 0);
            c->a = word; SetNZ16(word);
            SetFlag(FZ, !(word & 0x5100));
            if (!(word & 0x5100)) {
                SetFlag(FZ, !(word & 0x0800));
                if (word & 0x0800) {
                    uint16_t a8 = obj_r(0xA8), o = ind16(0x97, 0x0A);
                    c->a = a8; c->y = 0x0A; SetNZ16(a8);
                    ea_cmp(a8, o);
                    if (a8 == o) { CallLong(0xC1715A); Ret_RTL(); return; }
                }
            }
        }
        uint16_t nv = (uint16_t)(ram16(0x50) + 1);
        ram16_set(0x50, nv);
        nv = (uint16_t)(nv + 1);
        ram16_set(0x50, nv);
        SetNZ16(nv);
    }
}

/* C1:6E0E  Hurt recovery of the type 36/38: back to the saved animation (+$66). */
static void EnemyType24Recover(void)
{
    uint16_t t = obj_r(0x0C);
    ea_ld(t, 0x0C);
    ea_cmp(t, 0x0FFF);
    if (t != 0x0FFF) { Ret_RTL(); return; }
    obj_w(0x6A, obj_r(0x66));
    obj_w(0x0C, 0);
    obj_w(0x68, obj_r(0x68) & 0x7FFF);
    obj_w(0x50, 0);
    obj_w(0xC0, 0);
    g_cpu->a = 0; g_cpu->y = 0xC0; SetNZ16(0);
    Ret_RTL();
}

/* The body of C1:6B90 (types 36/38) and C1:6D3C (types 37/39/40): same frame,
 * the extra check differs. */
static void EnemyType24Body(uint32_t extra, int skip_if_busy)
{
    CallLong(0xC167FD);
    if (GetFlag(FC)) { Ret_RTL(); return; }
    CallLong(0xC150A4);
    CallLong(0xC165D2);
    CallLong(extra);
    CallLong(0xC16CDE);
    CallLong(0xC16BF4);
    if (skip_if_busy) {
        uint16_t b = obj_r(0x50);
        ea_ld(b, 0x50);
        if (b != 0) { Ret_RTL(); return; }
    }
    uint16_t f = obj_r(0xC0);
    ea_ldbit(f, 0xC0, 0x1000);
    if (f & 0x1000) {
        SetFlag(FZ, !(f & 0x0800));
        if (!(f & 0x0800)) { Ret_RTL(); return; }
        obj_w(0xC0, f & 0xC000);
        obj_w(0xC0, 0);
        g_cpu->a = 0; g_cpu->y = 0xC0; SetNZ16(0);
        CallLong(0xC1C6CE);
        CallLong(0xC16B4D);
    }
    f = obj_r(0xC0);
    ea_ldbit(f, 0xC0, 0x8000);
    if (f & 0x8000) { CallLong(0xC17755); Ret_RTL(); return; }
    CallLong(0xC16571);
    CallLong(0xC16466);
    if (!GetFlag(FC)) CallLong(0xC163F6);
    Ret_RTL();
}
static void EnemyType24(void) { EnemyType24Body(0xC16D96, 1); }
static void EnemyType25(void) { EnemyType24Body(0xC171FA, 0); }

/* C1:9C53  Animation timer +$0C = 0 and +$68 bit 15 cleared (restart the animation). */
static void ObjAnimRestart(void)
{
    obj_w(0x0C, 0);
    obj_w(0x68, obj_r(0x68) & 0x7FFF);
    g_cpu->a = obj_r(0x68); g_cpu->y = 0x68; SetNZ16(g_cpu->a);
    Ret_RTL();
}

/* C1:9C2C  Stops (velocities 0), +$C0 = $8000, animation 4, then C1:9C53. */
static void Type26Stop(void)
{
    obj_w(0x14, 0); obj_w(0x16, 0); obj_w(0x1C, 0); obj_w(0x1E, 0);
    obj_w(0xC0, 0x8000);
    obj_w(0x6A, 4);
    obj_w(0x0C, 0);
    obj_w(0x68, obj_r(0x68) & 0x7FFF);
    g_cpu->a = obj_r(0x68); g_cpu->y = 0x68; SetNZ16(g_cpu->a);
    Ret_RTL();
}


/* C1:99E5  Picks the animation by direction +$C4 (list C5:D8E8/D8F8, D8F0 off the $66 tile);
 * a new animation restarts and the player's stance is set (C1:99C2). */
static void Type26Anim(void)
{
    Cpu *c = g_cpu;
    uint16_t x = (uint16_t)(obj_r(0xC4) << 1);
    ram16_set(0x5A, PeekLong16(0xC5D8E8 + x));
    ram16_set(0x58, PeekLong16(0xC5D8F8 + x));
    uint16_t cell = obj_r(0xA8);
    uint16_t tile = ram16(TileMap + cell);
    c->x = cell; c->a = tile; c->y = 0xA8;
    ea_cmp(tile, 0x66);
    if (tile != 0x66) {
        uint16_t c4 = obj_r(0xC4);
        x = (uint16_t)(c4 << 1);
        uint16_t tv = PeekLong16(0xC5D8F0 + x);
        ram16_set(0x5A, tv);
        c->x = x; c->a = tv; SetNZ16(tv);
    }
    uint16_t v = obj_r(0x6A), n = ram16(0x5A);
    c->a = v; c->y = 0x6A;
    ea_cmp(v, n);
    if (v == n) { Ret_RTL(); return; }
    c->a = n; SetNZ16(n);
    obj_w(0x6A, n);
    CallLong(0xC19C53);
    ram16_set(0x7E806A, ram16(0x58));
    ram16_set(0x7E800E, (ram16(0x7E800E) | 0x3000) & 0x3FFF);
    ram16_set(0x7E800C, 0x0FFF);
    ram16_set(0x7E806E, 0);
    g_cpu->a = 0; SetNZ16(0);
    Ret_RTL();
}

/* C1:991F  Type 26/27, state "carried" (+$C0 bit 1): counts +$CA frames, P1's y one
 * less each; then releases P1. */
static void Type26Carry(void)
{
    Cpu *c = g_cpu;
    uint16_t v = obj_r(0xCA);
    ea_ld(v, 0xCA);
    if (v != 0) {
        v--;
        c->a = v; SetNZ16(v);
        if (v != 0) {
            obj_w(0xCA, v);
            uint16_t y = (uint16_t)(ram16(0x7E8018) - 1);
            ram16_set(0x7E8018, y);
            c->a = y; SetNZ16(y);
            Ret_RTL();
            return;
        }
    }
    ram16_set(0x7E8002, ram16(0x7E8002) & 0x7FFF);
    ram16_set(0x7E8060, ram16(0x7E8060) & 0x7FFF);
    obj_w(0xC0, 0);
    c->a = 0; c->y = 0xC0; SetNZ16(0);
    Ret_RTL();
}

/* C1:9954  Type 26/27, state "grabbed" (+$C0 bit 0): moves, then (+$C2 counts) the
 * direction/animation work and P1 follows the object. */
static void Type26Grab(void)
{
    CallLong(0xC0A380);
    CallLong(0xC15643);
    CallLong(0xC0BEA6);
    if (!(obj_r(0xC0) & 0x0008)) {
        obj_w(0xC4, 3);
        obj_w(0xC6, 0x80);
        obj_w(0x1C, 1);
        obj_w(0x1E, 0x8000);
        obj_w(0x00, obj_r(0x00) & 0xFFFC);
        uint16_t v = obj_r(0xC2);
        int skip = 0;
        if (v == 0) skip = 1;
        else {
            v--;
            obj_w(0xC2, v);
            if (v == 0) skip = 1;
        }
        if (!skip) obj_w(0xC0, obj_r(0xC0) | 0x0008);
        if (!skip) CallLong(0xC19A2E);
    } else {
        CallLong(0xC19A2E);
    }
    CallLong(0xC199E5);
    ram16_set(0x7E8010, obj_r(0x10));
    ram16_set(0x7E8018, obj_r(0x18));
    g_cpu->a = obj_r(0x18); g_cpu->y = 0x18; SetNZ16(g_cpu->a);
    Ret_RTL();
}

/* C1:989E  Types 26/27: a pad that grabs P1 standing on it and carries it. */
static void EnemyType26(void)
{
    Cpu *c = g_cpu;
    CallLong(0xC0BEA6);
    uint16_t f = obj_r(0xC0);
    ea_ld(f, 0xC0);
    if (!(f & 0x8000)) {
        CallLong(0xC19C2C);
        CallLong(0xC15643);
        Ret_RTL();
        return;
    }
    ea_ldbit(f, 0xC0, 0x0002);
    if (f & 0x0002) {
        CallLong(0xC1991F);
        CallLong(0xC15643);
        Ret_RTL();
        return;
    }
    SetFlag(FZ, !(f & 0x0001));
    if (f & 0x0001) { CallLong(0xC19954); Ret_RTL(); return; }
    uint16_t v = ram16(0x7E8002);
    c->a = v; SetNZ16(v);
    if (!(v & 0x8000)) {
        v = ram16(0x7E8060);
        c->a = v; SetNZ16(v);
        if (!(v & 0x8000)) {
            v = ram16(0x7E8052);
            c->a = v; SetNZ16(v); SetFlag(FZ, !(v & 3));
            if (!(v & 3)) {
                obj_w(0x08, 0);
                c->a = 0; c->y = 0x08; SetNZ16(0);
                CallLong(0xC19661);
                if (GetFlag(FC)) {
                    obj_w(0x08, 2);
                    uint16_t g = obj_r(0xC0) | 1;
                    obj_w(0xC0, g);
                    uint16_t h = ram16(0x7E8002) | 0x8000;
                    ram16_set(0x7E8002, h);
                    obj_w(0xC2, 0x20);
                    c->a = 0x20; c->y = 0xC2; SetNZ16(0x20);
                }
            }
        }
    }
    CallLong(0xC15643);
    Ret_RTL();
}


#define HOOKS_ENEMIES_A \
    { 0xC1892D, "EnemyResetAI",      Enemy_ResetAI,     FM | FX, 0, 0 }, \
    { 0xC18A09, "EnemyAttackStart",  Enemy_StartAttack, FM | FX, 0, 0 }, \
    { 0xC188D4, "EnemyBlastWait",    Enemy_WaitAfterBlast, FM | FX, 0, 0 }, \
    { 0xC18962, "EnemySpawnBlast",   Enemy_SpawnBlast,  FM | FX, 0, 0 }, \
    { 0xC18777, "Enemy89Attack",     Enemy_AttackPiercing, FM | FX, 0, 0 }, \
    { 0xC18890, "Enemy88Attack",     Enemy_AttackPlain, FM | FX, 0, 0 }, \
    { 0xC18A48, "ChaseFaceDir",      Enemy_FaceChase,   FM | FX, 0, 0 }, \
    { 0xC18843, "ChaseUpdate",       Enemy_ChaseUpdate, FM | FX, 0, 0 }, \
    { 0xC186EB, "Enemy89",           Enemy_UpdateBlaster, FM | FX, 0, 0 }, \
    { 0xC187BB, "Enemy88",           Enemy_UpdateQuickBlaster, FM | FX, 0, 0 }, \
    { 0xC18A8F, "Enemy85",           Enemy_UpdateXRayChaser, FM | FX, 0, 0 }, \
    { 0xC1844F, "Enemy8C",           Enemy_UpdatePuller, FM | FX, 0, 0 }, \
    { 0xC18B35, "Enemy82",           Enemy_UpdateHurtChaser, FM | FX, 0, 0 }, \
    { 0xC16698, "Enemy86Wait",       Enemy_WarmUp,       FM | FX, 0, 0 }, \
    { 0xC166B1, "Enemy86Move",       Enemy_DashStep,       FM | FX, 0, 0 }, \
    { 0xC16751, "Enemy86PickDir",    Enemy_PickDashDirection,    FM | FX, 0, 0 }, \
    { 0xC1664B, "Enemy86",           Enemy_UpdateDasher,           FM | FX, 0, 0 }, \
    { 0xC183B0, "Enemy8BPose",       Enemy_LurkPose,       FM | FX, 0, 0 }, \
    { 0xC183E0, "Enemy8BStep",       Enemy_LurkStep,       FM | FX, 0, 0 }, \
    { 0xC1836E, "Enemy8B",           Enemy_UpdateLurker,   FM | FX, 0, 0 }, \
    { 0xC1CDB2, "Enemy87DropBlock",  Enemy_LayBlock,  FM | FX, 0, 0 }, \
    { 0xC1CD70, "Enemy87",           Enemy_UpdateBlockLayer,           FM | FX, 0, 0 }, \
    { 0xC1B937, "Enemy97SwitchMode", Enemy_SwitchWaysOdd, FM | FX, 0, 0 }, \
    { 0xC1B9D1, "Enemy8ASwitchMode", Enemy_SwitchWaysEven, FM | FX, 0, 0 }, \
    { 0xC1B85A, "Enemy8A",           Enemy_UpdateEvenSwitchChaser,           FM | FX, 0, 0 }, \
    { 0xC1B81B, "Enemy97",           Enemy_UpdateOddSwitchChaser,           FM | FX, 0, 0 }, \
    { 0xC16B4D, "EnemyType24Clear",  EnemyType24Clear,  FM | FX, 0, 0 }, \
    { 0xC167FD, "EnemyType24Gate",   EnemyType24Gate,   FM | FX, 0, 0 }, \
    { 0xC16CBE, "EnemyType24ProbeR", EnemyType24ProbeR, FM | FX, 0, 0 }, \
    { 0xC16C9E, "EnemyType24ProbeL", EnemyType24ProbeL, FM | FX, 0, 0 }, \
    { 0xC16C5E, "EnemyType24ProbeU", EnemyType24ProbeU, FM | FX, 0, 0 }, \
    { 0xC16C7E, "EnemyType24ProbeD", EnemyType24ProbeD, FM | FX, 0, 0 }, \
    { 0xC16BF4, "EnemyType24Tiles",  EnemyType24Tiles,  FM | FX, 0, 0 }, \
    { 0xC16CDE, "EnemyType24Linger", EnemyType24Linger, FM | FX, 0, 0 }, \
    { 0xC16D96, "EnemyType24Contact", EnemyType24Contact, FM | FX, 0, 0 }, \
    { 0xC16E0E, "EnemyType24Recover", EnemyType24Recover, FM | FX, 0, 0 }, \
    { 0xC16B90, "EnemyType24",       EnemyType24,       FM | FX, 0, 0 }, \
    { 0xC16D3C, "EnemyType25",       EnemyType25,       FM | FX, 0, 0 }, \
    { 0xC1947F, "EnemyType0",        Enemy_UpdateExit,  FM | FX, 0, 0 }, \
    { 0xC1937D, "SightScanVert",     Enemy_SightColumn, FM | FX, 0, 0 }, \
    { 0xC1942A, "SightScanHoriz",    Enemy_SightRow,    FM | FX, 0, 0 }, \
    { 0xC193D2, "SightScanHorizTarget", Enemy_SightRowTarget, FM | FX, 0, 0 }, \
    { 0xC19325, "SightScanVertTarget", Enemy_SightColumnTarget, FM | FX, 0, 0 }, \
    { 0xC18AF9, "SeesP1",            Enemy_SeesPlayer,  FM | FX, 0, 0 }, \
    { 0xC18AEB, "SeesP1XRay",        Enemy_SeesPlayerXRay, FM | FX, 0, 0 }, \
    { 0xC1906D, "ChaseDirToP1",      Enemy_AimAtPlayer, FM | FX, 0, 0 }, \
    { 0xC19217, "ChargeVert",        Enemy_SetOffColumn,        FM | FX, 0, 0 }, \
    { 0xC1929E, "ChargeHoriz",       Enemy_SetOffRow,       FM | FX, 0, 0 }, \
    { 0xC191D3, "ChargeSight",       Enemy_LookToCharge,       FM | FX, 0, 0 }, \
    { 0xC19178, "ChargeCheck",       Enemy_WatchStep,       FM | FX, 0, 0 }, \
    { 0xC19128, "ChargeStep",        Enemy_ChargeStep,        FM | FX, 0, 0 }, \
    { 0xC190D2, "EnemyType1",        Enemy_UpdateCharger,        FM | FX, 0, 0 }, \
    { 0xC19C53, "ObjAnimRestart",    ObjAnimRestart,    FM | FX, 0, 0 }, \
    { 0xC19C2C, "Type26Stop",        Type26Stop,        FM | FX, 0, 0 }, \
    { 0xC19661, "PlayerGrab",        Enemy_CatchPlayer,        FM | FX, 0, 0 }, \
    { 0xC199E5, "Type26Anim",        Type26Anim,        FM | FX, 0, 0 }, \
    { 0xC1991F, "Type26Carry",       Type26Carry,       FM | FX, 0, 0 }, \
    { 0xC19954, "Type26Grab",        Type26Grab,        FM | FX, 0, 0 }, \
    { 0xC1989E, "EnemyType26",       EnemyType26,       FM | FX, 0, 0 }, \
    { 0xC1A4FE, "JumpPad",           Enemy_UpdateJumpPad,           FM | FX, 0, 0 }, \
    { 0xC1A585, "JumpPadLand",       Enemy_LandPlayer,       FM | FX, 0, 0 }, \
    { 0xC1A603, "JumpPadThrow",      Enemy_ThrowPlayer,      FM | FX, 0, 0 },
