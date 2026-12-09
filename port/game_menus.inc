/* Routines translated by the menus work item (see docs/port-parallel.md).
 * Functions first, then a macro listing the hook table entries, e.g.
 *   #define HOOKS_MENUS \
 *     { 0xC1xxxx, "Name", Name, FM | FX, 0, IGN_REGS },
 * Included by game.c after the shared helpers, so obj_r/obj_w/ppu_w/adc16 ... are visible. */

/* --- helpers (menus) --- */
static void mn_push16(uint16_t v) { Push8(v >> 8); Push8(v & 0xFF); }
static uint16_t mn_pull16(void) { uint16_t lo = Pull8(); return lo | (uint16_t)Pull8() << 8; }
/* DB-relative absolute (lda.w / sta.w) accesses */
static uint32_t mn_db(uint16_t off) { return ((uint32_t)g_cpu->db << 16) | off; }
static uint8_t mn_r8(uint16_t off) { return ReadLong8(mn_db(off)); }
static uint16_t mn_r16(uint16_t off) { return ReadLong16(mn_db(off)); }
static void mn_w8(uint16_t off, uint8_t v) { WriteLong8(mn_db(off), v); }
static void mn_w16(uint16_t off, uint16_t v) { WriteLong16(mn_db(off), v); }

/* CC:03E1  jml [$6A]: jumps to the 24-bit address in the pointer at $6A. */
static void JumpThroughPtr(void)
{
    JumpLong(ram16(0x6A) | (uint32_t)ram8(0x6C) << 16);
}

/* Adds the signed 16-bit value $40 to the 24-bit fixed-point value at
 * $7F0010,x (fraction word at base+0, whole byte at base+2) or $7F0013,x;
 * the carry out of / borrow into the fraction moves the whole byte by 1. */
static void mn_fixadd(uint32_t base)
{
    Cpu *c = g_cpu;
    SetM8(0);
    uint16_t d = ram16(0x40), x = c->x;
    uint16_t sum = adc16(d, ram16(base + x), 0);
    ram16_set(base + x, sum);
    if (!(d & 0x8000) ? fc : !fc) {
        uint8_t b = ram8(base + 2 + x) + ((d & 0x8000) ? -1 : 1);
        ram8_set(base + 2 + x, b);
        c->a = (sum & 0xFF00) | b;
        SetNZ8(b);
    } else {
        c->a = sum;
        SetNZ16(sum);
    }
    store_cv();
    Ret_RTL();
}

/* CC:7E88  $7F0010,x += $40 (signed), whole byte at $7F0012,x follows. */
static void FixAddX(void) { mn_fixadd(0x7F0010); }
/* CC:7ED3  the same on $7F0013,x (whole byte $7F0015,x). */
static void FixAddY(void) { mn_fixadd(0x7F0013); }
/* CC:7E75  Negates $40 first when bit 7 of $7F001F,x is set, then FixAddX. */
static void FixAddXFlip(void)
{
    if (ram8(0x7F001F + g_cpu->x) & 0x80) ram16_set(0x40, -ram16(0x40));
    mn_fixadd(0x7F0010);
}

/* CC:72C0  Starts an animation record at $7F0000,x from the script at [$6A]:
 * +$B = first byte, +$C = 0, +8/+9/+A = pointer $6A+1 (bank $6C), +$D =
 * byte 3 of that pointer. */
static void AnimStart(void)
{
    Cpu *c = g_cpu;
    uint16_t x = c->x;
    SetM8(1);
    uint8_t v = ind8(0x6A, 0);
    ram8_set(0x7F000B + x, v);
    ram8_set(0x7F000C + x, 0);
    uint16_t p = ram16(0x6A) + 1;
    ram16_set(0x6A, p);
    ram16_set(0x7F0008 + x, p);
    ram8_set(0x7F000A + x, ram8(0x6C));
    v = ind8(0x6A, 3);
    ram8_set(0x7F000D + x, v);
    c->a = (p & 0xFF00) | v;   /* A = $6A (word), then the low byte reloaded */
    c->y = 3;
    SetNZ8(v);
    Ret_RTL();
}

static uint8_t mn_adc8(uint8_t a, uint8_t b, int carry)
{
    uint16_t r = (uint16_t)a + b + carry;
    fc = r > 0xFF;
    fv = (~(a ^ b) & (a ^ r) & 0x80) != 0;
    return r;
}
static uint16_t mn_sext(uint16_t v)   /* ora #$FF00; bit #$80; bne; and #$FF */
{
    v |= 0xFF00;
    if (!(v & 0x80)) v &= 0xFF;
    return v;
}

/* CC:E4BE  Draws one frame of the animated sprite object at direct-page
 * offset X (script pointer +8..+A, frame count +B, frame index +C, timer +D,
 * palette/flip +E, position +$11/+$14, +$1D/+$1E attribute bits): every
 * 4-byte piece of the current frame (count at [$6D]) takes the next free OAM
 * slot (cursor $1C8A, a free entry is $E0FF) and writes x, y, tile and
 * attributes plus the high-table bits (CC:75CB/75DB). Then the timer counts
 * down; at 0 the frame index advances (carry set on wrap to 0) and the next
 * frame's timer is loaded. */
