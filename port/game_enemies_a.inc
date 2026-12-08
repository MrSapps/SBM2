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
/* Zero-wait helper: the hurt/start block shared by the walker types. */

/* C1:892D  EnemyResetAI  Clears +$C0..+$DF, +$BE, sets animation +$6A = $0C and
 * the target cell +$4C = current cell. */
static void EnemyResetAI(void)
{
    for (uint16_t y = 0xC0; y < 0xE0; y += 2) obj_w(y, 0);
    obj_w(0xBE, 0);
    obj_w(0xC0, 0);
    obj_w(0xD0, 0);
    obj_w(0x6A, 0x0C);
    obj_w(0x4C, obj_r(0xA8));
    g_cpu->a = obj_r(0xA8);
    g_cpu->x = 0;
    ea_ldy(0x4C);
    Ret_RTL();
}

/* C1:8A09  Enemy attack start: +$C0 bit 1 set (once), animation $12, wait $20. */
static void EnemyAttackStart(void)
{
    uint16_t f = obj_r(0xC0);
    ea_ldbit(f, 0xC0, 0x0002);
    if (f & 0x0002) { Ret_RTL(); return; }
    obj_w(0xC0, f | 0x0002);
    obj_w(0x68, obj_r(0x68) & 0x7FFF);
    obj_w(0x0C, 0);
    obj_w(0x50, 0);
    obj_w(0x6A, 0x0012);
    obj_w(0x4E, 0x0020);
    g_cpu->a = 0x20; g_cpu->y = 0x4E; SetNZ16(0x20);
    CallLong(0xC18074);
    Ret_RTL();
}

/* C1:88D4  Waits out the blast ($BC counts down), then +$0C = 0 and the
 * rest animation $16; resets the AI when it comes round again. */
static void EnemyBlastWait(void)
{
    uint16_t f = obj_r(0xC0);
    ea_ldbit(f, 0xC0, 0x0004);
    if (!(f & 0x0004)) { Ret_RTL(); return; }
    uint16_t bc = obj_r(0xBC);
    ea_ld(bc, 0xBC);
    if (bc != 0) {
        bc--;
        SetNZ16(bc); g_cpu->a = bc;
        if (bc != 0) { obj_w(0xBC, bc); Ret_RTL(); return; }
    }
    f = obj_r(0xC0);
    ea_ldbit(f, 0xC0, 0x0008);
    if (f & 0x0008) {
        uint16_t t = obj_r(0x0C);
        ea_ld(t, 0x0C);
        ea_cmp(t, 0x0FFF);
        if (t != 0x0FFF) { Ret_RTL(); return; }
        CallLong(0xC1892D);
        Ret_RTL();
        return;
    }
    f |= 0x0008;
    g_cpu->a = f; SetNZ16(f);
    obj_w(0xC0, f);
    obj_w(0x0C, 0);
    obj_w(0x68, obj_r(0x68) & 0x7FFF);
    obj_w(0x50, 0);
    obj_w(0x6A, 0x0016);
    g_cpu->a = 0x16; ea_ldy(0x6A);
    Ret_RTL();
}

/* C1:8962  EnemySpawnBlast  A = 0: blast of range 3 (DP $1A < $40) else 9;
 * once the animation reached frame $0FFF: allocates a bomb slot and fills a
 * self-centred blast (C1:89CA) and its four arms. */
static void EnemySpawnBlast(void)
{
    Cpu *c = g_cpu;
    ram16_set(0x50, c->a);
    uint16_t f = obj_r(0xC0);
    ea_ldbit(f, 0xC0, 0x0004);
    if (f & 0x0004) { Ret_RTL(); return; }
    uint16_t t = obj_r(0x0C);
    ea_ld(t, 0x0C);
    ea_cmp(t, 0x0FFF);
    if (t != 0x0FFF) { Ret_RTL(); return; }
    obj_w(0xC0, f | 0x0004);
    CallLong(0xC16631);
    ram16_set(0x5C, g_cpu->a);
    CallLong(0xC1278C);
    if (!GetFlag(FC)) {
        CallLong(0xC189CA);
        CallLong(0xC0323F);
        CallLong(0xC032E5);
        CallLong(0xC03386);
        CallLong(0xC03423);
    }
    SetM8(0);
    Ret_RTL();
}

/* C1:8777  Enemy89Attack  Drift, tile update, flash; at the cell's tile bit 6
 * the AI resets, else the attack starts, a blast (type 1) goes off. */
static void EnemyAttackBody(uint16_t blast)
{
    CallLong(0xC15643);
    CallLong(0xC0BEA6);
    CallLong(0xC0A570);
    obj_w(0xBE, 0);
    uint16_t cell = obj_r(0xA8);
    ram16_set(0x5E, cell);
    g_cpu->x = cell;
    uint16_t tile = ram16(TileMap + cell);
    g_cpu->a = tile;
    if (tile & 0x0040) {
        CallLong(0xC1892D);
        { uint16_t v = obj_r(0xC0) & 0xFF00; obj_w(0xC0, v); ea_ld(v, 0xC0); }
        Ret_RTL();
        return;
    }
    CallLong(0xC18A09);
    g_cpu->a = blast;
    CallLong(0xC18962);
    CallLong(0xC188D4);
    Ret_RTL();
}
static void Enemy89Attack(void) { EnemyAttackBody(1); }
/* C1:8890  Enemy88 attack: the same with blast type 0. */
static void Enemy88Attack(void) { EnemyAttackBody(0); }

/* C1:8A48  Faces +$DA = direction (+$6C): animation by direction. */
static void ChaseFaceDir(void)
{
    Cpu *c = g_cpu;
    uint16_t d = obj_r(0x6C);
    ea_ld(d, 0xDA);
    ea_cmp(d, obj_r(0xDA));
    if (d == obj_r(0xDA)) { Ret_RTL(); return; }
    obj_w(0xDA, d);
    obj_w(0x68, obj_r(0x68) & 0x7FFF);
    obj_w(0x50, 0);
    d = obj_r(0x6C);
    uint16_t x = 0x0A;
    if (!(d & 1)) {
        x = 0x0E;
        if (!(d & 2)) {
            x = 0x0C;
            if (!(d & 4)) x = 0x08;
        }
    }
    c->x = x; c->a = x; ea_ldy(0x6A);
    obj_w(0x6A, x);
    Ret_RTL();
}

