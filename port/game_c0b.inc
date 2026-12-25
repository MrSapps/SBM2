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

/* ===== round 3 ===== */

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

/* C0:F815 asks C0:150B (core.cpp) for its copy: $6A/$6B VRAM, $6D-$6F source, $40/$41 length (8-bit A). */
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
static void DmaSetupF815(void)
{
    CallLong(0xC0F840);
    CallLong(0xC0F7EE);
    dma150b(0, 0x58, 0, 0xA0, 0x7F, 0, 8);
    Ret_RTL();
}
static void seq_run(const uint32_t *s, int n) { for (int i = 0; i < n; i++) CallLong(s[i]); Ret_RTL(); }
/* C0:F601, F1E0, E303, F3E4: plain call sequences of stage setup. */
static void SetupMaps76(void) { static const uint32_t s[] = { 0xC0F672, 0xC0F6E5, 0xC0F64D }; seq_run(s, 3); }
static void SetupCellBitmaps(void) { static const uint32_t s[] = { 0xC0F23B, 0xC0F05B, 0xC0F1F5, 0xC0F2F5, 0xC0F314 }; seq_run(s, 5); }
static void StageSetupAll(void)
{
    static const uint32_t s[] = { 0xC0F36F, 0xC0F3C2, 0xC0F8B3, 0xC0F815, 0xC0F601, 0xC0F5D3,
                                  0xC0F5AF, 0xC0F50D, 0xC0F5AF, 0xC01CEA, 0xC0F428, 0xC0F4A1 };
    seq_run(s, 12);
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
static inline void L_push(int w, uint16_t v) { if (w == 16) Push8(v >> 8); Push8((uint8_t)v); }
static inline uint16_t L_pull(int w) { uint16_t v = Pull8(); if (w == 16) v |= (uint16_t)Pull8() << 8; return v; }
static inline void L_pla(int w) { uint16_t v = L_pull(w); L_acc(w, v); L_nz(w, v); }
static inline void L_plx(int w) { uint16_t v = L_pull(w); g_cpu->x = v; L_nz(w, v); }
static inline void L_ply(int w) { uint16_t v = L_pull(w); g_cpu->y = v; L_nz(w, v); }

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
    { 0xC0FD42, "L_C0FD42", L_C0FD42, FM | FX, 0, NO_SHADOW }, \
    { 0xC0FD46, "L_C0FD42@FD46", L_C0FD42, 0, 0, NO_SHADOW }, \
    { 0xC0FD4A, "L_C0FD42@FD4A", L_C0FD42, 0, 0, NO_SHADOW }, \
    { 0xC0FD57, "L_C0FD42@FD57", L_C0FD42, 0, 0, NO_SHADOW }, \
    { 0xC0FD6A, "L_C0FD42@FD6A", L_C0FD42, 0, 0, NO_SHADOW }, \
    { 0xC0FB11, "StageWaitB", StageWaitPrologue, 0, 0, NO_SHADOW }, \
    { 0xC0FC95, "StageWaitA", StageWaitPrologue, 0, 0, NO_SHADOW }, \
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
    { 0xC0CBCC, "L_C0CBCC", L_C0CBCC, FM | FX, 0, 0 }, \
    { 0xC0CE59, "L_C0CE59", L_C0CE59, FM | FX, 0, 0 }, \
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
    { 0xC0CA26, "L_C0CA26", L_C0CA26, FM | FX, 0, 0 }, \
    { 0xC0CA75, "L_C0CA75", L_C0CA75, FM | FX, 0, 0 }, \
    { 0xC0CE91, "L_C0CE91", L_C0CE91, FM | FX, 0, 0 }, \
    { 0xC0CF7C, "L_C0CF7C", L_C0CF7C, FM | FX, 0, 0 }, \
    { 0xC0CFC2, "L_C0CFC2", L_C0CFC2, FM | FX, 0, 0 }, \
    { 0xC0D008, "L_C0D008", L_C0D008, FM | FX, 0, 0 }, \
    { 0xC0D04E, "L_C0D04E", L_C0D04E, FM | FX, 0, 0 }, \
    { 0xC0F05B, "L_C0F05B", L_C0F05B, FM | FX, 0, 0 }, \
    { 0xC0F23B, "L_C0F23B", L_C0F23B, FM | FX, 0, 0 }, \
    { 0xC0F36F, "L_C0F36F", L_C0F36F, FM | FX, 0, 0 }, \
    { 0xC0F3C2, "L_C0F3C2", L_C0F3C2, FX, 0, 0 }, \
    { 0xC0F50D, "L_C0F50D", L_C0F50D, FM | FX, 0, 0 }, \
    { 0xC0F7EE, "L_C0F7EE", L_C0F7EE, FM | FX, 0, 0 }, \
    { 0xC0FBD1, "L_C0FBD1", L_C0FBD1, FX, 0, 0 }, \
    { 0xC0FD7C, "L_C0FD7C", L_C0FD7C, FM | FX, 0, 0 }, \
    { 0xC0CD53, "ObjFollowRoute", ObjFollowRoute, FM | FX, 0, 0 }, \
    { 0xC0F815, "DmaSetupF815", DmaSetupF815, FM | FX, 0, 0 }, \
    { 0xC0F601, "SetupMaps76", SetupMaps76, FM | FX, 0, 0 }, \
    { 0xC0F1E0, "SetupCellBitmaps", SetupCellBitmaps, FM | FX, 0, 0 }, \
    { 0xC0F3E4, "StageSetupAll", StageSetupAll, FM | FX, 0, IGN_REGS | IGN_C | IGN_V }, \
    { 0xC0F5D3, "ScrollDefaults", ScrollDefaults, FM | FX, 0, 0 }, \
    { 0xC0C9A8, "ObjBlastReact2",  ObjBlastReact2,  FM | FX, 0, 0 }, \
    { 0xC0FE20, "NmiStageUploads", NmiStageUploads, FM | FX, 0, 0 }, \

/* Hooks that are written but not yet exact in A/X/Y/flags at every exit (forced check
 * shows a difference): kept out of the table so the interpreter runs them. */
#define HOOKS_C0B_OFF \
    { 0xC0F50D, "BattleCellRestoreRandom", BattleCellRestoreRandom, FM | FX, 0, 0 }, \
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
    { 0xC0CE91, "ObjChaseTarget", ObjChaseTarget, FM | FX, 0, 0 }, \
    { 0xC0CDF1, "ObjAheadTurn", ObjAheadTurn, FM | FX, 0, 0 }, \
    { 0xC0CA26, "PickVertical", PickVertical, FM | FX, 0, 0 }, \
    { 0xC0CA75, "PickHorizontal", PickHorizontal, FM | FX, 0, 0 }, \
    { 0xC0CAC4, "EscapeMoveCAC4", EscapeMoveCAC4, FM | FX, 0, 0 }, \
    { 0xC0CB06, "EscapeMoveCB06", EscapeMoveCB06, FM | FX, 0, 0 }, \
    { 0xC0CB48, "EscapeMoveCB48", EscapeMoveCB48, FM | FX, 0, 0 }, \
    { 0xC0CB8A, "EscapeMoveCB8A", EscapeMoveCB8A, FM | FX, 0, 0 }, \
    { 0xC0F05B, "CellMapsAll", CellMapsAll, FM | FX, 0, 0 }, \
    { 0xC0CE32, "ObjWalkerUpkeep", ObjWalkerUpkeep, FM | FX, 0, 0 }, \
    { 0xC0F23B, "DecodeStageRows", DecodeStageRows, FM | FX, 0, 0 }, \
    { 0xC0F36F, "LoadStageHeader", LoadStageHeader, FM | FX, 0, 0 }, \
    { 0xC0DDF7, "CellRestore_c0b", CellRestore_c0b, FM | FX, 0, 0 }, \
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
    { 0xC0F3C2, "CopyHeader70", CopyHeader70, FM | FX, 0, 0 }, \
    { 0xC0F7EE, "SetupRunPtrs", SetupRunPtrs, FM | FX, 0, 0 }, \
    /* end */
static const Hook c0b_disabled[] __attribute__((unused)) = { HOOKS_C0B_OFF };