static void ObjSpriteDraw(void)
{
    Cpu *c = g_cpu;
    const uint16_t x = c->x;
    uint16_t A = c->a, y;
    uint8_t a;
    SetM8(1);
    ram8_set(0x75, 0x7E);
    a = ram8(x + 0x0C) << 2;
    a = mn_adc8(a, ram8(x + 8), 0);
    ram8_set(0x6A, a);
    a = mn_adc8(0, ram8(x + 9), fc);
    ram8_set(0x6B, a);
    ram8_set(0x6C, ram8(x + 0x0A));
    ram8_set(0x6D, ind8(0x6A, 0));
    ram8_set(0x6E, ind8(0x6A, 1));
    a = ind8(0x6A, 2);
    ram8_set(0x6F, a);
    y = 2;
    A = (A & 0xFF00) | a;
    a = ind8(0x6D, 0);
    A = (A & 0xFF00) | a;
    if (a != 0) {
        ram8_set(0x4C, a);
        ram16_set(0x6D, ram16(0x6D) + 1);
        do {
            int found = 0;
            for (;;) {
                A = ram16(0x1C8B);
                ram16_set(0x70, ram16(0x1C8A));
                ram16_set(0x71, A);
                A = ind16(0x70, 0);
                if (A == 0xE0FF) { found = 1; break; }
                A = adc16(ram16(0x1C8A), 4, 0);
                cmp16(A, 0x2400);
                if (A >= 0x2400) break;
                ram16_set(0x1C8A, A);
            }
            if (found) {
                uint16_t v = mn_sext(ind16(0x6D, 0));
                A = adc16(v, ram16(x + 0x11), 0);
                ram16_set(0x46, A);
                ind8_set(0x70, 0, A & 0xFF);
                ram8_set(0x70, ram8(0x70) + 1);
                a = ram8(0x47) & 1;
                A = (A & 0xFF00) | a;
                ram8_set(0x4D, a);
                y = 1;
                v = mn_sext(ind16(0x6D, 1));
                A = adc16(v, ram16(x + 0x14), 0);
                ram16_set(0x46, A);
                A = adc16(A, 0x20, 0);
                if (A & 0xFF00) {
                    ram8_set(0x46, 0xE0);
                    A = (A & 0xFF00) | 0xE0;
                }
                a = ram8(0x46);
                A = (A & 0xFF00) | a;
                ind8_set(0x70, 0, a);
                ram8_set(0x70, ram8(0x70) + 1);
                y = 2;
                a = ram8(x + 0x1D) << 4;
                a = mn_adc8(a, ind8(0x6D, y), 0);
                A = (A & 0xFF00) | a;
                ind8_set(0x70, 0, a);
                ram8_set(0x70, ram8(0x70) + 1);
                y = 3;
                uint8_t at = ind8(0x6D, y) & 0xCF;
                ind8_set(0x70, 0, at);
                at |= ram8(x + 0x0E) & 0x30;
                ind8_set(0x70, 0, at);
                at |= ram8(x + 0x1E) & 0x0E;
                ind8_set(0x70, 0, at);
                a = ind8(0x6D, y) & 0x20;
                A = (A & 0xFF00) | a;
                if (a) {
                    ram8_set(0x4D, ram8(0x4D) + 1);
                    ram8_set(0x4D, ram8(0x4D) + 1);
                }
                a = ram8(x + 0x1D);
                A = (A & 0xFF00) | a;
                if (a & 0x10) {
                    a = ind8(0x70, 0) | 1;
                    ind8_set(0x70, 0, a);
                    A = (A & 0xFF00) | a;
                }
                A = adc16((ram16(0x1C8A) & 0x1F0) >> 4, 0x2400, 0);
                ram16_set(0x73, A);
                A = ram16(0x4D) & 3;
                ram16_set(0x40, A);
                A = adc16(ram16(0x1C8A) & 0x0C, A, 0);
                mn_push16(x);
                uint16_t xi = A;
                a = (PeekLong8(0xCC75CB + xi) & ind8(0x73, 0)) | PeekLong8(0xCC75DB + xi);
                A = (A & 0xFF00) | a;
                ind8_set(0x73, 0, a);
                ram8_set(0x70, ram8(0x70) + 1);
                (void)mn_pull16();
                A = adc16(ram16(0x1C8A), 4, 0);
                cmp16(A, 0x2400);
                if (A < 0x2400) ram16_set(0x1C8A, A);
            }
            A = adc16(ram16(0x6D), 4, 0);
            ram16_set(0x6D, A);
            ram8_set(0x4C, ram8(0x4C) - 1);
        } while (ram8(0x4C) != 0);
    }
    /* E608: frame timer */
    a = ram8(x + 0x0D) - 1;
    A = (A & 0xFF00) | a;
    c->y = y;
    c->a = A;
    if (a != 0) {
        ram8_set(x + 0x0D, a);
        SetNZ8(a);
        SetFlag(FC, 0);
        SetFlag(FV, fv);
        Ret_RTL();
        return;
    }
    a = ram8(x + 0x0C) + 1;
    cmp8(a, ram8(x + 0x0B));
    if (fc) {
        ram8_set(x + 0x0C, 0);
        ram8_set(0x6A, ram8(x + 8));
        ram8_set(0x6B, ram8(x + 9));
        ram8_set(0x6C, ram8(x + 0x0A));
        a = ind8(0x6A, 3);
        ram8_set(x + 0x0D, a);
        c->y = 3;
        c->a = (A & 0xFF00) | a;
        SetNZ8(a);
        SetFlag(FC, 1);
        SetFlag(FV, fv);
        Ret_RTL();
        return;
    }
    ram8_set(x + 0x0C, a);
    uint8_t lo = mn_adc8(a << 2, ram8(x + 8), 0);
    ram8_set(0x6A, lo);
    ram8_set(0x6B, mn_adc8(0, ram8(x + 9), fc));
    ram8_set(0x6C, ram8(x + 0x0A));
    a = ind8(0x6A, 3);
    ram8_set(x + 0x0D, a);
    c->y = 3;
    c->a = (A & 0xFF00) | a;
    SetNZ8(a);
    SetFlag(FC, 0);
    SetFlag(FV, fv);
    Ret_RTL();
}

/* CC:7235  Screen off: $2100 = $80 and its shadow $30 = $80. */
static void ScreenOff(void)
{
    Cpu *c = g_cpu;
    SetM8(1);
    ppu_w(0x2100, 0x80);
    ram8_set(0x30, 0x80);
    c->a = (c->a & 0xFF00) | 0x80;
    SetNZ8(0x80);
    Ret_RTL();
}