/* C1:8843  ChaseUpdate  The chase step: finish the step; at its end detour or start
 * a new leg towards P1 (C1:906D, C1:8F58), else keep going (C1:8EA9). */
static void ChaseUpdate(void)
{
    uint16_t d0 = obj_r(0xD0);
    ea_ldbit(d0, 0xD0, 0x0040);
    if (!(d0 & 0x0040)) {
        CallLong(0xC16315);
        if (!GetFlag(FC)) { CallLong(0xC1640A); Ret_RTL(); return; }
        d0 = obj_r(0xD0) | 0x0040;
        obj_w(0xD0, d0);
        ea_ld(d0, 0xD0);
    }
    SetFlag(FZ, !(d0 & 0x8000));
    if (d0 & 0x8000) { CallLong(0xC18BA2); Ret_RTL(); return; }
    SetFlag(FZ, !(d0 & 0x0020));
    if (!(d0 & 0x0020)) {
        d0 |= 0x0020;
        obj_w(0xD0, d0);
        ea_ld(d0, 0xD0);
        CallLong(0xC1906D);
        uint16_t v = obj_r(0xD0) & 0x000F;
        obj_w(0xCE, v);
        g_cpu->a = v; ea_ldy(0xCE);
        CallLong(0xC18F58);
    }
    CallLong(0xC18EA9);
    Ret_RTL();
}

/* The part of the walker types after the hurt check: a move in progress goes
 * on, else read the neighbours and pick a random direction. */
static void EnemyWalkOrPick(void)
{
    uint16_t f = obj_r(0xC0);
    ea_ldbit(f, 0xC0, 0x8000);
    if (f & 0x8000) { CallLong(0xC16366); return; }
    CallLong(0xC16571);
    CallLong(0xC16466);
    if (!GetFlag(FC)) CallLong(0xC163F6);
}

/* C1:86EB / C1:87BB  Enemy89 (period $1C0) and Enemy88 (period $140): a chaser
 * that attacks (blast) once its counter +$BE runs out. */
static void EnemyBlaster(uint16_t period, uint32_t attack)
{
    uint16_t f = obj_r(0xC0);
    ea_ldbit(f, 0xC0, 0x1000);
    if (!(f & 0x1000)) {
        f = obj_r(0xC0);
        ea_ldbit(f, 0xC0, 0x0001);
        if (f & 0x0001) { CallLong(attack); Ret_RTL(); return; }
        uint16_t n = obj_r(0xBE) + 1;
        obj_w(0xBE, n);
        ea_ld(n, 0xBE);
        ea_cmp(n, period);
        if (n >= period) {
            f = obj_r(0xC0) | 0x0001;
            obj_w(0xC0, f);
            ea_ld(f, 0xC0);
            CallLong(attack);
            Ret_RTL();
            return;
        }
    }
    CallLong(0xC150A4);
    CallLong(0xC165D2);
    f = obj_r(0xC0);
    ea_ldbit(f, 0xC0, 0x1000);
    if (f & 0x1000) {
        SetFlag(FZ, !(f & 0x0800));
        if (!(f & 0x0800)) { Ret_RTL(); return; }
        f &= 0xC000;
        obj_w(0xC0, f);
        ea_ld(f, 0xC0);
        CallLong(0xC163F6);
    }
    f = obj_r(0xD0);
    ea_ldbit(f, 0xD0, 0x0080);
    if (f & 0x0080) {
        CallLong(0xC18A48);
        JumpLong(0xC18843);
        return;
    }
    f = obj_r(0xD0) | 0x00C0;
    obj_w(0xD0, f);
    ea_ld(f, 0xD0);
    EnemyWalkOrPick();
    Ret_RTL();
}
static void Enemy89(void) { EnemyBlaster(0x01C0, 0xC18777); }
static void Enemy88(void) { EnemyBlaster(0x0140, 0xC18890); }

/* C1:8A8F  Enemy85  Generic walker until it sees P1 through walls (C1:8AEB) and
 * then a chaser. */
static void Enemy85(void)
{
    CallLong(0xC150A4);
    CallLong(0xC165D2);
    uint16_t f = obj_r(0xC0);
    ea_ldbit(f, 0xC0, 0x1000);
    if (f & 0x1000) {
        SetFlag(FZ, !(f & 0x0800));
        if (!(f & 0x0800)) { Ret_RTL(); return; }
        f &= 0xC000;
        obj_w(0xC0, f);
        ea_ld(f, 0xC0);
        CallLong(0xC163F6);
    }
    f = obj_r(0xD0);
    ea_ldbit(f, 0xD0, 0x0080);
    if (f & 0x0080) { JumpLong(0xC18843); return; }
    CallLong(0xC18AEB);
    if (GetFlag(FC)) {
        f = obj_r(0xD0) | 0x0080;
        obj_w(0xD0, f);
        ea_ld(f, 0xD0);
    }
    EnemyWalkOrPick();
    Ret_RTL();
}

/* C1:8B35  Enemy82  Generic walker; after a non-lethal hit it chases at 1 px/f. */
static void Enemy82(void)
{
    CallLong(0xC150A4);
    CallLong(0xC165D2);
    uint16_t f = obj_r(0xC0);
    ea_ldbit(f, 0xC0, 0x1000);
    if (f & 0x1000) {
        SetFlag(FZ, !(f & 0x0800));
        if (!(f & 0x0800)) { Ret_RTL(); return; }
        obj_w(0xC0, f & 0xC000);
        obj_w(0xD0, obj_r(0xD0) | 0x0080);
        obj_w(0x46, 1);
        obj_w(0x48, 0);
        g_cpu->a = 0; ea_ldy(0x48); SetNZ16(0);
        CallLong(0xC163F6);
    }
    f = obj_r(0xD0);
    ea_ldbit(f, 0xD0, 0x0080);
    if (f & 0x0080) {
        CallLong(0xC18F11);
        JumpLong(0xC18843);
        return;
    }
    EnemyWalkOrPick();
    Ret_RTL();
}

