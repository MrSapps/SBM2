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

/* C0:CCE6 (tail of CCCC and of the near-player checks)  Not exact, kept in the interpreter. */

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
static inline void L_adc(int w, uint16_t v)
{
    uint32_t a = L_a(w), mask = w == 8 ? 0xFF : 0xFFFF, sign = w == 8 ? 0x80 : 0x8000;
    uint32_t s = a + (v & mask) + (g_cpu->p & FC ? 1 : 0);
    uint32_t r = s & mask;
    SetFlag(FC, s > mask);
    SetFlag(FV, (~(a ^ v) & (a ^ r)) & sign);
    L_acc(w, r); L_nz(w, r);
}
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
    { 0xC0F05B, "L_C0F05B", L_C0F05B, FM | FX, 0, 0 }, \
    { 0xC0F23B, "L_C0F23B", L_C0F23B, FM | FX, 0, 0 }, \
    { 0xC0F36F, "L_C0F36F", L_C0F36F, FM | FX, 0, 0 }, \
    { 0xC0F3C2, "L_C0F3C2", L_C0F3C2, FX, 0, 0 }, \
    { 0xC0F50D, "L_C0F50D", L_C0F50D, FM | FX, 0, 0 }, \
    { 0xC0F7EE, "L_C0F7EE", L_C0F7EE, FM | FX, 0, 0 }, \
    { 0xC0FBD1, "L_C0FBD1", L_C0FBD1, FX, 0, 0 }, \
    { 0xC0FD7C, "L_C0FD7C", L_C0FD7C, FM | FX, 0, 0 }, \
    { 0xC0F815, "DmaSetupF815", DmaSetupF815, FM | FX, 0, 0 }, \
    { 0xC0F601, "SetupMaps76", SetupMaps76, FM | FX, 0, 0 }, \
    { 0xC0F1E0, "SetupCellBitmaps", SetupCellBitmaps, FM | FX, 0, 0 }, \
    { 0xC0F3E4, "StageSetupAll", StageSetupAll, FM | FX, 0, IGN_REGS | IGN_C | IGN_V }, \
    { 0xC0F5D3, "ScrollDefaults", ScrollDefaults, FM | FX, 0, 0 }, \
    { 0xC0FE20, "NmiStageUploads", NmiStageUploads, FM | FX, 0, 0 }, \

/* Hooks that are written but not yet exact in A/X/Y/flags at every exit (forced check
 * shows a difference): kept out of the table so the interpreter runs them. */
#define HOOKS_C0B_OFF \
    { 0xC0F50D, "BattleCellRestoreRandom", BattleCellRestoreRandom, FM | FX, 0, 0 }, \
    { 0xC0FDEF, "NmiBattleUploads", NmiBattleUploads, FM | FX, 0, 0 }, \
    { 0xC0F05B, "CellMapsAll", CellMapsAll, FM | FX, 0, 0 }, \
    { 0xC0F23B, "DecodeStageRows", DecodeStageRows, FM | FX, 0, 0 }, \
    { 0xC0F36F, "LoadStageHeader", LoadStageHeader, FM | FX, 0, 0 }, \
    { 0xC0DDF7, "CellRestore_c0b", CellRestore_c0b, FM | FX, 0, 0 }, \
    { 0xC0F3C2, "CopyHeader70", CopyHeader70, FM | FX, 0, 0 }, \
    { 0xC0F7EE, "SetupRunPtrs", SetupRunPtrs, FM | FX, 0, 0 }, \
    /* end */
static const Hook c0b_disabled[] __attribute__((unused)) = { HOOKS_C0B_OFF };