/* CC:7241  Screen brightness from the fade level $7F4003 -> $30 and $2100. */
static void ScreenApplyFade(void)
{
    Cpu *c = g_cpu;
    SetM8(1);
    uint8_t v = ram8(0x7F4003);
    ram8_set(0x30, v);
    ppu_w(0x2100, v);
    c->a = (c->a & 0xFF00) | v;
    SetNZ8(v);
    Ret_RTL();
}

/* CC:78F0  Finds the entry of the 64 records at $7F0040 (0x40 bytes each, 63
 * of them) whose first word equals $6A: $70 = its address, carry clear; none:
 * carry set. */
static void FindRecord(void)
{
    Cpu *c = g_cpu;
    SetM8(0);
    ram16_set(0x70, 0x0040);
    ram8_set(0x72, 0x7F);
    uint16_t y = 0, w;
    for (;;) {
        w = ind16(0x70, y);
        cmp16(w, ram16(0x6A));
        if (w == ram16(0x6A)) {
            uint16_t s = adc16(y, ram16(0x70), 0);
            ram16_set(0x70, s);
            c->a = s;
            c->y = y;
            SetNZ16(s);
            SetFlag(FC, 0);
            SetFlag(FV, fv);
            Ret_RTL();
            return;
        }
        c->a = y = adc16(y, 0x40, 0);
        if (y == 0x1000) break;
        cmp16(y, 0x1000);
    }
    cmp16(y, 0x1000);
    c->y = y;
    SetNZ16(0);
    SetFlag(FC, 1);
    SetFlag(FV, fv);
    Ret_RTL();
}

/* CC:791F  Clears $7F0000-$7F0FFF and sets the two terminator records at
 * $7F0040 / $7F0080 (script CC:7981, links $0080 / $0040). */
static void ClearRecords(void)
{
    Cpu *c = g_cpu;
    const uint16_t keepx = c->x;
    SetM8(0);
    mn_push16(keepx);
    for (uint16_t i = 0; i < 0x1000; i++) ram8_set(0x7F0000 + i, 0);
    ram16_set(0x7F0040, 0x7981);
    ram8_set(0x7F0042, 0xCC);
    ram8_set(0x7F0043, 0x00);
    ram16_set(0x7F0044, 0x0000);
    ram16_set(0x7F0046, 0x0080);
    ram16_set(0x7F0080, 0x7981);
    ram8_set(0x7F0082, 0xCC);
    ram8_set(0x7F0083, 0xFF);
    ram16_set(0x7F0084, 0x0040);
    ram16_set(0x7F0086, 0xFFFF);
    (void)mn_pull16();
    c->x = keepx;
    c->y = 0;
    c->a = 0xFFFF;
    SetNZ16(0xFFFF);
    Ret_RTL();
}

/* CC:7A9E  Copies a 16x16 tile block to VRAM: row start word $44 (+$20 per
 * row), each tile = byte at [$6A]++ indexing the word table at [$6D]. */
static void BlockToVram(void)
{
    Cpu *c = g_cpu;
    uint16_t A = c->a, y = c->y;
    SetM8(1);
    ram8_set(0x43, 0);
    do {
        ppu_w(0x2116, ram8(0x44));
        ppu_w(0x2117, ram8(0x45));
        ram8_set(0x42, 0);
        do {
            uint16_t p = ram16(0x6A);
            A = ind16(0x6A, 0);
            ram16_set(0x6A, p + 1);
            y = (A & 0xFF) << 1;
            A = ind16(0x6D, y);
            ram16_set(0x40, A);
            ppu_w(0x2118, A & 0xFF);
            ppu_w(0x2119, A >> 8);
            ram8_set(0x42, ram8(0x42) + 1);
            A = (A & 0xFF00) | ram8(0x42);
        } while (ram8(0x42) != 0x10);
        A = adc16(ram16(0x44), 0x20, 0);
        ram16_set(0x44, A);
        ram8_set(0x43, ram8(0x43) + 1);
        A = (A & 0xFF00) | ram8(0x43);
    } while (ram8(0x43) != 0x10);
    c->a = A;
    c->y = y;
    fc = 1;
    SetNZ8(0);
    SetFlag(FC, 1);
    SetFlag(FV, fv);
    Ret_RTL();
}


/* CC:7810  Like BossObjInsert for the animation records at $7F0040 (64
 * bytes each, 63 of them; list nodes linked at +4/+6, ordered by byte 3 =
 * $40): the new record gets pointer $6A..$6C and the x/y words from
 * $7F0011,x / $7F0014,x. Never returns when all are in use (as the ROM). */
static void mn_recinsert(void)
{
    Cpu *c = g_cpu;
    const uint16_t x = c->x;
    SetM8(0);
    ram16_set(0x70, 0x0040);
    ram8_set(0x72, 0x7F);
    uint16_t y = 0;
    while (ind16(0x70, y) != 0) {
        y = adc16(y, 0x40, 0);
        if (y == 0x1000) {   /* the ROM spins forever here */
            c->y = y;
            c->a = y;
            SetFlag(FC, 1);
            return;
        }
    }
    uint16_t A = adc16(y, ram16(0x70), 0);
    ram16_set(0x70, A);
    ind16_set(0x70, 0, ram16(0x6A));
    ind16_set(0x70, 1, ram16(0x6B));
    ind16_set(0x70, 0x10, 0);
    ind16_set(0x70, 0x13, 0);
    ind16_set(0x70, 0x11, ram16(0x7F0011 + x));
    ind16_set(0x70, 0x14, ram16(0x7F0014 + x));
    ind8_set(0x70, 3, ram8(0x40));
    ram16_set(0x6D, 0x0040);
    ram8_set(0x6F, 0x7F);
    for (int guard = 0; guard < 4096; guard++) {
        if (ind8(0x6D, 3) > ram8(0x40)) {
            uint16_t w = ind16(0x6D, 4);
            ind16_set(0x70, 4, w);
            ram16_set(0x44, w);
            ind16_set(0x6D, 4, ram16(0x70));
            ind16_set(0x70, 6, ram16(0x6D));
            ram16_set(0x6D, w);
            A = ram16(0x70);
            ind16_set(0x6D, 6, A);
            break;
        }
        ram16_set(0x6D, ind16(0x6D, 6));
    }
    c->y = 6;
    c->a = A;
    SetNZ16(A);
    SetFlag(FC, 0);
    SetFlag(FV, 0);
    Ret_RTL();
}
static void RecInsert(void) { mn_recinsert(); }
/* CC:780A  $40 = $80, then RecInsert. */
static void RecInsertDefault(void)
{
    SetM8(1);
    ram8_set(0x40, 0x80);
    g_cpu->a = (g_cpu->a & 0xFF00) | 0x80;
    mn_recinsert();
}