/* C1:6698  Enemy86 wait: +$BC counts to $40 (carry clear while counting, +$4E = 0). */
static void Enemy86Wait(void)
{
    uint16_t v = obj_r(0xBC);
    ea_ld(v, 0xBC);
    ea_cmp(v, 0x40);
    if (v >= 0x40) { Ret_RTL(); return; }
    obj_w(0xBC, v + 1);
    obj_w(0x4E, 0);
    g_cpu->a = 0; g_cpu->y = 0x4E; SetNZ16(0);
    SetFlag(FC, 0);
    Ret_RTL();
}

/* C1:66B1  Enemy86Move  One step of the walk (<= 4 cells): stop at a wall or after
 * 4 cells, rest 128 f. */
static void Enemy86Move(void)
{
    Cpu *c = g_cpu;
    CallLong(0xC177AD);
    uint16_t cell = adc16(obj_r(0xA8), obj_r(0x4A), 0);
    SetFlag(FC, fc); SetFlag(FV, fv);
    uint16_t tile = ram16(TileMap + cell);
    c->x = cell; c->a = tile;
    ea_cmp(tile, 0x43);
    if (tile == 0x43 || (tile & 0x80)) { /* blocked */ }
    else {
        uint16_t tc = obj_r(0x4C);
        tile = ram16(TileMap + tc);
        c->x = tc; c->a = tile;
        ea_cmp(tile, 0x43);
        if (tile == 0x43 || (tile & 0x80)) { /* blocked */ }
        else {
            uint16_t here = obj_r(0xA8);
            ea_ld(here, 0x4C);
            ea_cmp(here, tc);
            if (here != tc) { Ret_RTL(); return; }
            {
                uint16_t v46 = obj_r(0x46), xi = (uint16_t)(v46 << 1), v = PeekLong16(0xC5D900 + xi);
                ram16_set(0x52, v);
                c->a = v; c->x = xi; c->y = 0x46; SetNZ16(v); SetFlag(FC, (v46 >> 15) & 1);
            }
            CallLong(0xC19BFB);
            if (!GetFlag(FC)) { Ret_RTL(); return; }
            uint16_t n = obj_r(0xBE) + 1;
            obj_w(0xBE, n);
            ea_ld(n, 0xBE);
            ea_cmp(n, 4);
            if (n >= 4) {
                obj_w(0x4E, 0x80);
                c->a = 0x80; c->y = 0x4E; SetNZ16(0x80);
                goto fin;
            }
            CallLong(0xC163BB);
            if (!GetFlag(FC)) { Ret_RTL(); return; }
        }
    }
    obj_w(0x4E, 0x80);
    c->a = 0x80; c->y = 0x4E; SetNZ16(0x80);
fin:
    CallLong(0xC18074);
    obj_w(0xC0, obj_r(0xC0) & 0x7F00);
    obj_w(0x0C, 0);
    obj_w(0x68, obj_r(0x68) & 0x7FFF);
    obj_w(0x6A, 0x12);
    c->a = 0x12; c->y = 0x6A; SetNZ16(0x12);
    Ret_RTL();
}

/* C1:6751  Enemy86PickDir  When the wait is over: toward P1 if in line of sight,
 * else random; carry set = no move. */
static void Enemy86PickDir(void)
{
    Cpu *c = g_cpu;
    uint16_t w = obj_r(0x4E);
    ea_ld(w, 0x4E);
    if (w != 0) {
        w--;
        c->a = w; SetNZ16(w);
        if (w != 0) {
            obj_w(0x4E, w);
            SetFlag(FC, 1);
            Ret_RTL();
            return;
        }
    }
    CallLong(0xC164D6);
    ram16_set(0x7E5D96, 8);
    ram16_set(0x7E5D98, 0);
    CallLong(0xC18AF9);
    uint16_t a;
    if (GetFlag(FC)) {
        uint16_t b = ram16(0x50);
        uint16_t x = 0;
        if (!(b & 8)) {
            x = 1;
            if (!(b & 4)) {
                x = 2;
                if (!(b & 2)) x = 3;
            }
        }
        a = x;
    } else {
        a = ram16(0x400);
    }
    uint16_t dir = (a & 3) << 2;
    ram16_set(0x5E, dir);
    uint16_t y = PeekLong16(0xC5D910 + dir);
    uint16_t tile = obj_r(y);
    c->a = tile; c->x = dir; c->y = y;
    SetNZ16(tile);
    SetFlag(FC, 0);
    SetFlag(FZ, !(tile & 0x80));
    if (tile & 0x80) { SetFlag(FC, 1); Ret_RTL(); return; }
    ea_cmp(tile, 0x43);
    if (tile == 0x43) { SetFlag(FC, 1); Ret_RTL(); return; }
    y = PeekLong16(0xC5D910 + dir + 2);
    ram16_set(0x46, obj_r(y));
    c->x = dir + 2; c->y = y; c->a = obj_r(y); SetNZ16(obj_r(y));
    CallLong(0xC16554);
    if (GetFlag(FC)) { Ret_RTL(); return; }
    obj_w(0x50, 0);
    obj_w(0x4C, ram16(0x46));
    obj_w(0x6A, PeekLong16(0xC5D920 + dir));
    obj_w(0x4A, PeekLong16(0xC5D930 + dir));
    obj_w(0x6C, PeekLong16(0xC5D920 + dir + 2));
    obj_w(0xBE, 0);
    c->a = 0; c->x = dir + 2; c->y = 0xBE; SetNZ16(0);
    SetFlag(FC, 0);
    Ret_RTL();
}

/* C1:664B  Enemy86  Waits 64 f, walks <= 4 cells towards P1 when in line of
 * sight, rests 128 f. */
