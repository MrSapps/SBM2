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
    { 0xC16B4D, "EnemyResetHunt",  Enemy_ResetHunt,  FM | FX, 0, 0 }, \
    { 0xC167FD, "EnemyIntroTick",   Enemy_IntroTick,   FM | FX, 0, 0 }, \
    { 0xC16BF4, "EnemyLookForBorder", Enemy_LookForBorder,  FM | FX, 0, 0 }, \
    { 0xC16CDE, "EnemyLinger", Enemy_Linger, FM | FX, 0, 0 }, \
    { 0xC16D96, "EnemyLiftContact", Enemy_LiftContact, FM | FX, 0, 0 }, \
    { 0xC16B90, "EnemyLifter",       Enemy_UpdateLifter,       FM | FX, 0, 0 }, \
    { 0xC16D3C, "EnemyJuggler",      Enemy_UpdateJuggler,       FM | FX, 0, 0 }, \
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