/* CC:72EA  Draws the pieces of the animation record at $7F0000,x into the
 * OAM buffer at the cursor $7F4000 (like ObjSpriteDraw, but no free-slot
 * scan and no frame stepping): per 4-byte piece x, y (offsets from
 * +$11/+$14), tile, attributes ($7F000E,x palette/flip); high-table bits. */
static void AnimDrawPieces(void)
{
    Cpu *c = g_cpu;
    const uint16_t x = c->x;
    uint16_t A, y;
    uint8_t a;
    SetM8(0);
    ram16_set(0x75, 0x007E);
    ram16_set(0x6A, ram16(0x7F0008 + x));
    ram16_set(0x6B, ram16(0x7F0009 + x));
    ram16_set(0x6D, ind16(0x6A, 0));
    ram16_set(0x6E, ind16(0x6A, 1));
    A = ind16(0x6D, 0);
    ram16_set(0x4C, A);
    ram16_set(0x6D, ram16(0x6D) + 1);
    do {
        ram16_set(0x70, ram16(0x7F4000));
        ram16_set(0x71, ram16(0x7F4001));
        uint16_t v = mn_sext(ind16(0x6D, 0));
        A = adc16(v, ram16(0x7F0011 + x), 0);
        ram16_set(0x46, A);
        ind8_set(0x70, 0, A & 0xFF);
        ram8_set(0x70, ram8(0x70) + 1);
        ram8_set(0x4D, 0);
        v = mn_sext(ind16(0x6D, 1));
        A = adc16(v, ram16(0x7F0014 + x), 0);
        ind8_set(0x70, 0, A & 0xFF);
        ram8_set(0x70, ram8(0x70) + 1);
        a = ind8(0x6D, 2);
        ind8_set(0x70, 0, a);
        ram8_set(0x70, ram8(0x70) + 1);
        y = 3;
        uint8_t at = ind8(0x6D, y) & 0xCF;
        ind8_set(0x70, 0, at);
        at |= ram8(0x7F000E + x) & 0x30;
        ind8_set(0x70, 0, at);
        a = mn_adc8(ram8(0x7F000E + x) & 0x0E, ind8(0x70, 0), 0) & 0x0E;
        ram8_set(0x40, a);
        at = (ind8(0x70, 0) & 0xF1) | a;
        ind8_set(0x70, 0, at);
        a = ind8(0x6D, y) & 0x20;
        if (a) {
            ram8_set(0x4D, ram8(0x4D) + 1);
            ram8_set(0x4D, ram8(0x4D) + 1);
        }
        A = adc16((ram16(0x7F4000) & 0x1F0) >> 4, 0x2400, 0);
        ram16_set(0x73, A);
        A = ram16(0x4D) & 3;
        ram16_set(0x40, A);
        A = adc16(ram16(0x7F4000) & 0x0C, A, 0);
        mn_push16(x);
        uint16_t xi = A;
        a = (PeekLong8(0xCC75CB + xi) & ind8(0x73, 0)) | PeekLong8(0xCC75DB + xi);
        ind8_set(0x73, 0, a);
        ram8_set(0x70, ram8(0x70) + 1);
        (void)mn_pull16();
        A = adc16(ram16(0x7F4000), 4, 0);
        cmp16(A, 0x2400);
        if (A < 0x2400) ram16_set(0x7F4000, A);
        A = adc16(ram16(0x6D), 4, 0);
        ram16_set(0x6D, A);
        ram8_set(0x4C, ram8(0x4C) - 1);
    } while (ram8(0x4C) != 0);
    c->a = A;
    c->y = y;
    SetM8(1);
    SetNZ8(0);
    SetFlag(FC, 0);
    SetFlag(FV, fv);
    Ret_RTL();
}

/* CC:0F9F  Copies 5 rows of 8 tile numbers (bytes at CB:E7E2, stride 16) to
 * VRAM from word $4134 (+$20 per row), mapped through the word table CB:E9E2. */
static void DrawCreditsBlock(void)
{
    Cpu *c = g_cpu;
    const uint16_t keepx = c->x;
    SetM8(0);
    mn_push16(keepx);
    ram16_set(0x46, 0x4134);
    ram16_set(0x6A, 0xE7E2);
    ram8_set(0x6C, 0xCB);
    ram16_set(0x44, 5);
    uint16_t A = 0;
    do {
        ppu_w(0x2116, ram8(0x46));
        ppu_w(0x2117, ram8(0x47));
        ram16_set(0x42, 8);
        do {
            uint16_t i = (ind16(0x6A, 0) & 0xFF) << 1;
            uint16_t t = PeekLong16(0xCBE9E2 + i);
            ram16_set(0x40, t);
            ram16_set(0x6A, ram16(0x6A) + 1);
            ppu_w(0x2118, t & 0xFF);
            ppu_w(0x2119, t >> 8);
            ram16_set(0x42, ram16(0x42) - 1);
        } while (ram16(0x42) != 0);
        ram16_set(0x6A, adc16(ram16(0x6A), 8, 0));
        A = adc16(ram16(0x46), 0x20, 0);
        ram16_set(0x46, A);
        ram16_set(0x44, ram16(0x44) - 1);
    } while (ram16(0x44) != 0);
    (void)mn_pull16();
    c->a = A;
    c->x = keepx;
    SetNZ16(keepx);
    SetFlag(FC, fc);
    SetFlag(FV, fv);
    Ret_RTL();
}