static void Enemy86(void)
{
    CallLong(0xC150A4);
    CallLong(0xC165D2);
    CallLong(0xC16698);
    if (!GetFlag(FC)) { Ret_RTL(); return; }
    uint16_t f = obj_r(0xC0);
    ea_ldbit(f, 0xC0, 0x1000);
    if (f & 0x1000) {
        SetFlag(FZ, !(f & 0x0800));
        if (!(f & 0x0800)) { Ret_RTL(); return; }
        f &= 0xC000;
        obj_w(0xC0, f);
        ea_ld(f, 0xC0);
        CallLong(0xC163F6);
    }
    f = obj_r(0xC0);
    ea_ldbit(f, 0xC0, 0x8000);
    if (f & 0x8000) { CallLong(0xC166B1); Ret_RTL(); return; }
    CallLong(0xC16571);
    CallLong(0xC16751);
    if (GetFlag(FC)) { Ret_RTL(); return; }
    CallLong(0xC163F6);
    obj_w(0xBE, 0);
    g_cpu->a = 0; g_cpu->y = 0xBE; SetNZ16(0);
    Ret_RTL();
}


/* C1:CDB2  Enemy87DropBlock  Every 3rd call on an empty cell: a soft block ($C2)
 * and its cell attribute ($0C02). */
static void Enemy87DropBlock(void)
{
    uint16_t n = obj_r(0xBE) + 1;
    obj_w(0xBE, n);
    ea_ld(n, 0xBE);
    ea_cmp(n, 3);
    if (n < 3) { Ret_RTL(); return; }
    uint16_t cell = obj_r(0xA8);
    uint16_t tile = ram16(TileMap + cell);
    g_cpu->x = cell; ea_ld(tile, 0xA8);
    ea_cmp(tile, 0);
    if (tile != 0) { Ret_RTL(); return; }
    ram16_set(TileMap + cell, 0x00C2);
    CallLong(0xC16631);
    uint16_t aa = obj_r(0xAA);
    g_cpu->x = aa;
    ram16_set(0x7FA000 + aa, 0x0C02);
    obj_w(0xBE, 0);
    g_cpu->a = 0; g_cpu->y = 0xBE; SetNZ16(0);
    Ret_RTL();
}

/* C1:CD70  Enemy87  The generic walker, plus a dropped block on each fresh start. */
static void Enemy87(void)
{
    CallLong(0xC150A4);
    CallLong(0xC165D2);
    uint16_t f = obj_r(0xC0);
    ea_ldbit(f, 0xC0, 0x1000);
    if (f & 0x1000) {
        SetFlag(FZ, !(f & 0x0800));
        if (!(f & 0x0800)) { Ret_RTL(); return; }
        f &= 0xC000;
        obj_w(0xC0, f);
        ea_ld(f, 0xC0);
        CallLong(0xC163F6);
    }
    f = obj_r(0xC0);
    ea_ldbit(f, 0xC0, 0x8000);
    if (f & 0x8000) { CallLong(0xC16366); Ret_RTL(); return; }
    CallLong(0xC16571);
    CallLong(0xC16466);
    if (!GetFlag(FC)) {
        CallLong(0xC163F6);
        CallLong(0xC1CDB2);
    }
    Ret_RTL();
}

/* C1:B937 / C1:B9D1  Enemy97SwitchMode / Enemy8ASwitchMode  Resets the AI and sets the
 * speed ($46/$48) and a 3-byte copy (+$93..95 or +$96..98 to +$90..92) by +$BE bit 0. */
static void EnemyModeSwitch(int is97)
{
    CallLong(0xC1C6CE);
    obj_w(0xD0, 0); obj_w(0xC0, 0); obj_w(0x68, 0); obj_w(0xDA, 0);
    obj_w(0x4C, obj_r(0xA8));
    uint16_t v = obj_r(0xBE);
    ea_ld(v, 0xBE);
    ea_cmp(v, 0xFFFF);
    int odd = v != 0xFFFF && (v & 1);
    int fast = is97 ? odd : !odd;
    obj_w(0x46, fast ? 1 : 0);
    obj_w(0x48, fast ? 0x4000 : 0x8000);
    uint16_t src = odd ? 0x93 : 0x96;
    for (int i = 0; i < 3; i++) ind8_set(0x6A, 0x90 + i, ind8(0x6A, src + i));
    g_cpu->a = (uint16_t)((fast ? 0x4000 : 0x8000) | ind8(0x6A, src + 2));
    ea_ldy(0x92);
    SetM8(0);
    Ret_RTL();
}
static void Enemy97SwitchMode(void) { EnemyModeSwitch(1); }
static void Enemy8ASwitchMode(void) { EnemyModeSwitch(0); }

/* C1:B85A / C1:B81B  Enemy8A / Enemy97  Even/odd $7E5AAC picks the mode (+$BE bit 0):
 * a 1.25 px/f x-ray chaser or a 0.5 px/f wanderer (mirrored for 97). */
static void Enemy8A97(int is97)
{
    uint16_t f = obj_r(0xC0);
    ea_ldbit(f, 0xC0, 0x1000);
    if (!(f & 0x1000)) {
        uint16_t v46 = obj_r(0x46), xi = (uint16_t)(v46 << 1), tv = PeekLong16(0xC5D900 + xi);
        ram16_set(0x52, tv);
        g_cpu->a = tv; g_cpu->x = xi; g_cpu->y = 0x46; SetNZ16(tv); SetFlag(FC, (v46 >> 15) & 1);
        CallLong(0xC19BFB);
        if (GetFlag(FC)) {
            uint16_t a = ram16(0x7E5AAC), b = obj_r(0xBE);
            ea_ld(a, 0xBE);
            ea_cmp(a, b);
            if (a != b) {
                obj_w(0xBE, a);
                CallLong(is97 ? 0xC1B937 : 0xC1B9D1);
            }
        }
    }
    uint16_t v = obj_r(0xBE);
    ea_ld(v, 0xBE);
    ea_cmp(v, 0xFFFF);
    if (v != 0xFFFF) SetFlag(FZ, !(v & 1));
    int chase = v != 0xFFFF && ((v & 1) == (is97 ? 1 : 0));
    CallLong(0xC150A4);
    CallLong(0xC165D2);
    f = obj_r(0xC0);
    ea_ldbit(f, 0xC0, 0x1000);
    if (f & 0x1000) {
        SetFlag(FZ, !(f & 0x0800));
        if (!(f & 0x0800)) { Ret_RTL(); return; }
        f &= 0xC000;
        obj_w(0xC0, f);
        ea_ld(f, 0xC0);
        CallLong(0xC163F6);
    }
    if (chase) {
        f = obj_r(0xD0);
        ea_ldbit(f, 0xD0, 0x0080);
        if (f & 0x0080) {
            CallLong(0xC1BD92);
            JumpLong(0xC18843);
            return;
        }
        CallLong(0xC18AEB);
        if (GetFlag(FC)) {
            f |= 0x0080;
            obj_w(0xD0, f);
            ea_ld(f, 0xD0);
        }
    }
    EnemyWalkOrPick();
    Ret_RTL();
}
static void Enemy8A(void) { Enemy8A97(0); }
static void Enemy97(void) { Enemy8A97(1); }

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

/* C1:9490  Finishes when the animation reaches $0FFF: the cell's saved tile
 * ($7FD000, low 7 bits) goes back into the map. */
static void Type0Finish(void)
{
    uint16_t t = obj_r(0x0C);
    ea_ld(t, 0x0C);
    ea_cmp(t, 0x0FFF);
    if (t != 0x0FFF) { Ret_RTL(); return; }
    uint16_t x = obj_r(0xA8);
    uint16_t v = ram16(0x7FD000 + x) & 0x007F;
    g_cpu->x = x; g_cpu->a = v; ea_ldy(0xA8); SetNZ16(v);
    ram16_set(TileMap + x, v);
    ram16_set(0x7FD000 + x, v);
    Ret_RTL();
}

/* C1:94B1  P1 (object $7E8000) hit by flame ($7E80B4 = 1, state bit 11) and standing
 * in this object's cell 8 pixels above its y: P1 is placed at the cell (C0:EE1C)
 * and the y copied back. */
static void Type0PlacePlayer(void)
{
    Cpu *c = g_cpu;
    uint16_t b = ram8(0x7E80B4);
    c->a = b; SetNZ16(b);
    ea_cmp(b, 1);
    if (b != 1) { Ret_RTL(); return; }
    uint16_t w = ram16(0x7E806E);
    c->a = w; SetNZ16(w); SetFlag(FZ, !(w & 0x0800));
    if (!(w & 0x0800)) { Ret_RTL(); return; }
    uint16_t y = adc16(ram16(0x7E8018), 0xFFF8, 0);
    SetFlag(FC, fc); SetFlag(FV, fv);
    ram16_set(0x4C, y);
    ram16_set(0x4A, ram16(0x7E8010));
    c->a = ram16(0x7E8010); SetNZ16(c->a);
    CallLong(0xC0BFE2);
    uint16_t x = c->x;
    c->a = x; c->y = 0xA8;
    uint16_t a8 = obj_r(0xA8);
    ea_cmp(x, a8);
    if (x != a8) { Ret_RTL(); return; }
    c->a = ram16(0x7E80A8); SetNZ16(c->a);
    CallLong(0xC0EE1C);
    c->a = ram16(0x44); SetNZ16(c->a);
    ram16_set(0x7E8018, ram16(0x44));
    Ret_RTL();
}

/* C1:94F6  The type-0 object's work: picks one of the above by $7E5D70/$7E5D94, or
 * (when $7E5D70 is negative) turns the first live object that is in a state of
 * list C5:D554 into the object it carries (bit 13), placing it at this cell. */
static void Type0Work(void)
{
    Cpu *c = g_cpu;
    uint16_t v70 = ram16(0x7E5D70);
    c->a = v70; SetNZ16(v70);
    if (!(v70 & 0x8000)) {
        uint16_t f0 = obj_r(0xC0);
        ea_ld(f0, 0xC0);
        if (f0 & 0x8000) { CallLong(0xC19490); Ret_RTL(); return; }
        uint16_t v94 = ram16(0x7E5D94);
        c->a = v94; SetNZ16(v94);
        if (v94 & 0x8000) { CallLong(0xC19601); Ret_RTL(); return; }
        CallLong(0xC194B1);
        Ret_RTL();
        return;
    }
    CallLong(0xC194B1);
    ram16_set(0x7E5DD8, 0);
    ram16_set(0x7E5DDA, 0);
    uint16_t n = ram16(0x1A) & 0x0F;
    c->a = n;
    ea_cmp(n, 6);
    if (n >= 6) { Ret_RTL(); return; }
    uint16_t fl = ind8(0x6A, 0xB4);
    c->a = fl; ea_ldy(0xB4);
    ea_cmp(fl, 1);
    if (fl != 1) { Ret_RTL(); return; }
    uint16_t e = ram16(0x7E8404) | 0x0020;
    ram16_set(0x7E8404, e);
    ram8_set(0x7E84B9, 0xC0);
    ram8_set(0x99, 0x7E);
    ram16_set(0x22, 0);
    c->a = (uint16_t)((e & 0xFF00) | 0x7E);
    SetNZ16(0);
    for (;;) {
        uint16_t x = ram16(0x22);
        uint16_t w = ram16(0x7E2620 + x);
        c->x = x; c->a = w; SetNZ16(x);
        ea_cmp(w, 0xFFFF);
        if (w == 0xFFFF) { Ret_RTL(); return; }
        ram16_set(0x97, w);
        uint16_t f = ind16(0x97, 4);
        c->a = f; c->y = 4; SetNZ16(f);
        int hit = 0;
        if (!(f & 0x8000)) goto miss;
        SetFlag(FZ, !(f & 0x2000));
        if (!(f & 0x2000)) goto miss;
        {
            uint16_t k = 0;
            c->x = 0; SetNZ16(0);
            for (;;) {
                uint16_t t = PeekLong16(0xC5D554 + k);
                c->a = t; SetNZ16(t);
                if (t & 0x8000) { hit = 1; break; }
                uint16_t v = ind16(0x97, 0x7E);
                c->y = 0x7E;
                ea_cmp(t, v);
                if (t == v) break;
                k += 2;
                c->x = k; SetNZ16(k);
            }
        }
        if (hit) {
            uint16_t s4 = (ind16(0x97, 4) & 0x1FFF) | 0x0020;
            ind16_set(0x97, 4, s4);
            ind8_set(0x97, 0xB9, 0x80);
            for (uint16_t y = 0xBA, i = 0; i < 0x13; i++, y += 2) ind16_set(0x97, y, 0);
            ind16_set(0x97, 0x46, ind16(0x97, 0x56));
            ind16_set(0x97, 0x48, ind16(0x97, 0x58));
            ind8_set(0x97, 0x43, ind8(0x97, 0x55));
            uint16_t a = ind16(0x97, 0x38);
            ind16_set(0x97, 0xA8, a);
            ind16_set(0x97, 0x4C, a);
            c->a = a; c->x = 0; ea_ldy(0x4C);
            CallLong(0xC0EE1C);
            ind16_set(0x97, 0x10, ram16(0x42));
            ind16_set(0x97, 0x18, ram16(0x44));
            c->a = ram16(0x44); c->y = 0x18; SetNZ16(c->a);
            Ret_RTL();
            return;
        }
    miss:
        {
            uint16_t nv = (uint16_t)(ram16(0x22) + 2);
            ram16_set(0x22, nv);
            SetNZ16(nv);
        }
    }
}