#define HOOKS_MENUS \
    { 0xCC03E1, "JumpThroughPtr",   JumpThroughPtr,   0,  0, 0 }, \
    { 0xCC7E88, "FixAddX",          FixAddX,          0,  0, 0 }, \
    { 0xCC7ED3, "FixAddY",          FixAddY,          0,  0, 0 }, \
    { 0xCC7E75, "FixAddXFlip",      FixAddXFlip,      0,  0, 0 }, \
    { 0xCC72C0, "AnimStart",        AnimStart,        FX, 0, 0 }, \
    { 0xCC223A, "CursorStepUnique", Scenes_CursorStepUnique, 0,  0, 0 }, \
    { 0xC3A4B5, "SoundQueuePush",   Sound_QueuePush,  FX, 0, 0 }, \
    { 0xCC815D, "SoundCmd",         Sound_Cmd,        0,  0, 0 }, \
    { 0xC3A436, "SoundQueuePump",   Sound_QueuePump,  0,  0, IGN_NZ | IGN_C | IGN_V }, \
    { 0xC3A303, "SoundUploadBoot",  Sound_UploadBoot, 0,  0, 0 }, \
    { 0xC3A385, "SoundUploadPack",  Sound_UploadPack, FX, 0, 0 }, \
    { 0xCCE4BE, "ObjSpriteDraw",    ObjSpriteDraw,    FX, 0, 0 }, \
    { 0xCC7235, "ScreenOff",        ScreenOff,        0,  0, 0 }, \
    { 0xCC7241, "ScreenApplyFade",  ScreenApplyFade,  0,  0, 0 }, \
    { 0xCC78F0, "FindRecord",       FindRecord,       FX, 0, 0 }, \
    { 0xCC791F, "ClearRecords",     ClearRecords,     FX, 0, 0 }, \
    { 0xCC7A9E, "BlockToVram",      BlockToVram,      FX, 0, 0 }, \
    { 0xCC7810, "RecInsert",        RecInsert,        FX, 0, 0 }, \
    { 0xCC780A, "RecInsertDefault", RecInsertDefault, FX, 0, 0 }, \
    { 0xCC72EA, "AnimDrawPieces",   AnimDrawPieces,   FX, 0, 0 }, \
    { 0xCC15F5, "MenuCursorStep",   Scenes_MenuCursorStep, 0,  0, 0 }, \
    { 0xCC03F4, "IntroOpen", Scenes_IntroOpen, 0, 0, NO_SHADOW }, \
    { 0xCC04D0, "IntroWait", Scenes_IntroWait, 0, 0, 0 }, \
    { 0xCC0529, "IntroFade", Scenes_IntroFade, 0, 0, 0 }, \
    { 0xCC0554, "IntroSecondOpen", Scenes_IntroSecondOpen, 0, 0, 0 }, \
    { 0xCC0610, "IntroSecondRun", Scenes_IntroSecondRun, FX, 0, 0 }, \
    { 0xCC06A0, "IntroSecondFade", Scenes_IntroSecondFade, 0, 0, 0 }, \
    { 0xCC06C4, "IntroBannerOpen", Scenes_IntroBannerOpen, 0, 0, 0 }, \
    { 0xCC079E, "IntroBannerZoom", Scenes_IntroBannerZoom, 0, 0, 0 }, \
    { 0xCC0817, "IntroBannerHold", Scenes_IntroBannerHold, 0, 0, 0 }, \
    { 0xCC0852, "IntroSkip", Scenes_IntroSkip, 0, 0, 0 }, \
    { 0xCC0889, "IntroSkipHold", Scenes_IntroSkipHold, 0, 0, 0 }, \
    { 0xCC08C4, "IntroSprite1", Scenes_IntroSprite1, 0, 0, 0 }, \
    { 0xCC0910, "IntroSprite2", Scenes_IntroSprite2, 0, 0, 0 }, \
    { 0xCC095C, "IntroSprite3", Scenes_IntroSprite3, 0, 0, 0 }, \
    { 0xCC0997, "IntroSprite4", Scenes_IntroSprite4, 0, 0, 0 }, \
    { 0xCC09D2, "IntroSprite5", Scenes_IntroSprite5, 0, 0, 0 }, \
    { 0xCC0A1E, "IntroSpriteDrift", Scenes_IntroSpriteDrift, 0, 0, 0 }, \
    { 0xCC0A2E, "IntroReturnA", Scenes_Return, 0, 0, 0 }, \
    { 0xCC0A2F, "IntroSecondSprite1", Scenes_IntroSecondSprite1, 0, 0, 0 }, \
    { 0xCC0A71, "IntroSecondSprite2", Scenes_IntroSecondSprite2, 0, 0, 0 }, \
    { 0xCC0AB3, "IntroSecondSprite3", Scenes_IntroSecondSprite3, 0, 0, 0 }, \
    { 0xCC0AF5, "IntroSecondSprite4", Scenes_IntroSecondSprite4, 0, 0, 0 }, \
    { 0xCC0B37, "IntroSecondSprite5", Scenes_IntroSecondSprite5, 0, 0, 0 }, \
    { 0xCC0B79, "IntroSpriteWait", Scenes_IntroSpriteWait, 0, 0, 0 }, \
    { 0xCC0B9F, "IntroSpriteShow", Scenes_IntroSpriteShow, 0, 0, 0 }, \
    { 0xCC0BB6, "IntroReturnB", Scenes_Return, 0, 0, 0 }, \
    { 0xCC0BB7, "IntroEmblemOpen", Scenes_IntroEmblemOpen, 0, 0, 0 }, \
    { 0xCC0BE1, "IntroEmblemRun", Scenes_IntroEmblemRun, 0, 0, 0 }, \
    { 0xCC0BF6, "IntroEmblemSecond", Scenes_IntroEmblemSecond, 0, 0, 0 }, \
    { 0xCC0C0B, "IntroReturnC", Scenes_Return, 0, 0, 0 }, \
    { 0xCC0C0C, "TitleOpen", Scenes_TitleOpen, 0, 0, NO_SHADOW }, \
    { 0xCC0D17, "TitleOpenWaited", Scenes_TitleOpenWaited, FM|FX, 0, 0 }, \
    { 0xCC0D3A, "TitleRestart", Scenes_TitleRestart, 0, 0, NO_SHADOW }, \
    { 0xCC0D63, "TitleReopen", Scenes_TitleReopen, 0, 0, 0 }, \
    { 0xCC0E61, "TitleSettle", Scenes_TitleSettle, 0, 0, NO_SHADOW }, \
    { 0xCC0EF9, "TitleHold", Scenes_TitleHold, 0, 0, NO_SHADOW }, \
    { 0xCC0F1D, "TitleHoldWaited", Scenes_TitleHoldWaited, FM|FX, 0, 0 }, \
    { 0xCC0F25, "TitleReady", Scenes_TitleReady, 0, 0, 0 }, \
    { 0xCC1005, "TitleBackSprite1", Scenes_TitleBackSprite1, 0, 0, 0 }, \
    { 0xCC1055, "TitleBackSprite2", Scenes_TitleBackSprite2, 0, 0, 0 }, \
    { 0xCC10A5, "TitleBackRun", Scenes_TitleBackRun, 0, 0, 0 }, \
    { 0xCC1109, "TitleLogo1", Scenes_TitleLogo1, 0, 0, 0 }, \
    { 0xCC1152, "TitleLogo2", Scenes_TitleLogo2, 0, 0, 0 }, \
    { 0xCC119B, "TitleLogo3", Scenes_TitleLogo3, 0, 0, 0 }, \
    { 0xCC11E4, "TitleLogo4", Scenes_TitleLogo4, 0, 0, 0 }, \
    { 0xCC122D, "TitleLogo5", Scenes_TitleLogo5, 0, 0, 0 }, \
    { 0xCC1276, "TitleLogoRun", Scenes_TitleLogoRun, 0, 0, 0 }, \
    { 0xCC12D5, "TitleMenu", Scenes_TitleMenu, 0, 0, 0 }, \
    { 0xCC131D, "TitleDemo", Scenes_TitleDemo, 0, 0, 0 }, \
    { 0xCC135C, "TitleReturnA", Scenes_Return, 0, 0, 0 }, \
    { 0xCC1409, "TitleLeave", Scenes_TitleLeave, 0, 0, 0 }, \
    { 0xCC14C0, "TitleSecretCode", Scenes_TitleSecretCode, 0, 0, 0 }, \
    { 0xCC151E, "TitleReturnB", Scenes_Return, 0, 0, 0 }, \
    { 0xCC151F, "TitleCursorOpen", Scenes_TitleCursorOpen, 0, 0, 0 }, \
    { 0xCC154A, "TitleCursor", Scenes_TitleCursor, 0, 0, 0 }, \
    { 0xCC156A, "TitleReturnC", Scenes_Return, 0, 0, 0 }, \
    { 0xCC1577, "TitleCursorMove", Scenes_TitleCursorMove, 0, 0, NO_SHADOW }, \
    { 0xCC15CB, "TitleCursorMoving", Scenes_TitleCursorMoving, 0, 0, NO_SHADOW }, \
    { 0xCC2399, "StageSelectOpen", Scenes_StageSelectOpen, 0, 0, 0 }, \
    { 0xCC242A, "StageSelectChoose", Scenes_StageSelectChoose, 0, 0, 0 }, \
    { 0xCC247D, "StageSelectConfirm", Scenes_StageSelectConfirm, 0, 0, 0 }, \
    { 0xCC249C, "StageSelectFlash", Scenes_StageSelectFlash, 0, 0, 0 }, \
    { 0xCC24D8, "StageSelectLeave", Scenes_StageSelectLeave, 0, 0, 0 }, \
    { 0xCC24F8, "StageSelectArrowsAppear", Scenes_StageSelectArrowsAppear, 0, 0, 0 }, \
    { 0xCC2550, "StageSelectArrows", Scenes_StageSelectArrows, 0, 0, 0 }, \
    { 0xCC2616, "StageSelectDrawFrame", Scenes_DrawAnimFrame, 0, 0, 0 }, \
    { 0xCC26E3, "StageSelectDrawFrameB", Scenes_DrawAnimFrame, 0, 0, 0 }, \
    { 0xCC26E4, "StageSelectDrawFrameA", Scenes_DrawAnimFrame, 0, 0, 0 }, \
    { 0xCC261A, "StageSelectReturnA", Scenes_Return, 0, 0, 0 }, \
    { 0xCC26E8, "StageSelectReturnB", Scenes_Return, 0, 0, 0 }, \
    { 0xCC261B, "ArrowAStart", Scenes_ArrowAStart, 0, 0, 0 }, \
    { 0xCC2659, "ArrowAShown", Scenes_ArrowAShown, 0, 0, 0 }, \
    { 0xCC267F, "ArrowBStart", Scenes_ArrowBStart, 0, 0, 0 }, \
    { 0xCC26BD, "ArrowBShown", Scenes_ArrowBShown, 0, 0, 0 }, \
    { 0xCC26E9, "StageStart", Scenes_StageStart, 0, 0, 0 }, \
    { 0xCC26FC, "StageRestart", Scenes_StageRestart, 0, 0, 0 }, \
    { 0xCC270F, "StageRestartSetup", Scenes_StageRestartSetup, 0, 0, 0 }, \
    { 0xCC356E, "StoryOpenEarly", Scenes_StoryOpenEarly, 0, 0, 0 }, \
    { 0xCC36AA, "StorySetUp", Scenes_StorySetUp, 0, 0, 0 }, \
    { 0xCC372E, "StoryRun", Scenes_StoryRun, 0, 0, 0 }, \
    { 0xCC3780, "StoryLeave", Scenes_StoryLeave, 0, 0, 0 }, \
    { 0xCC41D5, "ContinueOpen", Scenes_ContinueOpen, FX, 0, 0 }, \
    { 0xCC42F1, "ContinueChoose", Scenes_ContinueChoose, FX, 0, 0 }, \
    { 0xCC4362, "ContinueFade", Scenes_ContinueFade, 0, 0, 0 }, \
    { 0xCC439E, "ContinueLeave", Scenes_ContinueLeave, 0, 0, 0 }, \
    { 0xCC44EE, "ChoiceDraw", Scenes_ChoiceDraw, FX, 0, 0 }, \
    { 0xCC4578, "ContinueTitle", Scenes_ContinueTitle, 0, 0, 0 }, \
    { 0xCC45B3, "ContinueTitleWait", Scenes_ContinueTitleWait, 0, 0, 0 }, \
    { 0xCC460B, "ContinueAnswerEnd", Scenes_DrawAnimFrame, 0, 0, 0 }, \
    { 0xCC4610, "ContinueAnswer", Scenes_ContinueAnswer, 0, 0, 0 }, \
    { 0xCC4648, "ContinueRise", Scenes_ContinueRise, FX, 0, 0 }, \
    { 0xCC4677, "TieOpen", Scenes_TieOpen, 0, 0, 0 }, \
    { 0xCC474E, "TieWait", Scenes_TieWait, 0, 0, 0 }, \
    { 0xCC47AE, "TieLeave", Scenes_TieLeave, 0, 0, 0 }, \
    { 0xCC47CE, "TieBomber1", Scenes_TieBomber1, 0, 0, 0 }, \
    { 0xCC47F1, "TieBomber2", Scenes_TieBomber2, 0, 0, 0 }, \
    { 0xCC4812, "TieBomber3", Scenes_TieBomber3, 0, 0, 0 }, \
    { 0xCC4833, "TieBomber4", Scenes_TieBomber4, 0, 0, 0 }, \
    { 0xCC487E, "TieBomberTurn", Scenes_TieBomberTurn, 0, 0, 0 }, \
    { 0xCC48BD, "TieBomberFly", Scenes_TieBomberFly, FX, 0, 0 }, \
    { 0xCC4904, "ResultsOpenTeam", Scenes_ResultsOpenTeam, 0, 0, 0 }, \
    { 0xCC49EB, "ResultsOpen", Scenes_ResultsOpen, 0, 0, 0 }, \
    { 0xCC4ACD, "ResultsTally", Scenes_ResultsTally, 0, 0, 0 }, \
    { 0xCC4B72, "TallyPair", Scenes_TallyPair, FX, 0, 0 }, \
    { 0xCC4BB8, "CountAllTrophies", Scenes_CountAllTrophies, 0, 0, 0 }, \
    { 0xCC4BE7, "ResultsWait", Scenes_ResultsWait, 0, 0, 0 }, \
    { 0xCC4C5B, "ResultsLeave", Scenes_ResultsLeave, FX, 0, 0 }, \
    { 0xCC4D16, "WinnerOpen", Scenes_WinnerOpen, FX, 0, 0 }, \
    { 0xCC4E43, "WinnerRise", Scenes_WinnerRise, 0, 0, 0 }, \
    { 0xCC4EB5, "WinnerFall", Scenes_WinnerFall, 0, 0, 0 }, \
    { 0xCC4F25, "WinnerLanded", Scenes_DrawAnimFrame, 0, 0, 0 }, \
    { 0xCC4F2A, "TrophiesOpen", Scenes_TrophiesOpen, 0, 0, 0 }, \
    { 0xCC4F72, "TrophiesTeam", Scenes_TrophiesTeam, 0, 0, 0 }, \
    { 0xCC4FAD, "TrophiesSingle", Scenes_TrophiesSingle, 0, 0, 0 }, \
    { 0xCC5032, "TrophiesDraw", Scenes_TrophiesDraw, 0, 0, 0 }, \
    { 0xCC5062, "SparkOpen", Scenes_SparkOpen, FX, 0, 0 }, \
    { 0xCC50B1, "SparkRun1", Scenes_SparkRun1, 0, 0, 0 }, \
    { 0xCC50C3, "SparkRun2", Scenes_SparkRun2, 0, 0, 0 }, \
    { 0xCC50D5, "SparkLast", Scenes_SparkLast, FX, 0, 0 }, \
    { 0xCC50E0, "Panel1", Scenes_Panel1, 0, 0, 0 }, \
    { 0xCC5100, "Panel2", Scenes_Panel2, 0, 0, 0 }, \
    { 0xCC512F, "Panel3", Scenes_Panel3, 0, 0, 0 }, \
    { 0xCC515E, "Panel4", Scenes_Panel4, 0, 0, 0 }, \
    { 0xCC51E1, "PanelRun", Scenes_DrawAnimFrame, 0, 0, 0 }, \
    { 0xCC51E6, "Accelerate", Scenes_Accelerate, 0, 0, 0 }, \
    { 0xCC5213, "ChampionOpen", Scenes_ChampionOpen, 0, 0, 0 }, \
    { 0xCC537E, "ChampionPlay", Scenes_ChampionPlay, 0, 0, 0 }, \
    { 0xCC53CC, "ChampionShow", Scenes_ChampionShow, 0, 0, 0 }, \
    { 0xCC5420, "ChampionLeave", Scenes_ChampionLeave, 0, 0, 0 }, \
    { 0xCC5466, "BannerStep", Scenes_BannerStep, FX, 0, 0 }, \
    { 0xCC556B, "BackdropScriptStep", Scenes_BackdropScriptStep, 0, 0, 0 }, \
    { 0xCC55F4, "CopyTileRows", Scenes_CopyTileRows, 0, 0, 0 }, \
    { 0xCC56AC, "ChampionCheer", Scenes_ChampionCheer, 0, 0, 0 }, \
    { 0xCC5727, "ChampionBomber1", Scenes_ChampionBomber1, 0, 0, 0 }, \
    { 0xCC5762, "ChampionBomber2", Scenes_ChampionBomber2, 0, 0, 0 }, \
    { 0xCC579B, "ChampionBomber3", Scenes_ChampionBomber3, 0, 0, 0 }, \
    { 0xCC57D4, "ChampionBomber4", Scenes_ChampionBomber4, 0, 0, 0 }, \
    { 0xCC5890, "ChampionBomberRun", Scenes_DrawAnimFrame, 0, 0, 0 }, \
    { 0xCC593A, "ChampionTeamRun", Scenes_DrawAnimFrame, 0, 0, 0 }, \
    { 0xCC5957, "ConfettiOpen", Scenes_ConfettiOpen, FX, 0, 0 }, \
    { 0xCC59F1, "ConfettiFall", Scenes_ConfettiFall, 0, 0, 0 }, \
    { 0xCC5B0E, "LotteryOpen", Scenes_LotteryOpen, 0, 0, 0 }, \
    { 0xCC5C0A, "LotterySpin", Scenes_LotterySpin, FX, 0, 0 }, \
    { 0xCC5CC2, "LotteryStop", Scenes_LotteryStop, 0, 0, 0 }, \
    { 0xCC5D1E, "LotteryWait", Scenes_LotteryWait, FX, 0, 0 }, \
    { 0xCC5D9B, "LotteryRoll", Scenes_LotteryRoll, 0, 0, 0 }, \
    { 0xCC5E3D, "LotteryRolled", Scenes_LotteryRolled, 0, 0, 0 }, \
    { 0xCC5E60, "LotteryBlink", Scenes_LotteryBlink, 0, 0, 0 }, \
    { 0xCC5F4A, "LotteryLeave", Scenes_LotteryLeave, 0, 0, 0 }, \
    { 0xCC5FA4, "LotteryArrow", Scenes_LotteryArrow, 0, 0, 0 }, \
    { 0xCC5FDF, "LotteryArrowRun", Scenes_DrawAnimFrame, 0, 0, 0 }, \
    { 0xCC5FE4, "LotteryButtonsOpen", Scenes_LotteryButtonsOpen, 0, 0, 0 }, \
    { 0xCC601F, "LotteryButtons", Scenes_LotteryButtons, FX, 0, 0 }, \
    { 0xCC6033, "PrizeOpen", Scenes_PrizeOpen, FX, 0, 0 }, \
    { 0xCC609A, "PrizeLit", Scenes_PrizeLit, 0, 0, 0 }, \
    { 0xCC6295, "PreviewChange", Scenes_PreviewChange, 0, 0, 0 }, \
    { 0xCC62BF, "PreviewBlur", Scenes_PreviewBlur, FX, 0, 0 }, \
    { 0xCC6360, "PreviewUpload", Scenes_PreviewUpload, 0, 0, NO_SHADOW }, \
    { 0xCC637C, "PreviewUploaded", Scenes_PreviewUpload, FX, FM, NO_SHADOW }, \
    { 0xCC63C9, "PreviewPalette", Scenes_PreviewPalette, 0, 0, 0 }, \
    { 0xCC6401, "PreviewScroll", Scenes_PreviewScroll, FX, 0, 0 }, \
    { 0xCC6449, "PreviewSharpen", Scenes_PreviewSharpen, 0, 0, 0 }, \
    { 0xCC1B5A, "PasswordCursorStep", Scenes_PasswordCursorStep, 0, 0, 0 }, \
    { 0xCC0F9F, "DrawCreditsBlock", DrawCreditsBlock, FX, 0, 0 }, \
    { 0xCC814E, "SoundCmdRaw", Sound_CmdRaw, 0, 0, 0 }, \
    { 0xCC816F, "SoundCmdVol", Sound_CmdVolume, 0, 0, 0 }, \
    { 0xCC8182, "SoundCmdFade", Sound_CmdFade, 0, 0, 0 }, \
    { 0xCC8193, "Sound12", Sound_MenuConfirm, 0, 0, 0 }, \
    { 0xCC819C, "Sound11", Sound_MenuMove, 0, 0, 0 }, \
    { 0xCC81A5, "Sound2F", Sound_CueAccepted, 0, 0, 0 }, \
    { 0xCC81AE, "Sound13", Sound_CueCountdown, 0, 0, 0 }, \
    { 0xCC81B7, "Sound30", Sound_CueCountdownEnd, 0, 0, 0 }, \
    { 0xCC81C0, "Sound1B", Sound_PasswordRejected, 0, 0, 0 }, \
    { 0xCC81C9, "Sound1C", Sound_PasswordChecked, 0, 0, 0 }, \
    { 0xCC81D2, "Sound1D", Sound_CuePasswordIdle, 0, 0, 0 }, \
    { 0xCC81DB, "Sound0C", Sound_CueRecordStart, 0, 0, 0 },