/* C1:947F  Type 0: drift, flash, tile update, then its work. */
static void EnemyType0(void)
{
    CallLong(0xC15643);
    CallLong(0xC0A570);
    CallLong(0xC0BEA6);
    CallLong(0xC194F6);
    Ret_RTL();
}

/* The charge set-up shared by the two directions (C1:9217 vertical, C1:929E horizontal):
 * stop, then velocity words (+$CC.+$CE x, +$DC.+$DE y) for the charge, wait $20,
 * +$C0 bit 7, DP $40 = the cell step, animation and direction by its sign. */
static void ChargeStart(int horiz)
{
    CallLong(0xC08D52);
    CallLong(0xC08D3A);
    CallLong(0xC163E8);
    obj_w(horiz ? 0xCC : 0xDC, 1);
    obj_w(horiz ? 0xCE : 0xDE, 0x8000);
    obj_w(horiz ? 0xDC : 0xCC, 0);
    obj_w(horiz ? 0xDE : 0xCE, 0);
    obj_w(0xCA, 0x20);
    obj_w(0xC0, obj_r(0xC0) | 0x0080);
    obj_w(0x68, obj_r(0x68) & 0x7FFF);
    obj_w(0x50, 1);
    obj_w(0x4A, ram16(0x40));
    obj_w(0x00, obj_r(0x00) & 0xFFFC);
    obj_w(0x6A, horiz ? 0x0A : 0x0C);
    obj_w(0x6C, horiz ? 1 : 4);
    if (ram16(0x40) & 0x8000) {
        obj_w(0x00, obj_r(0x00) | (horiz ? 1 : 2));
        obj_w(0x6A, horiz ? 0x0E : 0x08);
        obj_w(0x6C, horiz ? 2 : 8);
    }
    g_cpu->y = 0x6C;
    if (ram16(0x40) & 0x8000) g_cpu->a = horiz ? 2 : 8;
    else g_cpu->a = ram16(0x40);
    SetNZ16(g_cpu->a);
    Ret_RTL();
}
static void ChargeVert(void) { ChargeStart(0); }
static void ChargeHoriz(void) { ChargeStart(1); }

/* C1:91D3  P1 in the same row/column within sight: sets up the charge; carry = charge. */
static void ChargeSight(void)
{
    Cpu *c = g_cpu;
    uint16_t a = ram16(0x7E8018) & 0x01F8;
    ram16_set(0x40, a);
    uint16_t b = obj_r(0x18) & 0x01F8;
    c->a = b; c->y = 0x18;
    ea_cmp(b, a);
    if (b == a) {
        CallLong(0xC193D2);
        if (!GetFlag(FC)) { SetFlag(FC, 0); Ret_RTL(); return; }
        CallLong(0xC1929E);
        SetFlag(FC, 1);
        Ret_RTL();
        return;
    }
    a = ram16(0x7E8010) & 0x01F8;
    ram16_set(0x40, a);
    b = obj_r(0x10) & 0x01F8;
    c->a = b; c->y = 0x10;
    ea_cmp(b, a);
    if (b != a) { SetFlag(FC, 0); Ret_RTL(); return; }
    CallLong(0xC19325);
    if (!GetFlag(FC)) { SetFlag(FC, 0); Ret_RTL(); return; }
    CallLong(0xC19217);
    SetFlag(FC, 1);
    Ret_RTL();
}

/* C1:9178  Type 1 walking: like EnemyMoveStep but at each cell centre looks for P1
 * (C1:91D3) and charges, else continues; stops at walls, wait $20. */
static void ChargeCheck(void)
{
    Cpu *c = g_cpu;
    CallLong(0xC177AD);
    uint16_t tc = obj_r(0x4C);
    uint16_t tile = ram16(TileMap + tc);
    c->x = tc; c->a = tile; c->y = 0x4C;
    ea_cmp(tile, 0x43);
    if (tile != 0x43) SetFlag(FZ, !(tile & 0x80));
    if (!(tile == 0x43 || (tile & 0x80))) {
        uint16_t a8 = obj_r(0xA8);
        c->a = a8; c->y = 0x4C;
        ea_cmp(a8, tc);
        if (a8 != tc) { Ret_RTL(); return; }
        {
            uint16_t v46 = obj_r(0x46), xi = (uint16_t)(v46 << 1), tv = PeekLong16(0xC5D900 + xi);
            ram16_set(0x52, tv);
            c->a = tv; c->x = xi; c->y = 0x46; SetNZ16(tv); SetFlag(FC, (v46 >> 15) & 1);
        }
        CallLong(0xC19BFB);
        if (!GetFlag(FC)) { Ret_RTL(); return; }
        CallLong(0xC191D3);
        if (GetFlag(FC)) { Ret_RTL(); return; }
        CallLong(0xC163BB);
        if (!GetFlag(FC)) { Ret_RTL(); return; }
    }
    obj_w(0x4E, 0x20);
    c->a = 0x20; ea_ldy(0x4E); SetNZ16(0x20);
    CallLong(0xC18074);
    {
        uint16_t f = obj_r(0xC0) & 0x7FFF;
        obj_w(0xC0, f);
        c->a = f; c->y = 0xC0; SetNZ16(f);
    }
    Ret_RTL();
}

/* C1:9128  Type 1 charging: wait +$CA frames (carry as left), then the charge velocity
 * from +$CC..$DE is applied (+$C0 bit 6) and the move goes on. */
static void ChargeStep(void)
{
    Cpu *c = g_cpu;
    uint16_t f = obj_r(0xC0);
    ea_ldbit(f, 0xC0, 0x0040);
    if (!(f & 0x0040)) {
        uint16_t w = obj_r(0xCA);
        ea_ld(w, 0xCA);
        if (w != 0) {
            w--;
            c->a = w; SetNZ16(w);
            if (w != 0) { obj_w(0xCA, w); Ret_RTL(); return; }
        }
        obj_w(0x14, obj_r(0xCC));
        obj_w(0x16, obj_r(0xCE));
        obj_w(0x1C, obj_r(0xDC));
        obj_w(0x1E, obj_r(0xDE));
        c->a = obj_r(0xDE); ea_ldy(0x1E);
        f = obj_r(0xC0) | 0x0040;
        obj_w(0xC0, f);
        ea_ld(f, 0xC0);
    }
    CallLong(0xC16366);
    Ret_RTL();
}

/* C1:90D2  Type 1: a walker that charges at P1 when it sees it in line (range 6). */
static void EnemyType1(void)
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
        ea_ld(f, 0xC0);
        CallLong(0xC163F6);
    }
    f = obj_r(0xC0);
    ea_ldbit(f, 0xC0, 0x8000);
    if (f & 0x8000) {
        SetFlag(FZ, !(f & 0x0080));
        if (f & 0x0080) { CallLong(0xC19128); Ret_RTL(); return; }
        ram16_set(0x7E5D96, 6);
        ram16_set(0x7E5D98, 0);
        c->a = 0; SetNZ16(0);
        CallLong(0xC19178);
        Ret_RTL();
        return;
    }
    CallLong(0xC16571);
    CallLong(0xC16466);
    if (!GetFlag(FC)) CallLong(0xC163F6);
    Ret_RTL();
}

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

/* C1:9661  Carry set when P1 stands (within 8 pixels) on this object's cell: P1 is
 * grabbed (+$C0 bit 14, P1 state $7E8060 bit 15, $7E8062 = this object, P1 stopped
 * at the object's position, state $7E800C = $0FFF...). */
static void PlayerGrab(void)
{
    Cpu *c = g_cpu;
    uint16_t a8 = obj_r(0xA8), p = ram16(0x7E80A8);
    c->a = a8; c->y = 0xA8;
    ea_cmp(a8, p);
    if (a8 != p) { SetFlag(FC, 0); Ret_RTL(); return; }
    uint16_t d = sbc16(obj_r(0x10), ram16(0x7E8010), 1);
    SetFlag(FV, fv);
    if (d & 0x8000) d = (uint16_t)(~d + 1);
    c->a = d; c->y = 0x10;
    ea_cmp(d, 8);
    if (d >= 8) { SetFlag(FC, 0); Ret_RTL(); return; }
    d = sbc16(obj_r(0x18), ram16(0x7E8018), 1);
    SetFlag(FV, fv);
    if (d & 0x8000) d = (uint16_t)(~d + 1);
    c->a = d; c->y = 0x18;
    ea_cmp(d, 8);
    if (d >= 8) { SetFlag(FC, 0); Ret_RTL(); return; }
    obj_w(0xC0, obj_r(0xC0) | 0x4000);
    ram16_set(0x7E8060, ram16(0x7E8060) | 0x8000);
    ram16_set(0x7E8062, ram16(0x6A));
    ram16_set(0x7E8010, obj_r(0x10));
    ram16_set(0x7E8018, obj_r(0x18));
    ram16_set(0x7E8050, 8);
    ram16_set(0x7E800E, (ram16(0x7E800E) | 0x3000) & 0x3FFF);
    ram16_set(0x7E800C, 0x0FFF);
    ram16_set(0x7E806E, 0);
    ram16_set(0x7E8014, 0); ram16_set(0x7E8016, 0);
    ram16_set(0x7E801C, 0); ram16_set(0x7E801E, 0);
    c->a = 0; c->y = 0x18; SetNZ16(0);
    SetFlag(FC, 1);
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

/* C1:A4FE  Types 32/33 (jump pad $E0 / $A0): P1 on it and not busy is launched. */
static void JumpPad(void)
{
    Cpu *c = g_cpu;
    CallLong(0xC0A380);
    CallLong(0xC15643);
    CallLong(0xC0BEA6);
    uint16_t f = obj_r(0xC0);
    ea_ld(f, 0xC0);
    if (f & 0x8000) { CallLong(0xC1A585); Ret_RTL(); return; }
    SetFlag(FZ, !(f & 1));
    if (f & 1) {
        uint16_t v = obj_r(0xC2);
        ea_ld(v, 0xC2);
        if (v != 0) {
            v--;
            c->a = v; SetNZ16(v);
            if (v != 0) { obj_w(0xC2, v); Ret_RTL(); return; }
        }
        CallLong(0xC1A603);
        Ret_RTL();
        return;
    }
    uint16_t s = ram16(0x7E8052);
    c->a = s; SetNZ16(s); SetFlag(FZ, !(s & 0x0803));
    if (s & 0x0803) { Ret_RTL(); return; }
    CallLong(0xC19661);
    if (!GetFlag(FC)) { Ret_RTL(); return; }
    ram16_set(0x7E8018, ram16(0x7E8018) - 1);
    obj_w(0xC0, obj_r(0xC0) | 1);
    ram16_set(0x7E8002, ram16(0x7E8002) | 0x8000);
    ram16_set(0x7E8052, ram16(0x7E8052) | 0x0801);
    ram16_set(0x7E8060, ram16(0x7E8060) & 0x7FFF);
    obj_w(0xC2, 0x24);
    obj_w(0x6A, 2);
    c->a = 2; ea_ldy(0x6A);
    CallLong(0xC19C53);
    Ret_RTL();
}

#define HOOKS_ENEMIES_A \
    { 0xC1892D, "EnemyResetAI",      EnemyResetAI,      FM | FX, 0, 0 }, \
    { 0xC18A09, "EnemyAttackStart",  EnemyAttackStart,  FM | FX, 0, 0 }, \
    { 0xC188D4, "EnemyBlastWait",    EnemyBlastWait,    FM | FX, 0, 0 }, \
    { 0xC18962, "EnemySpawnBlast",   EnemySpawnBlast,   FM | FX, 0, 0 }, \
    { 0xC18777, "Enemy89Attack",     Enemy89Attack,     FM | FX, 0, 0 }, \
    { 0xC18890, "Enemy88Attack",     Enemy88Attack,     FM | FX, 0, 0 }, \
    { 0xC18A48, "ChaseFaceDir",      ChaseFaceDir,      FM | FX, 0, 0 }, \
    { 0xC18843, "ChaseUpdate",       ChaseUpdate,       FM | FX, 0, 0 }, \
    { 0xC186EB, "Enemy89",           Enemy89,           FM | FX, 0, 0 }, \
    { 0xC187BB, "Enemy88",           Enemy88,           FM | FX, 0, 0 }, \
    { 0xC18A8F, "Enemy85",           Enemy85,           FM | FX, 0, 0 }, \
    { 0xC18B35, "Enemy82",           Enemy82,           FM | FX, 0, 0 }, \
    { 0xC16698, "Enemy86Wait",       Enemy86Wait,       FM | FX, 0, 0 }, \
    { 0xC166B1, "Enemy86Move",       Enemy86Move,       FM | FX, 0, 0 }, \
    { 0xC16751, "Enemy86PickDir",    Enemy86PickDir,    FM | FX, 0, 0 }, \
    { 0xC1664B, "Enemy86",           Enemy86,           FM | FX, 0, 0 }, \
    { 0xC1CDB2, "Enemy87DropBlock",  Enemy87DropBlock,  FM | FX, 0, 0 }, \
    { 0xC1CD70, "Enemy87",           Enemy87,           FM | FX, 0, 0 }, \
    { 0xC1B937, "Enemy97SwitchMode", Enemy97SwitchMode, FM | FX, 0, 0 }, \
    { 0xC1B9D1, "Enemy8ASwitchMode", Enemy8ASwitchMode, FM | FX, 0, 0 }, \
    { 0xC1B85A, "Enemy8A",           Enemy8A,           FM | FX, 0, 0 }, \
    { 0xC1B81B, "Enemy97",           Enemy97,           FM | FX, 0, 0 }, \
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
    { 0xC19490, "Type0Finish",       Type0Finish,       FM | FX, 0, 0 }, \
    { 0xC194B1, "Type0PlacePlayer",  Type0PlacePlayer,  FM | FX, 0, 0 }, \
    { 0xC194F6, "Type0Work",         Type0Work,         FM | FX, 0, 0 }, \
    { 0xC1947F, "EnemyType0",        EnemyType0,        FM | FX, 0, 0 }, \
    { 0xC1937D, "SightScanVert",     Enemy_SightColumn, FM | FX, 0, 0 }, \
    { 0xC1942A, "SightScanHoriz",    Enemy_SightRow,    FM | FX, 0, 0 }, \
    { 0xC193D2, "SightScanHorizTarget", Enemy_SightRowTarget, FM | FX, 0, 0 }, \
    { 0xC19325, "SightScanVertTarget", Enemy_SightColumnTarget, FM | FX, 0, 0 }, \
    { 0xC18AF9, "SeesP1",            Enemy_SeesPlayer,  FM | FX, 0, 0 }, \
    { 0xC18AEB, "SeesP1XRay",        Enemy_SeesPlayerXRay, FM | FX, 0, 0 }, \
    { 0xC1906D, "ChaseDirToP1",      Enemy_AimAtPlayer, FM | FX, 0, 0 }, \
    { 0xC19217, "ChargeVert",        ChargeVert,        FM | FX, 0, 0 }, \
    { 0xC1929E, "ChargeHoriz",       ChargeHoriz,       FM | FX, 0, 0 }, \
    { 0xC191D3, "ChargeSight",       ChargeSight,       FM | FX, 0, 0 }, \
    { 0xC19178, "ChargeCheck",       ChargeCheck,       FM | FX, 0, 0 }, \
    { 0xC19128, "ChargeStep",        ChargeStep,        FM | FX, 0, 0 }, \
    { 0xC190D2, "EnemyType1",        EnemyType1,        FM | FX, 0, 0 }, \
    { 0xC19C53, "ObjAnimRestart",    ObjAnimRestart,    FM | FX, 0, 0 }, \
    { 0xC19C2C, "Type26Stop",        Type26Stop,        FM | FX, 0, 0 }, \
    { 0xC19661, "PlayerGrab",        PlayerGrab,        FM | FX, 0, 0 }, \
    { 0xC199E5, "Type26Anim",        Type26Anim,        FM | FX, 0, 0 }, \
    { 0xC1991F, "Type26Carry",       Type26Carry,       FM | FX, 0, 0 }, \
    { 0xC19954, "Type26Grab",        Type26Grab,        FM | FX, 0, 0 }, \
    { 0xC1989E, "EnemyType26",       EnemyType26,       FM | FX, 0, 0 }, \
    { 0xC1A4FE, "JumpPad",           JumpPad,           FM | FX, 0, 0 },
