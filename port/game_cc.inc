/* Routines translated by the cc work item (see docs/port-parallel.md, round 2).
 * Included by game.c after the shared helpers. Banks CC and C3. */

/* CC:E2AF  When a boss exists ($1000 != 0): DMA $7F:1080 (960 bytes) to VRAM $5800. */
static void CCE2AF(void)
{
    Cpu *c = g_cpu;
    SetM8(0);
    uint16_t b = ram16(0x1000);
    if (!b) { c->a = b; SetNZ16(b); Ret_RTL(); return; }
    ppu_w(0x2116, 0x00);
    ppu_w(0x2117, 0x58);
    ppu_w(0x4300, 0x01);
    ppu_w(0x4301, 0x18);
    ppu_w(0x4302, 0x80);
    ppu_w(0x4303, 0x10);
    ppu_w(0x4304, 0x7F);
    ppu_w(0x4305, 0xC0);
    ppu_w(0x4306, 0x03);
    ppu_w(0x420B, 0x01);
    c->a = 0x8001;
    SetNZ8(1);
    SetM8(0);
    Ret_RTL();
}


/* CC:E3D0  Copies 16 words from [$70] to [$73]. */
static void CCE3D0(void)
{
    Cpu *c = g_cpu;
    SetM8(0);
    uint16_t y = 0, a = 0;
    do {
        a = ind16(0x70, y);
        ind16_set(0x73, y, a);
        y += 2;
    } while (y != 0x20);
    c->a = a;
    c->y = y;
    SetNZ16(0);
    SetFlag(FC, 1);
    Ret_RTL();
}

/* CC:E32E  128 bytes from [$73]++ looked up (word index) in the table [$76] -> $7F:1080
 * (8 rows of 16 words, +$40 per row). */
static void CCE32E(void)
{
    Cpu *c = g_cpu;
    SetM8(0);
    load_cv();
    ram16_set(0x70, 0x1080);
    ram8_set(0x72, 0x7F);
    ram16_set(0x44, 8);
    uint16_t y = 0, a = 0;
    do {
        y = 0;
        ram16_set(0x42, 0x10);
        do {
            uint8_t idx = ind8(0x73, 0);
            a = ind16(0x76, (uint16_t)(idx << 1));
            ind16_set(0x70, y, a);
            y += 2;
            ram16_set(0x73, ram16(0x73) + 1);
            ram16_set(0x42, ram16(0x42) - 1);
        } while (ram16(0x42) != 0);
        a = adc16(ram16(0x70), 0x40, 0);
        ram16_set(0x70, a);
        ram16_set(0x44, ram16(0x44) - 1);
    } while (ram16(0x44) != 0);
    c->a = a;
    c->y = y;
    SetNZ16(0);
    store_cv();
    Ret_RTL();
}

/* CC:2CB8  Copies a 64-byte block: $44&3 picks entries of the tables at [$79] (source ptr)
 * and CC:2D23 (dest). */
static void CC2CB8(void)
{
    Cpu *c = g_cpu;
    SetM8(0);
    uint16_t y = (ram16(0x44) & 3);
    ram16_set(0x40, y);
    y *= 3;
    ram16_set(0x6A, ram16(0x79));
    ram8_set(0x6C, ram8(0x7B));
    ram16_set(0x70, 0x2D23);
    ram8_set(0x72, 0xCC);
    ram16_set(0x6D, ind16(0x6A, y));
    ram16_set(0x73, ind16(0x70, y));
    y++;
    ram16_set(0x6E, ind16(0x6A, y));
    ram16_set(0x74, ind16(0x70, y));
    y = ind16(0x6D, 0) & 0xF;
    ram16_set(0x40, y);
    y *= 3;
    ram16_set(0x6A, 0x2D2F);
    ram8_set(0x6C, 0xCC);
    ram16_set(0x70, ind16(0x6A, y));
    y++;
    ram16_set(0x71, ind16(0x6A, y));
    y = 0x40;
    do {
        y -= 2;
        ind16_set(0x73, y, ind16(0x70, y));
    } while (y != 0);
    c->a = 0;
    c->y = 0;
    SetNZ16(0);
    SetFlag(FC, 0);
    SetFlag(FV, 0);
    Ret_RTL();
}

/* CC:E70A  Unlinks the boss object at DP address X from its doubly linked list (links at
 * +4 / +6) and clears its code pointer. */
static void CCE70A(void)
{
    Cpu *c = g_cpu;
    uint16_t x = c->x;
    SetM8(0);
    ram16_set(0x70, x);
    ram8_set(0x72, 0);
    ram8_set(0x75, 0);
    uint16_t nx = ind16(0x70, 4);
    ram16_set(0x73, nx);
    uint16_t pv = ind16(0x70, 6);
    ind16_set(0x73, 6, pv);
    ram16_set(0x70, pv);
    ind16_set(0x70, 4, nx);
    SetM8(1);
    ram8_set(x + 0, 0);
    ram8_set(x + 1, 0);
    ram8_set(x + 2, 0);
    ram8_set(x + 3, 0);
    c->a = nx & 0xFF00;
    c->y = 4;
    SetNZ8(0);
    Ret_RTL();
}

/* CC:E998  Sets up slot (A&15) of the table at $7F:1000 (8 bytes each): +0 = $6A,
 * +1 = Y (low byte), +2 = $20, +3 = 1, +6 = word $6B. */
static void CCE998(void)
{
    Cpu *c = g_cpu;
    uint16_t x = c->x;
    SetM8(0);
    uint16_t s = ((c->a & 0xF) << 3);
    ram8_set(0x7F1000 + s, ram8(0x6A));
    ram8_set(0x7F1001 + s, c->y & 0xFF);
    ram8_set(0x7F1002 + s, 0x20);
    ram8_set(0x7F1003 + s, 0x01);
    uint16_t w = ram16(0x6B);
    ram16_set(0x7F1006 + s, w);
    c->a = w;
    SetNZ16(x);   /* (plx) */
    SetFlag(FC, 0);   /* the last asl of (A & 15) << 3 */
    Ret_RTL();
}

/* CC:7C1A  Loads 16 palette rows: [$70]++ (3-byte pointers) -> 16 words each into $7E:2420.. */
static void CC7C1A(void)
{
    Cpu *c = g_cpu;
    uint16_t x = c->x;
    SetM8(0);
    uint16_t xx = 0, y = 0, a = 0;
    ram16_set(0x40, 0x10);
    do {
        a = ind16(0x70, 0);
        ram16_set(0x6A, a);
        ram16_set(0x70, ram16(0x70) + 1);
        a = ind16(0x70, 0);
        ram16_set(0x6B, a);
        ram16_set(0x70, ram16(0x70) + 2);
        y = 0;
        do {
            a = ind16(0x6A, y);
            y += 2;
            ram16_set(0x7E2420 + xx, a);
            xx += 2;
        } while (y != 0x20);
        ram16_set(0x40, ram16(0x40) - 1);
    } while (ram16(0x40) != 0);
    c->a = a;
    c->y = y;
    SetNZ16(x);
    SetFlag(FC, 1);
    Ret_RTL();
}

/* CC:7D2F  Copies words from [$6D],y to $7E:2420,x until y = $20. */
static void CC7D2F(void)
{
    Cpu *c = g_cpu;
    uint16_t x = c->x, y = c->y, a = 0;
    SetM8(0);
    do {
        a = ind16(0x6D, y);
        y += 2;
        ram16_set(0x7E2420 + x, a);
        x += 2;
    } while (y != 0x20);
    c->a = a;
    c->x = x;
    c->y = y;
    SetNZ16(0);
    SetFlag(FC, 1);
    Ret_RTL();
}

/* CC:3E41  VRAM fill: $42/$43 = address, 16 KB from a fixed source byte ($40 = 0) via DMA mode 8. */
static void CC3E41(void)
{
    Cpu *c = g_cpu;
    SetM8(1);
    ram8_set(0x40, 0);
    ppu_w(0x2116, ram8(0x42));
    ppu_w(0x2117, ram8(0x43));
    ppu_w(0x4300, 0x08);
    ppu_w(0x4301, 0x18);
    ppu_w(0x4302, 0x40);
    ppu_w(0x4303, 0x00);
    ppu_w(0x4304, 0x00);
    ppu_w(0x4305, 0x00);
    ppu_w(0x4306, 0x40);
    ppu_w(0x420B, 0x01);
    c->a = (c->a & 0xFF00) | 1;
    SetNZ8(1);
    Ret_RTL();
}


static uint8_t cc_adc8(uint8_t a, uint8_t b, int c)
{
    uint16_t r = a + b + c;
    fc = r > 0xFF;
    fv = (~(a ^ b) & (a ^ r) & 0x80) != 0;
    return (uint8_t)r;
}
static uint8_t cc_sbc8(uint8_t a, uint8_t b, int c) { return cc_adc8(a, (uint8_t)~b, c); }

/* Boss object motion: 16-bit fraction at lo,x and the byte at hi,x follows the carry. */
static void cc_bossmove_core(uint16_t lo, uint16_t hi)
{
    Cpu *c = g_cpu;
    uint16_t x = c->x;
    SetM8(0);
    load_cv();
    uint16_t d = ram16(0x40);
    uint16_t sum = adc16(d, ram16(lo + x), 0);
    ram16_set(lo + x, sum);
    int neg = (d & 0x8000) != 0;
    if (neg ? !fc : fc) {
        uint8_t b = ram8(hi + x) + (neg ? -1 : 1);
        ram8_set(hi + x, b);
        c->a = (sum & 0xFF00) | b;
        SetNZ8(b);
    } else {
        c->a = sum;
        SetNZ16(sum);
    }
    SetM8(0);
    store_cv();
}
/* CC:E787 BossMoveY: signed $40 added to $13,x (carry into $15,x). */
static void CCE787(void) { cc_bossmove_core(0x13, 0x15); Ret_RTL(); }
/* CC:E74E BossMoveX: the same on $10,x / $12,x. */
static void CCE74E(void) { cc_bossmove_core(0x10, 0x12); Ret_RTL(); }


/* CC:A573 BoxHasP1, exact registers: box [$6D] (x0, x1, y0, y1 offsets) around +$11/+$14 of the
 * object at DP X against P1's position; carry = inside. Leaves A, Y, $46, flags as the original. */
static void cc_boxhasp1(void)
{
    Cpu *c = g_cpu;
    uint16_t x = c->x, a, r;
    SetM8(0);
    load_cv();
    ram16_set(0x46, adc16(ram16(0x7E8010), 0x1000, 0));
    a = adc16(ram16(0x11 + x), ind16(0x6D, 0), 0);
    r = cmp16(a, ram16(0x46));
    if (fc) goto no;
    c->y = 2;
    a = adc16(ram16(0x11 + x), ind16(0x6D, 2), 0) - 1;
    r = cmp16(a, ram16(0x46));
    if (!fc) goto no;
    ram16_set(0x46, adc16(ram16(0x7E8018), 0x1000, 0));
    c->y = 4;
    a = adc16(ram16(0x14 + x), ind16(0x6D, 4), 0);
    r = cmp16(a, ram16(0x46));
    if (fc) goto no;
    c->y = 6;
    a = adc16(ram16(0x14 + x), ind16(0x6D, 6), 0) - 1;
    r = cmp16(a, ram16(0x46));
    if (!fc) goto no;
    c->a = a;
    SetNZ16(r);
    SetFlag(FV, fv);
    SetFlag(FC, 1);
    return;
no:
    c->a = a;
    SetNZ16(r);
    SetFlag(FV, fv);
    SetFlag(FC, 0);
}



/* CC:E90F  Colour channel step (8-bit A = target channel, $41 = source, $44 = target, $40 = step,
 * X = slot of the fade table at $7F:1002): returns the new channel in A. */
static uint8_t cc_nzv;
static uint8_t cc_e90f(uint8_t a, uint16_t x)
{
    uint8_t s41 = ram8(0x41), s44 = ram8(0x44), s40 = ram8(0x40);
    uint8_t r = cc_sbc8(a, s41, 1);
    cc_nzv = r;
    if (!fc) {
        r = cc_sbc8(s41, s44, 1);
        cc_nzv = cmp8(r, ram8(0x7F1002 + x));
        if (!fc) { cc_nzv = s44; return s44; }
    }
    cc_nzv = cmp8(s44, s41);
    if (s44 == s41) return s44;
    if (s44 < s41) {
        uint8_t r2 = cc_adc8(s44, s40, 0);
        cc_nzv = cmp8(r2, 0x1F);
        if (!fc) return r2;
        cc_nzv = s41;
        return s41;
    }
    uint8_t r2 = cc_sbc8(s44, s40, 1);
    cc_nzv = r2;
    if (fc) return r2;
    cc_nzv = s41;
    return s41;
}
static void CCE90F(void)
{
    Cpu *c = g_cpu;
    SetM8(1);
    load_cv();
    uint8_t r = cc_e90f(c->a & 0xFF, c->x);
    c->a = (c->a & 0xFF00) | r;
    SetNZ8(cc_nzv);
    store_cv();
    Ret_RTL();
}

/* CC:E88A  Fades one 15-bit colour: [$6A] (current) toward [$6D] (target), channel by channel
 * with CCE90F; stores the new colour at [$6A] and advances both pointers by 2. */
static void CCE88A(void)
{
    Cpu *c = g_cpu;
    uint16_t x = c->x;
    SetM8(0);
    load_cv();
    ram16_set(0x42, ind16(0x6A, 0));
    ram16_set(0x48, ind16(0x6D, 0));
    ram16_set(0x46, 0);
    ram8_set(0x41, ram8(0x48) & 0x1F);
    uint8_t t = ram8(0x42) & 0x1F;
    ram8_set(0x44, t);
    uint8_t r = cc_e90f(t, x);
    ram8_set(0x46, r & 0x1F);
    ram8_set(0x41, (ram16(0x48) >> 5) & 0x1F);
    t = (ram16(0x42) >> 5) & 0x1F;
    ram8_set(0x44, t);
    r = cc_e90f(t, x);
    ram16_set(0x46, (uint16_t)((r & 0x1F) << 5) | ram16(0x46));
    ram16_set(0x41, (ram16(0x49) >> 2) & 0x1F);
    uint16_t w = (ram16(0x43) >> 2) & 0x1F;
    ram16_set(0x44, w);
    r = cc_e90f(w & 0xFF, x);
    ram8_set(0x47, (uint8_t)(((r & 0x1F) << 2) | ram8(0x47)));
    uint16_t nw = ram16(0x46);
    ind16_set(0x6A, 0, nw);
    ram16_set(0x6A, ram16(0x6A) + 2);
    ram16_set(0x6D, ram16(0x6D) + 2);
    c->a = nw;
    SetNZ16(ram16(0x6D));
    SetFlag(FC, 0);
    SetFlag(FV, fv);
    Ret_RTL();
}

/* CC:E446  Run-length unpacks 32 groups of 16 words from [$6D] to $00:1840: the first word is the
 * marker; a group starting with the marker repeats the next word 16 times, else 16 literal words. */
static void CCE446(void)
{
    Cpu *c = g_cpu;
    SetM8(0);
    ram16_set(0x6A, 0x1840);
    ram8_set(0x6C, 0);
    ram16_set(0x42, 0x20);
    uint16_t y = 0, a = 0;
    uint16_t mk = ind16(0x6D, 0);
    ram16_set(0x44, mk);
    ram16_set(0x6D, ram16(0x6D) + 2);
    for (;;) {
        ram16_set(0x48, 0x10);
        a = ind16(0x6D, 0);
        cmp16(a, mk);
        if (a == mk) {
            ram16_set(0x6D, ram16(0x6D) + 2);
            a = ind16(0x6D, 0);
            ram16_set(0x6D, ram16(0x6D) + 2);
            do {
                ind16_set(0x6A, y, a);
                y += 2;
                ram16_set(0x48, ram16(0x48) - 1);
            } while (ram16(0x48));
        } else {
            do {
                a = ind16(0x6D, 0);
                ram16_set(0x6D, ram16(0x6D) + 2);
                ind16_set(0x6A, y, a);
                y += 2;
                ram16_set(0x48, ram16(0x48) - 1);
            } while (ram16(0x48));
        }
        ram16_set(0x42, ram16(0x42) - 1);
        if (!ram16(0x42)) break;
    }
    c->a = a;
    c->y = y;
    SetNZ16(0);
    SetFlag(FC, fc);
    Ret_RTL();
}

/* CC:E95E  Clears the 16 slots (8 bytes) of the table at $7F:1000 and numbers +4 (n * 32). */
static void CCE95E(void)
{
    Cpu *c = g_cpu;
    SetM8(0);
    uint16_t x = 0, a = 0;
    ram16_set(0x40, 0);
    ram16_set(0x44, 0x10);
    do {
        ram16_set(0x7F1000 + x, 0);
        ram16_set(0x7F1002 + x, 0);
        ram16_set(0x7F1006 + x, 0);
        a = (ram16(0x40) & 0xFF) << 5;
        ram16_set(0x7F1004 + x, a);
        x += 8;
        ram16_set(0x40, ram16(0x40) + 1);
        ram16_set(0x44, ram16(0x44) - 1);
    } while (ram16(0x44));
    c->a = a;
    c->x = x;
    SetNZ16(0);
    SetFlag(FC, 0);
    Ret_RTL();
}

/* VRAM helpers for the menu block drawers. */
static void cc_vaddr(uint16_t v) { ppu_w(0x2116, v & 0xFF); ppu_w(0x2117, v >> 8); }
static void cc_vword(uint16_t v) { ppu_w(0x2118, v & 0xFF); ppu_w(0x2119, v >> 8); }

/* CC:6C2B  4 cursor rows at CC:6CBA+$46, tile pair from CC:6B9E (selected row animates). */
static void CC6C2B(void)
{
    Cpu *c = g_cpu;
    uint16_t x0 = c->x;
    SetM8(0);
    load_cv();
    ppu_w(0x2115, 0x80);
    ram16_set(0x42, 0);
    do {
        uint16_t i = ram16(0x42);
        uint16_t v = adc16(PeekLong16(0xCC6CBA + i * 2), ram16(0x46), 0);
        ram16_set(0x40, v);
        cc_vaddr(v);
        ram16_set(0x40, 4);
        if (i == ind16(0x70, 0)) ram16_set(0x40, (ram16(0x7F4006) >> 3) & 3);
        uint16_t s = (ram16(0x40) & 7) << 1;
        uint16_t w = PeekLong16(0xCC9575 + PeekLong8(0xCC6B9E + s) * 2);
        ram16_set(0x40, w);
        cc_vword(w);
        w = PeekLong16(0xCC9575 + PeekLong8(0xCC6B9F + s) * 2);
        ram16_set(0x40, w);
        cc_vword(w);
        ram16_set(0x42, i + 1);
    } while (ram16(0x42) != 4);
    c->a = 4;
    c->x = x0;
    SetNZ16(x0);
    SetFlag(FC, 1);
    SetFlag(FV, fv);
    Ret_RTL();
}

/* CC:44EE  Same idea with 2 rows (CC:4564 addresses, tile bytes CC:4568, tiles C7:C89A). */
static void CC44EE(void)
{
    Cpu *c = g_cpu;
    uint16_t x0 = c->x;
    SetM8(0);
    load_cv();
    ppu_w(0x2115, 0x80);
    ram16_set(0x42, 0);
    do {
        uint16_t i = ram16(0x42);
        uint16_t v = PeekLong16(0xCC4564 + i * 2);
        ram16_set(0x40, v);
        cc_vaddr(v);
        ram16_set(0x40, 4);
        if (i == ind16(0x70, 0)) ram16_set(0x40, (ram16(0x7F4006) >> 3) & 3);
        ram16_set(0x40, ram16(0x40) & 7);
        uint16_t s = adc16(i << 3, ram16(0x40), 0);
        uint16_t w = PeekLong16(0xC7C89A + PeekLong8(0xCC4568 + s) * 2);
        ram16_set(0x40, w);
        cc_vword(w);
        ram16_set(0x42, i + 1);
    } while (ram16(0x42) != 2);
    c->a = 2;
    c->x = x0;
    SetNZ16(x0);
    SetFlag(FC, 1);
    SetFlag(FV, fv);
    Ret_RTL();
}

/* CC:6CC2  Cursor frame: one tile at $408B+$46, then 2 animated tiles. */
static void CC6CC2(void)
{
    Cpu *c = g_cpu;
    uint16_t x0 = c->x;
    SetM8(0);
    load_cv();
    uint16_t v = adc16(0x408B, ram16(0x46), 0);
    ram16_set(0x40, v);
    cc_vaddr(v);
    ppu_w(0x2115, 0x80);
    uint16_t w = PeekLong16(0xCC9575 + PeekLong8(0xCC6D6B + (ind16(0x70, 0) & 0xF)) * 2);
    ram16_set(0x40, w);
    cc_vword(w);
    ram16_set(0x42, 0);
    do {
        uint16_t i = ram16(0x42);
        v = adc16(PeekLong16(0xCC6D5F + i * 2), ram16(0x46), 0);
        ram16_set(0x40, v);
        cc_vaddr(v);
        ram16_set(0x40, (ram16(0x7F4006) >> 2) & 6);
        uint16_t s = adc16(ram16(0x40), i, 0) & 0xF;
        w = PeekLong16(0xCC9575 + PeekLong8(0xCC6D63 + s) * 2);
        ram16_set(0x40, w);
        cc_vword(w);
        ram16_set(0x42, i + 1);
    } while (ram16(0x42) != 2);
    c->a = 2;
    c->x = x0;
    SetNZ16(x0);
    SetFlag(FC, 1);
    SetFlag(FV, fv);
    Ret_RTL();
}

/* CC:661F / CC:69C1  4 rows of 3 tiles: addresses from the table tbl + $46, tile numbers from
 * the 3-byte records at [$73] / [$6D] (+1 + count*3 skip), tiles via CC:9575. */
static void cc_rows3(uint32_t tbl)
{
    Cpu *c = g_cpu;
    uint16_t x0 = c->x, y = 0;
    SetM8(0);
    load_cv();
    ppu_w(0x2115, 0x80);
    ram16_set(0x42, 0);
    do {
        uint16_t i = ram16(0x42);
        uint16_t v = adc16(PeekLong16(tbl + i * 2), ram16(0x46), 0);
        ram16_set(0x40, v);
        cc_vaddr(v);
        y = i * 3;
        ram16_set(0x6A, ind16(0x73, y));
        ram16_set(0x6B, ind16(0x73, y + 1));
        uint16_t n = ind16(0x6A, 0);
        ram16_set(0x44, n);
        ram16_set(0x6A, ind16(0x6D, y));
        y++;
        ram16_set(0x6B, ind16(0x6D, y));
        ram16_set(0x6A, ram16(0x6A) + 1);
        uint16_t a = adc16(n << 1, n, 0);
        a = adc16(a, ram16(0x6A), 0);
        ram16_set(0x6A, a);
        for (int k = 0; k < 3; k++) {
            uint16_t w = PeekLong16(0xCC9575 + ind8(0x6A, 0) * 2);
            ram16_set(0x40, w);
            ram16_set(0x6A, ram16(0x6A) + 1);
            cc_vword(w);
        }
        ram16_set(0x42, i + 1);
    } while (ram16(0x42) != 4);
    c->a = 4;
    c->x = x0;
    c->y = y;
    SetNZ16(x0);
    SetFlag(FC, 1);
    SetFlag(FV, fv);
    Ret_RTL();
}
static void CC661F(void) { cc_rows3(0xCC6816); }
static void CC69C1(void) { cc_rows3(0xCC6A82); }

/* CC:6105  Unpacks 8 KB at [$6A] into VRAM word pairs: (0, high nibble), (0, low nibble). */
static void CC6105(void)
{
    Cpu *c = g_cpu;
    SetM8(1);
    ppu_w(0x2115, 0x80);
    ppu_w(0x2116, 0);
    ppu_w(0x2117, 0);
    uint16_t y = 0;
    uint8_t v = 0;
    do {
        ppu_w(0x2118, 0);
        v = ind8(0x6A, y);
        ppu_w(0x2119, v >> 4);
        ppu_w(0x2118, 0);
        v = ind8(0x6A, y) & 0x0F;
        ppu_w(0x2119, v);
        y++;
    } while (y != 0x2000);
    c->a = (c->a & 0xFF00) | v;
    c->y = y;
    SetNZ16(0);
    SetFlag(FC, 1);
    Ret_RTL();
}

/* CC:7DED  Writes (reg, value) byte pairs from CC:7E0A (FF ends) to $2100+reg. */
static void CC7DED(void)
{
    Cpu *c = g_cpu;
    uint16_t x0 = c->x;
    uint8_t x = 0, y = c->y & 0xFF, a;
    for (;;) {
        a = PeekLong8(0xCC7E0A + x);
        if (a == 0xFF) break;
        y = a;
        x++;
        uint8_t v = PeekLong8(0xCC7E0A + x);
        x++;
        ppu_w(0x2100 + y, v);
    }
    c->a = (c->a & 0xFF00) | 0xFF;
    c->y = y;
    c->x = x0;
    SetM8(0);
    SetNZ16(x0);
    SetFlag(FC, 1);
    Ret_RTL();
}


/* CC:EAC4  BossEngineTick: clears BossTouchP1; when a boss exists runs the controller ($1000) and
 * every object of the list starting at $1040 (next link at +6, $FFFF ends) through their code
 * pointers, then ScanEntries; BossP1Invuln forces P1's +$EF to $FF. A frame driver (the boss
 * objects may wait for a frame): resumable, return addresses are those of the original JSLs. */
static void CCEAC4(void)
{
    Cpu *c = g_cpu;
    uint16_t a, x;
    CO_BEGIN;
    SetM8(0);
    ram16_set(0x1C78, 0);
    a = ram16(0x1000);
    if (!a) { c->a = a; SetNZ16(a); Ret_RTL(); return; }
    ram16_set(0x1C7A, ram16(0x1C7A) + 1);
    ram16_set(0x1C8A, 0x2200);
    ram8_set(0x1C8C, 0x7E);
    c->x = 0x1000;
    ram16_set(0x6A, ram16(0x1000));
    a = ram16(0x1001);
    ram16_set(0x6B, a);
    c->a = a;
    SetNZ16(a);
    CO_CALL(0xCC03E1, 0xCCEB03);
    SetM8(0);
    c->x = 0x1040;
    SetNZ16(0x1040);
    for (;;) {
        SetM8(0);
        x = c->x;
        ram16_set(0x6A, ram16(x));
        a = ram16(x + 1);
        ram16_set(0x6B, a);
        c->a = a;
        SetNZ16(a);
        CO_CALL(0xCC03E1, 0xCCEB14);
        SetM8(0);
        x = c->x;
        a = ram16(x + 6);
        c->x = a;
        a++;
        c->a = a;
        SetNZ16(a);
        if (a) continue;
        break;
    }
    CO_CALL(0xCCE7AF, 0xCCEB20);
    SetM8(0);
    a = ram16(0x1C72);
    c->a = a;
    SetNZ16(a);
    if (!a) { Ret_RTL(); return; }
    SetM8(1);
    ram8_set(0x7E80EF, 0xFF);
    c->a = (a & 0xFF00) | 0xFF;
    SetNZ8(0xFF);
    Ret_RTL();
    CO_END;
}
/* CC:5A92  Random number: table index $7F4008 (0..$36) steps by 1; result = index ^ word at
 * CC:5ACE+index; $7F400A = previous index - $18 (wrapped). */
static uint16_t cc_rng(void)
{
    uint16_t s = ram16(0x7F4008);
    uint16_t t = sbc16(s, 0x18, 1);
    if (!fc) t = adc16(t, 0x37, 0);
    ram16_set(0x7F400A, t);
    uint16_t r = s ^ PeekLong16(0xCC5ACE + s);
    uint16_t n = s + 1;
    ram16_set(0x7F4008, n);
    fc = n >= 0x37;
    if (fc) ram16_set(0x7F4008, 0);
    return r;
}
static void CC5A92(void)
{
    Cpu *c = g_cpu;
    SetM8(0);
    load_cv();
    uint16_t r = cc_rng();
    c->a = r;
    SetNZ16(r);
    store_cv();
    Ret_RTL();
}

/* CC:5A61  Random 16x16 -> 32-bit multiply: random word * Y; returns the high word in A
 * ($40 = high, $42 = low). */
static void CC5A61(void)
{
    Cpu *c = g_cpu;
    SetM8(0);
    load_cv();
    uint16_t r = cc_rng();
    ram16_set(0x40, r);
    ram16_set(0x42, c->y);
    ram16_set(0x4A, r);
    ram16_set(0x4C, c->y);
    ram16_set(0x40, 0);
    ram16_set(0x42, 0);
    uint16_t y = 0x10;
    do {
        uint16_t m = ram16(0x4A);
        fc = m & 1;
        ram16_set(0x4A, m >> 1);
        if (!fc) {
            /* bcc: skip the add */
        } else {
            uint16_t s = adc16(ram16(0x40), ram16(0x4C), 0);
            ram16_set(0x40, s);
        }
        m = ram16(0x40);
        int c1 = m & 1;
        ram16_set(0x40, m >> 1);
        m = ram16(0x42);
        fc = m & 1;
        ram16_set(0x42, (m >> 1) | (c1 << 15));
        y--;
    } while (y);
    uint16_t a = ram16(0x40);
    c->a = a;
    c->y = 0;
    SetNZ16(a);
    store_cv();
    Ret_RTL();
}


/* CC:9EAA  Spawns a boss spark object (script CC:9EE4, priority $60) when the HP at $20,x is
 * below 5 and the frame counter $36 is aligned (mask 7 when HP < 3, else $1F). */
static void CC9EAA(void)
{
    Cpu *c = g_cpu;
    uint16_t x = c->x;
    SetM8(0);
    load_cv();
    uint16_t hp = ram16(0x20 + x);
    uint16_t r = cmp16(hp, 5);
    if (fc) { c->a = hp; SetNZ16(r); store_cv(); Ret_RTL(); return; }
    uint16_t m = 0x1F;
    ram16_set(0x40, m);
    r = cmp16(hp, 3);
    if (!fc) { m = 7; ram16_set(0x40, m); }
    uint16_t a = ram16(0x36) & m;
    c->a = a;
    SetNZ16(a);
    if (a) { store_cv(); Ret_RTL(); return; }
    ram16_set(0x6A, 0x9EE4);
    ram8_set(0x6C, 0xCC);
    ram8_set(0x40, 0x60);
    c->a = 0x9E60;
    SetM8(1);
    SetNZ8(0x60);
    store_cv();
    CallLong(0xCCE655);
    Ret_RTL();
}

/* CC:9E5F  Boss touches P1 through either of two boxes: sets bit 1 or bit 0 of $32,x, carry set. */
static void CC9E5F(void)
{
    Cpu *c = g_cpu;
    uint16_t x = c->x;
    SetM8(0);
    ram16_set(0x6D, 0x9EA2);
    c->a = 0x9ECC;
    ram8_set(0x6F, 0xCC);
    SetM8(1);
    SetNZ8(0xCC);
    cc_boxhasp1();
    if (GetFlag(FC)) {
        SetM8(1);
        uint8_t v = ram8(0x32 + x) | 2;
        ram8_set(0x32 + x, v);
        c->a = (c->a & 0xFF00) | v;
        SetNZ8(v);
        SetFlag(FC, 1);
        Ret_RTL();
        return;
    }
    SetM8(0);
    ram16_set(0x6D, 0x9E9A);
    c->a = 0x9E9A;
    ram8_set(0x6F, 0xCC);
    c->a = 0x9ECC;
    SetM8(1);
    SetNZ8(0xCC);
    cc_boxhasp1();
    if (!GetFlag(FC)) { Ret_RTL(); return; }
    SetM8(1);
    uint8_t v = ram8(0x32 + x) | 1;
    ram8_set(0x32 + x, v);
    c->a = (c->a & 0xFF00) | v;
    SetNZ8(v);
    SetFlag(FC, 1);
    Ret_RTL();
}

/* CC:7BC3  Blits an 8x8 block of tiles: bytes at [$6A] (8 per row, then +8) index the word table
 * at [$6D] (priority bit $2000 cleared); VRAM row start $44 (+$20 per row). */
static void CC7BC3(void)
{
    Cpu *c = g_cpu;
    uint16_t y = 0;
    SetM8(1);
    load_cv();
    ram8_set(0x43, 0);
    do {
        ppu_w(0x2116, ram8(0x44));
        ppu_w(0x2117, ram8(0x45));
        ram8_set(0x42, 0);
        do {
            uint16_t p = ram16(0x6A);
            uint8_t b = ind8(0x6A, 0);
            ram16_set(0x6A, p + 1);
            y = (uint16_t)(b << 1);
            uint16_t w = ind16(0x6D, y) & 0xDFFF;
            ram16_set(0x40, w);
            ppu_w(0x2118, w & 0xFF);
            ppu_w(0x2119, w >> 8);
            ram8_set(0x42, ram8(0x42) + 1);
        } while (ram8(0x42) != 8);
        ram16_set(0x44, adc16(ram16(0x44), 0x20, 0));
        uint16_t a = adc16(ram16(0x6A), 8, 0);
        ram16_set(0x6A, a);
        c->a = a;
        ram8_set(0x43, ram8(0x43) + 1);
    } while (ram8(0x43) != 8);
    c->a = (c->a & 0xFF00) | 8;
    c->y = y;
    SetNZ8(0);
    SetFlag(FC, 1);
    SetFlag(FV, fv);
    Ret_RTL();
}

/* CC:55F4  Two DMAs to VRAM: $42/$43 address, source [$6A] size $44/$45; the second goes to
 * address+$100 with the source +$200. */
static void CC55F4(void)
{
    Cpu *c = g_cpu;
    SetM8(1);
    ppu_w(0x2115, 0x80);
    ram8_set(0x40, 0x01);
    ram8_set(0x41, 0x18);
    ppu_w(0x4300, 0x01);
    ppu_w(0x4301, 0x18);
    ppu_w(0x2116, ram8(0x42));
    ppu_w(0x2117, ram8(0x43));
    ppu_w(0x4302, ram8(0x6A));
    ppu_w(0x4303, ram8(0x6B));
    ppu_w(0x4304, ram8(0x6C));
    ppu_w(0x4305, ram8(0x44));
    ppu_w(0x4306, ram8(0x45));
    ppu_w(0x420B, 1);
    ppu_w(0x2116, ram8(0x42));
    ppu_w(0x2117, ram8(0x43) + 1);
    ppu_w(0x4302, ram8(0x6A));
    ppu_w(0x4303, ram8(0x6B) + 2);
    ppu_w(0x4304, ram8(0x6C));
    ppu_w(0x4305, ram8(0x44));
    ppu_w(0x4306, ram8(0x45));
    ppu_w(0x420B, 1);
    c->a = (c->a & 0xFF00) | 1;
    SetNZ8(1);
    Ret_RTL();
}

/* CC:EB31  BossEngineReset: clears $1000-$17FF, builds the empty list (head $1040, tail $1080). */
static void CCEB31(void)
{
    Cpu *c = g_cpu;
    SetM8(0);
    for (uint16_t x = 0x1000; x < 0x1800; x += 2) ram16_set(x, 0);
    ram16_set(0x1040, 0xEB8E);
    ram8_set(0x1042, 0xCC);
    ram8_set(0x1043, 0);
    ram16_set(0x1044, 0);
    ram16_set(0x1046, 0x1080);
    ram16_set(0x1080, 0xEB8E);
    ram8_set(0x1082, 0xCC);
    ram8_set(0x1083, 0xFF);
    ram16_set(0x1084, 0x1040);
    ram16_set(0x1086, 0xFFFF);
    c->a = 0xFFFF;
    c->x = 0x1800;
    SetNZ16(0xFFFF);
    SetFlag(FC, 1);
    Ret_RTL();
}

/* CC:14C0  Password screen button repeat counter ($1CCF), sound $0D when held long enough. */
static void CC14C0(void)
{
    Cpu *c = g_cpu;
    SetM8(0);
    load_cv();
    uint16_t v = ram16(0x1CCF) + 1;
    ram16_set(0x1CCF, v);
    uint16_t r = cmp16(v, 0x20);
    if (!fc) {
        uint16_t w = ram16(0x7F4032);
        c->a = w;
        SetNZ16(w);
        if (!(w & 0x40)) {
            SetFlag(FZ, 1);
            store_cv();
            Ret_RTL();
            return;
        }
        uint16_t o = ram16(0x1CCF);
        ram16_set(0x1CCF, 0);
        c->a = o;
        SetNZ16(o);
        r = cmp16(o, 7);
        if (fc) {
            r = cmp16(o, 0x0A);
            if (!fc) {
                uint16_t n = ram16(0x1CD1) + 1;
                ram16_set(0x1CD1, n);
                c->a = n;
                r = cmp16(n, 0x30);
                SetNZ16(r);
                if (!fc) { store_cv(); Ret_RTL(); return; }
                ram16_set(0x1CB5, 0xFFFF);
                c->a = 0x0D;
                SetNZ16(0x0D);
                store_cv();
                CallLong(0xCC815D);
                SetM8(0);
                load_cv();
            }
        }
    }
    ram16_set(0x1CCF, 0);
    ram16_set(0x1CD1, 0);
    c->a = 0;
    SetNZ16(0);
    store_cv();
    Ret_RTL();
}


/* CC:7CC2  DMA of 8 KB from [$6A] to VRAM address $40 (word increment). */
static void CC7CC2(void)
{
    Cpu *c = g_cpu;
    SetM8(1);
    ppu_w(0x2116, ram8(0x40));
    ppu_w(0x2117, ram8(0x41));
    ppu_w(0x2115, 0x80);
    ppu_w(0x4300, 0x01);
    ppu_w(0x4301, 0x18);
    ppu_w(0x4302, ram8(0x6A));
    ppu_w(0x4303, ram8(0x6B));
    ppu_w(0x4304, ram8(0x6C));
    ppu_w(0x4305, 0x00);
    ppu_w(0x4306, 0x20);
    ppu_w(0x420B, 0x01);
    c->a = (c->a & 0xFF00) | 1;
    SetNZ8(1);
    Ret_RTL();
}

/* CC:7C4B  Loads 8 + 4 compressed 8 KB VRAM banks from the 3-byte pointers at [$70]++:
 * UnpackRuns -> $7F:2000, then CC7CC2 to VRAM $0000.. ($1000 steps up to $4000), then the same
 * from $6000 up to $8000. */
static void CC7C4B(void)
{
    Cpu *c = g_cpu;
    SetM8(0);
    load_cv();
    ram16_set(0x40, 0);
    uint16_t a = 0;
    for (int pass = 0; pass < 2; pass++) {
        if (pass) ram16_set(0x40, 0x6000);
        do {
            a = ind16(0x70, 0);
            ram16_set(0x6D, a);
            ram16_set(0x70, ram16(0x70) + 1);
            a = ind16(0x70, 0);
            ram16_set(0x6E, a);
            ram16_set(0x70, ram16(0x70) + 2);
            c->a = a;
            SetNZ16(ram16(0x70));
            store_cv();
            CallLong(0xCC7D95);
            SetM8(0);
            ram16_set(0x6A, 0x2000);
            ram8_set(0x6C, 0x7F);
            c->a = 0x207F;
            SetM8(1);
            SetNZ8(0x7F);
            CallLong(0xCC7CC2);
            SetM8(0);
            load_cv();
            a = adc16(ram16(0x40), 0x1000, 0);
            ram16_set(0x40, a);
            c->a = a;
            cmp16(a, pass ? 0x8000 : 0x4000);
        } while (a != (pass ? 0x8000 : 0x4000));
    }
    SetNZ16(0);
    store_cv();
    SetFlag(FC, 1);
    Ret_RTL();
}

/* CC:7B24  Blits a 16x16 tile block: bytes at [$6A] index the word table [$6D]; tiles with
 * palette 1 ((attr & $1C) = 4) get a palette from $7E5C3E (animated); VRAM row start $44 (+$20). */
static void CC7B24(void)
{
    Cpu *c = g_cpu;
    uint16_t y = 0, a = 0;
    SetM8(1);
    load_cv();
    ram8_set(0x43, 0);
    do {
        ppu_w(0x2116, ram8(0x44));
        ppu_w(0x2117, ram8(0x45));
        ram8_set(0x42, 0);
        do {
            uint16_t p = ram16(0x6A);
            uint8_t b = ind8(0x6A, 0);
            ram16_set(0x6A, p + 1);
            y = (uint16_t)(b << 1);
            ram16_set(0x40, ind16(0x6D, y));
            if ((ram8(0x41) & 0x1C) == 0x04) {
                uint8_t h = ram8(0x41) & 0xE3;
                ram8_set(0x41, h);
                h |= (uint8_t)(((ram8(0x7E5C3E) & 3) + 1) << 2);
                ram8_set(0x41, h);
            }
            ppu_w(0x2118, ram8(0x40));
            ppu_w(0x2119, ram8(0x41));
            ram8_set(0x42, ram8(0x42) + 1);
        } while (ram8(0x42) != 0x10);
        a = adc16(ram16(0x44), 0x20, 0);
        ram16_set(0x44, a);
        ram8_set(0x43, ram8(0x43) + 1);
    } while (ram8(0x43) != 0x10);
    c->a = (a & 0xFF00) | 0x10;
    c->y = y;
    SetNZ8(0);
    SetFlag(FC, 1);
    SetFlag(FV, fv);
    Ret_RTL();
}

/* CC:7A64  Draws a list of tile blocks: header [$70] = tile table pointer ($6D); then records of
 * {source pointer (3 bytes), VRAM address word} each drawn with BlockToVram; a zero pointer ends. */
static void cc_blocklist(uint32_t callee)
{
    Cpu *c = g_cpu;
    SetM8(1);
    ppu_w(0x2115, 0x80);
    SetM8(0);
    ram16_set(0x6D, ind16(0x70, 0));
    ram16_set(0x70, ram16(0x70) + 1);
    ram16_set(0x6E, ind16(0x70, 0));
    ram16_set(0x70, ram16(0x70) + 2);
    for (;;) {
        uint16_t w = ind16(0x70, 0);
        ram16_set(0x6A, w);
        ram16_set(0x70, ram16(0x70) + 1);
        w = ind16(0x70, 0);
        ram16_set(0x6B, w);
        uint16_t o = w | ram16(0x6A);
        c->a = o;
        SetNZ16(o);
        if (!o) { Ret_RTL(); return; }
        ram16_set(0x70, ram16(0x70) + 2);
        w = ind16(0x70, 0);
        ram16_set(0x44, w);
        ram16_set(0x70, ram16(0x70) + 2);
        c->a = w;
        SetNZ16(ram16(0x70));
        CallLong(callee);
        SetM8(0);
    }
}

/* CC:613A  Copies 32 rows of 32 bytes from [$6A] to VRAM (byte writes, VMAIN 0), row start $40 (+$80). */
static void CC613A(void)
{
    Cpu *c = g_cpu;
    SetM8(1);
    ppu_w(0x2115, 0x00);
    uint16_t y = 0;
    ram16_set(0x40, 0);
    ram8_set(0x43, 0x20);
    uint16_t a = 0;
    do {
        ppu_w(0x2116, ram8(0x40));
        ppu_w(0x2117, ram8(0x41));
        ram8_set(0x42, 0x20);
        do {
            ppu_w(0x2118, ind8(0x6A, y));
            y++;
            ram8_set(0x42, ram8(0x42) - 1);
        } while (ram8(0x42));
        a = adc16(ram16(0x40), 0x80, 0);
        ram16_set(0x40, a);
        ram8_set(0x43, ram8(0x43) - 1);
    } while (ram8(0x43));
    c->a = a;
    c->y = y;
    SetNZ8(0);
    SetFlag(FC, fc);
    SetFlag(FV, fv);
    Ret_RTL();
}

/* CC:43E2  Two VRAM tile writes at $40C7: tiles C7:C89A[ CC:4455 / CC:4456 [ (($7F0020,x & $FC0) >> 5) ] ]. */
static void CC43E2(void)
{
    Cpu *c = g_cpu;
    uint16_t x = c->x, w = 0;
    SetM8(1);
    ppu_w(0x2115, 0x80);
    SetM8(0);
    ram16_set(0x40, 0x40C7);
    ppu_w(0x2116, 0xC7);
    ppu_w(0x2117, 0x40);
    for (int k = 0; k < 2; k++) {
        uint16_t i = (ram16(0x7F0020 + x) & 0x0FC0) >> 5;
        w = PeekLong16(0xC7C89A + PeekLong8(0xCC4455 + k + i) * 2);
        ram16_set(0x40, w);
        ppu_w(0x2118, w & 0xFF);
        ppu_w(0x2119, w >> 8);
    }
    SetM8(1);
    c->a = (w & 0xFF00) | (w >> 8);
    SetNZ8(w >> 8);
    SetFlag(FC, 0);
    Ret_RTL();
}


/* CC:4BB8  $7F402A = 1 when the four words $7E5E66/68/6A/6C are all nonzero, else 0 (A = same). */
static void CC4BB8(void)
{
    Cpu *c = g_cpu;
    SetM8(0);
    ram16_set(0x7F402A, 0);
    static const uint16_t cell[4] = { 0x5E66, 0x5E68, 0x5E6A, 0x5E6C };
    for (int i = 0; i < 4; i++) {
        if (!ram16(0x7E0000 + cell[i])) { c->a = 0; SetNZ16(0); Ret_RTL(); return; }
    }
    ram16_set(0x7F402A, 1);
    c->a = 1;
    SetNZ16(1);
    Ret_RTL();
}

/* CC:51E6  $7F002E,x += $7F002C,x clamped to [$F900, $0700) (signed). */
static void CC51E6(void)
{
    Cpu *c = g_cpu;
    uint16_t x = c->x;
    SetM8(0);
    load_cv();
    uint16_t s = adc16(ram16(0x7F002C + x), ram16(0x7F002E + x), 0);
    ram16_set(0x7F002E + x, s);
    uint16_t r;
    if (!(s & 0x8000)) {
        r = cmp16(s, 0x0700);
        if (!fc) { c->a = s; SetNZ16(r); store_cv(); Ret_RTL(); return; }
        ram16_set(0x7F002E + x, 0x0700);
        c->a = 0x0700;
        SetNZ16(0x0700);
        store_cv();
        Ret_RTL();
        return;
    }
    r = cmp16(s, 0xF900);
    if (fc) { c->a = s; SetNZ16(r); store_cv(); Ret_RTL(); return; }
    ram16_set(0x7F002E + x, 0xF900);
    c->a = 0xF900;
    SetNZ16(0xF900);
    store_cv();
    Ret_RTL();
}

/* CC:29DF  Copies 4 bytes (three overlapping word writes) from a source chosen by $44&3 and
 * the record of [$6D] & 15, to the destination in [$73]. */
static void CC29DF(void)
{
    Cpu *c = g_cpu;
    SetM8(0);
    uint16_t y = ram16(0x44) & 3;
    ram16_set(0x40, y);
    y *= 3;
    ram16_set(0x6A, 0x2A53);
    ram8_set(0x6C, 0xCC);
    ram16_set(0x70, 0x2A77);
    ram8_set(0x72, 0xCC);
    ram16_set(0x6D, ind16(0x6A, y));
    ram16_set(0x73, ind16(0x70, y));
    y++;
    ram16_set(0x6E, ind16(0x6A, y));
    ram16_set(0x74, ind16(0x70, y));
    y = ind16(0x6D, 0) & 0xF;
    ram16_set(0x40, y);
    y *= 3;
    ram16_set(0x6A, 0x2A83);
    ram8_set(0x6C, 0xCC);
    ram16_set(0x70, ind16(0x6A, y));
    y++;
    ram16_set(0x71, ind16(0x6A, y));
    uint16_t a = 0;
    for (int k = 0; k < 3; k++) {
        a = ind16(0x70, 0);
        ind16_set(0x73, 0, a);
        if (k < 2) {
            ram16_set(0x70, ram16(0x70) + 1);
            ram16_set(0x73, ram16(0x73) + 1);
        }
    }
    c->a = a;
    c->y = y;
    SetNZ16(a);
    SetFlag(FC, 0);
    SetFlag(FV, 0);
    Ret_RTL();
}

/* CC:37B5  Every other frame ($7F4006 bit 0): $7F4024++ (BG scroll). */
static void CC37B5(void)
{
    Cpu *c = g_cpu;
    SetM8(0);
    uint16_t a = ram16(0x7F4006) & 1;
    if (!a) { c->a = 0; SetNZ16(0); Ret_RTL(); return; }
    a = ram16(0x7F4024) + 1;
    ram16_set(0x7F4024, a);
    c->a = a;
    SetNZ16(a);
    Ret_RTL();
}

/* CC:2722  Ends the boss invulnerability: BossP1Invuln = 0, P1's +$EF restored from the saved hearts. */
static void CC2722(void)
{
    Cpu *c = g_cpu;
    SetM8(0);
    uint16_t a = ram16(0x1C72);
    if (!a) { c->a = 0; SetNZ16(0); Ret_RTL(); return; }
    ram16_set(0x1C72, 0);
    uint8_t h = ram8(0x1C74);
    ram8_set(0x7E80EF, h);
    c->a = h;
    SetNZ8(h);
    SetM8(0);
    Ret_RTL();
}

/* CC:28FC  Copies 6 words from C4:7BC5 to $7E:2446. */
static void CC28FC(void)
{
    Cpu *c = g_cpu;
    SetM8(0);
    ram16_set(0x6A, 0x7BC5);
    ram8_set(0x6C, 0xC4);
    ram16_set(0x6D, 0x2446);
    ram8_set(0x6F, 0x7E);
    uint16_t a = 0;
    for (int k = 0; k < 6; k++) {
        a = ind16(0x6A, 0);
        ind16_set(0x6D, 0, a);
        ram16_set(0x6A, ram16(0x6A) + 2);
        ram16_set(0x6D, ram16(0x6D) + 2);
    }
    c->a = a;
    c->y = 0;
    SetNZ16(0);
    Ret_RTL();
}

/* CC:DCA5  Object sprite draw with an OAM buffer switch: objects below P1 ($14,x < $7E8018) are
 * drawn into the buffer at $7E:2300 instead of $7E:2200 (except the $D813 object with $30,x set). */
static void CCDCA5(void)
{
    Cpu *c = g_cpu;
    uint16_t x = c->x;
    SetM8(0);
    load_cv();
    uint16_t a = ram16(x);
    uint16_t r = cmp16(a, 0xD813);
    if (a == 0xD813) {
        a = ram16(0x30 + x);
        c->a = a;
        SetNZ16(a);
        if (a) { store_cv(); JumpLong(0xCCE4BE); return; }
    }
    uint16_t lim = ram16(0x7E8018);
    ram16_set(0x40, lim);
    a = ram16(0x14 + x);
    c->a = a;
    r = cmp16(a, lim);
    SetNZ16(r);
    if (fc) { store_cv(); JumpLong(0xCCE4BE); return; }
    uint16_t o1 = ram16(0x1C8A), o2 = ram16(0x1C8B);
    ram16_set(0x1C8A, 0x2300);
    ram8_set(0x1C8C, 0x7E);
    c->a = 0x237E;
    SetM8(1);
    SetNZ8(0x7E);
    store_cv();
    CallLong(0xCCE4BE);
    SetM8(0);
    ram16_set(0x1C8B, o2);
    ram16_set(0x1C8A, o1);
    c->a = o1;
    SetNZ16(o1);
    Ret_RTL();
}

/* CC:5032  Draws [$6A] (count) copies of an animation record's pieces, moving X by $20 each. */
static void CC5032(void)
{
    Cpu *c = g_cpu;
    SetM8(0);
    uint16_t n = ind16(0x6A, 0);
    if (!n) { c->a = 0; SetNZ16(0); Ret_RTL(); return; }
    ram16_set(0x40, n);
    int skip = ram16(0x7F402A) != 0;
    uint16_t a = 0;
    for (;;) {
        if (!skip) {
            uint16_t keep = ram16(0x40);
            c->a = keep;
            SetNZ16(keep);
            CallLong(0xCC72EA);
            SetM8(0);
            ram16_set(0x40, keep);
        }
        skip = 0;
        uint16_t x = c->x;
        a = adc16(0x20, ram16(0x7F0011 + x), 0);
        ram16_set(0x7F0011 + x, a);
        uint16_t v = ram16(0x40) - 1;
        ram16_set(0x40, v);
        if (!v) break;
    }
    c->a = a;
    SetNZ16(0);
    SetFlag(FC, fc);
    SetFlag(FV, fv);
    Ret_RTL();
}


/* CC:E49E  Starts an animation record at DP X from the script at [$6A] (like AnimStart, DP based). */
static void CCE49E(void)
{
    Cpu *c = g_cpu;
    uint16_t x = c->x;
    SetM8(1);
    uint8_t v = ind8(0x6A, 0);
    ram8_set(0x0B + x, v);
    ram8_set(0x0C + x, 0);
    uint16_t p = ram16(0x6A) + 1;
    ram16_set(0x6A, p);
    ram16_set(0x08 + x, p);
    ram8_set(0x0A + x, ram8(0x6C));
    v = ind8(0x6A, 3);
    ram8_set(0x0D + x, v);
    c->a = (p & 0xFF00) | v;
    c->y = 3;
    SetNZ8(v);
    Ret_RTL();
}

/* CC:E2F3  Scripted tilemap changes: $18,x counts down; at 0 the next 6-byte entry of the table
 * at [$79] ($16,x = index) gives a tilemap pointer ($73) and a new delay, then CCE32E runs. */
static void CCE2F3(void)
{
    Cpu *c = g_cpu;
    uint16_t x = c->x, y;
    SetM8(0);
    load_cv();
    uint16_t a = ram16(0x18 + x);
    c->a = a;
    SetNZ16(a);
    if (a) {
        uint16_t r = a - 1;
        ram16_set(0x18 + x, r);
        SetNZ16(r);
        if (r) { Ret_RTL(); return; }
        uint16_t n = ram16(0x16 + x) + 1;
        ram16_set(0x16 + x, n);
        a = n;
        fc = a >> 15; a <<= 1;
        ram16_set(0x40, a);
        fc = a >> 15; a <<= 1;
        a = adc16(a, ram16(0x40), 0);
        y = a;
        uint16_t w = ind16(0x79, y) | ind16(0x79, y + 1);
        c->a = w;
        c->y = y + 1;
        SetNZ16(w);
        store_cv();
        if (!w) ram16_set(0x16 + x, 0);
        Ret_RTL();
        return;
    }
    a = ram16(0x16 + x);
    fc = a >> 15; a <<= 1;
    ram16_set(0x40, a);
    fc = a >> 15; a <<= 1;
    a = adc16(a, ram16(0x40), 0);
    y = a;
    ram16_set(0x73, ind16(0x79, y));
    y++;
    ram16_set(0x74, ind16(0x79, y));
    y += 2;
    a = ind16(0x79, y);
    ram16_set(0x18 + x, a);
    c->a = a;
    c->y = y;
    SetNZ16(a);
    store_cv();
    JumpLong(0xCCE32E);
}

/* CC:E7D4  Fade slot at $7F1000,x (8 bytes): every few frames (mask from CC:E94E) steps the
 * counter at +2 down by the amount CC:E93E; when it runs out, copies the 16 colours (+0 = source,
 * +4 = destination offset in $7E:2420, +6 = bank word); otherwise fades 16 colours with CCE88A. */
static void CCE7D4(void)
{
    Cpu *c = g_cpu;
    uint16_t x = c->x;
    SetM8(0);
    uint16_t w = ram16(0x7F1001 + x);
    uint16_t i = w & 0xF;
    c->y = i;
    uint8_t m = PeekLong8(0xCCE94E + i) & ram8(0x1C7A);
    SetM8(1);
    if (m) { c->a = m; SetNZ8(m); Ret_RTL(); return; }
    uint8_t step = PeekLong8(0xCCE93E + i);
    ram8_set(0x40, step);
    uint8_t v = cc_sbc8(ram8(0x7F1002 + x), step, 1);
    ram8_set(0x7F1002 + x, v);
    int borrow = !fc;
    SetM8(0);
    uint16_t dst = adc16(ram16(0x7F1004 + x), 0x2420, 0);
    ram16_set(0x6A, dst);
    ram8_set(0x6C, 0x7E);
    ram16_set(0x6D, ram16(0x7F1000 + x));
    ram16_set(0x6E, ram16(0x7F1006 + x));
    if (borrow) {
        ram8_set(0x7F1002 + x, 0);
        ram8_set(0x7F1003 + x, ram8(0x7F1003 + x) & 0xFE);
        cmp16(x, 0x10);
        uint16_t a = 0;
        for (int k = 0; k < 0x10; k++) {
            a = ind16(0x6D, 0);
            ind16_set(0x6A, 0, a);
            ram16_set(0x6D, ram16(0x6D) + 2);
            ram16_set(0x6A, ram16(0x6A) + 2);
        }
        c->a = 0;
        SetNZ16(0);
        SetFlag(FC, fc);
        SetFlag(FV, fv);
        Ret_RTL();
        return;
    }
    ram16_set(0x4A, 0x10);
    for (int k = 0; k < 0x10; k++) {
        c->a = 0x10;
        CallLong(0xCCE88A);
        SetM8(0);
        ram16_set(0x4A, ram16(0x4A) - 1);
    }
    SetNZ16(0);
    Ret_RTL();
}

/* CC:A247  Clears the 960 bytes at $7F:1080. */
static void CCA247(void)
{
    Cpu *c = g_cpu;
    SetM8(0);
    ram16_set(0x70, 0x1080);
    ram8_set(0x72, 0x7F);
    for (uint16_t y = 0; y < 0x3C0; y += 2) ram16_set(0x7F1080 + y, 0);
    c->a = 0;
    c->y = 0x3C0;
    SetNZ16(0);
    SetFlag(FC, 1);
    Ret_RTL();
}

/* CC:79CB / 79FE / 7A31  Sets up a menu block drawer call: $6D = value table, $70 = row cell,
 * $73 = value pointer table, $46 = VRAM offset, then draws with CC:661F or CC:69C1. */
static void cc_setup_draw(uint16_t p6d, uint16_t p70, uint16_t p73, uint16_t v46, uint32_t draw)
{
    Cpu *c = g_cpu;
    SetM8(0);
    ram16_set(0x6D, p6d);
    ram8_set(0x6F, 0xCC);
    ram16_set(0x70, p70);
    ram8_set(0x72, 0);
    ram16_set(0x73, p73);
    ram8_set(0x75, 0xCC);
    ram16_set(0x46, v46);
    c->a = v46;
    SetNZ16(v46);
    CallLong(draw);
    Ret_RTL();
}
static void CC79CB(void) { cc_setup_draw(0x682A, 0x1CC9, 0x681E, 0x0010, 0xCC661F); }
static void CC79FE(void) { cc_setup_draw(0x682A, 0x1CC9, 0x681E, 0x0600, 0xCC69C1); }
static void CC7A31(void) { cc_setup_draw(0x684C, 0x1CCB, 0x6840, 0x0400, 0xCC661F); }

/* CC:7982  Draws the three menu cursor columns. */
static void CC7982(void)
{
    Cpu *c = g_cpu;
    static const uint16_t cell[3] = { 0x1CC7, 0x1CC9, 0x1CCB };
    static const uint16_t off[3] = { 0x0000, 0x0010, 0x0400 };
    SetM8(0);
    for (int k = 0; k < 3; k++) {
        ram16_set(0x70, cell[k]);
        ram8_set(0x72, 0);
        ram16_set(0x46, off[k]);
        c->a = off[k];
        SetNZ16(off[k]);
        CallLong(0xCC6B07);
        SetM8(0);
    }
    Ret_RTL();
}

/* CC:29C5 / 2AB3 / 292B / 2C91 / 2BA8  Loops $44 = 0..3 over a block copier. */
static void cc_loop4(uint32_t sub, uint16_t v79)
{
    Cpu *c = g_cpu;
    SetM8(0);
    if (v79) {
        ram16_set(0x79, v79);
        ram8_set(0x7B, 0xCC);
    }
    ram16_set(0x44, 0);
    for (;;) {
        c->a = ram16(0x44);
        CallLong(sub);
        SetM8(0);
        uint16_t a = ram16(0x44) + 1;
        ram16_set(0x44, a);
        c->a = a;
        uint16_t r = cmp16(a, 4);
        SetNZ16(r);
        SetFlag(FC, fc);
        if (a == 4) break;
    }
    Ret_RTL();
}
static void CC29C5(void) { cc_loop4(0xCC29DF, 0); }
static void CC2AB3(void) { cc_loop4(0xCC2B01, 0x2A5F); }
static void CC292B(void) { cc_loop4(0xCC2952, 0x2A6B); }
static void CC2C91(void) { cc_loop4(0xCC2CB8, 0x2A6B); }
static void CC2BA8(void) { cc_loop4(0xCC2BC2, 0); }

/* Block copiers: record = entry ($44 & 3) of a table of 3-byte pointers (source: [$79] or a fixed
 * table; destination table dt); [rec] & 15 selects the 32 byte block at the table rt. */
static void cc_blk(int src79, uint16_t srctab, uint16_t dt, uint16_t rt, uint16_t len)
{
    Cpu *c = g_cpu;
    SetM8(0);
    uint16_t v = ram16(0x44) & 3;
    ram16_set(0x40, v);
    uint16_t y = v * 3;
    if (src79) {
        ram16_set(0x6A, ram16(0x79));
        ram8_set(0x6C, ram8(0x7B));
    } else {
        ram16_set(0x6A, srctab);
        ram8_set(0x6C, 0xCC);
    }
    ram16_set(0x70, dt);
    ram8_set(0x72, 0xCC);
    ram16_set(0x6D, ind16(0x6A, y));
    ram16_set(0x73, ind16(0x70, y));
    y++;
    ram16_set(0x6E, ind16(0x6A, y));
    ram16_set(0x74, ind16(0x70, y));
    v = ind16(0x6D, 0) & 0xF;
    ram16_set(0x40, v);
    y = v * 3;
    ram16_set(0x6A, rt);
    ram8_set(0x6C, 0xCC);
    ram16_set(0x70, ind16(0x6A, y));
    y++;
    ram16_set(0x71, ind16(0x6A, y));
    y = len;
    do {
        y -= 2;
        ind16_set(0x73, y, ind16(0x70, y));
    } while (y);
    c->a = 0;
    c->y = 0;
    SetNZ16(0);
    SetFlag(FC, 0);
    SetFlag(FV, 0);
    Ret_RTL();
}
static void CC2B01(void) { cc_blk(1, 0, 0x2B6C, 0x2B78, 0x20); }
static void CC2BC2(void) { cc_blk(0, 0x2A6B, 0x2C2E, 0x2C3A, 0x20); }

/* CC:2952  Like CC29DF, source table from [$79] and destinations at CC:2A77. */
static void CC2952(void)
{
    Cpu *c = g_cpu;
    SetM8(0);
    uint16_t v = ram16(0x44) & 3;
    ram16_set(0x40, v);
    uint16_t y = v * 3;
    ram16_set(0x6A, ram16(0x79));
    ram8_set(0x6C, ram8(0x7B));
    ram16_set(0x70, 0x2A77);
    ram8_set(0x72, 0xCC);
    ram16_set(0x6D, ind16(0x6A, y));
    ram16_set(0x73, ind16(0x70, y));
    y++;
    ram16_set(0x6E, ind16(0x6A, y));
    ram16_set(0x74, ind16(0x70, y));
    v = ind16(0x6D, 0) & 0xF;
    ram16_set(0x40, v);
    y = v * 3;
    ram16_set(0x6A, 0x2A83);
    ram8_set(0x6C, 0xCC);
    ram16_set(0x70, ind16(0x6A, y));
    y++;
    ram16_set(0x71, ind16(0x6A, y));
    uint16_t a = 0;
    for (int k = 0; k < 3; k++) {
        a = ind16(0x70, 0);
        ind16_set(0x73, 0, a);
        if (k < 2) {
            ram16_set(0x70, ram16(0x70) + 1);
            ram16_set(0x73, ram16(0x73) + 1);
        }
    }
    c->a = a;
    c->y = y;
    SetNZ16(a);
    SetFlag(FC, 0);
    SetFlag(FV, 0);
    Ret_RTL();
}

/* CC:7784  Clears the BG scroll words $7F4022/24/26/28. */
static void CC7784(void)
{
    Cpu *c = g_cpu;
    SetM8(0);
    ram16_set(0x7F4022, 0);
    ram16_set(0x7F4026, 0);
    ram16_set(0x7F4024, 0);
    ram16_set(0x7F4028, 0);
    c->a = 0;
    SetNZ16(0);
    Ret_RTL();
}


static void CC7A64(void) { cc_blocklist(0xCC7A9E); }
/* CC:7AEA  Same list format, blocks drawn with CC:7B24. */
static void CC7AEA(void) { cc_blocklist(0xCC7B24); }

/* CC:96AF  ScoreHundreds += A. */
static void CC96AF(void)
{
    Cpu *c = g_cpu;
    SetM8(0);
    uint16_t a = adc16(c->a, ram16(0x7E5DEE), 0);
    ram16_set(0x7E5DEE, a);
    c->a = a;
    SetNZ16(a);
    store_cv();
    Ret_RTL();
}

/* CC:7B8B  Draws a list of 8x8 blocks: records {end test word pair, source pointer, VRAM address},
 * each with CC:7BC3; a zero pair ends. */
static void CC7B8B(void)
{
    Cpu *c = g_cpu;
    SetM8(1);
    ppu_w(0x2115, 0x80);
    c->a = (c->a & 0xFF00) | 0x80;
    for (;;) {
        SetM8(0);
        uint16_t w = ind16(0x70, 0);
        ram16_set(0x6D, w);
        ram16_set(0x70, ram16(0x70) + 1);
        w = ind16(0x70, 0);
        ram16_set(0x6E, w);
        uint16_t o = w | ram16(0x6D);
        c->a = o;
        SetNZ16(o);
        if (!o) { Ret_RTL(); return; }
        ram16_set(0x70, ram16(0x70) + 2);
        ram16_set(0x6A, ind16(0x70, 0));
        ram16_set(0x70, ram16(0x70) + 1);
        ram16_set(0x6B, ind16(0x70, 0));
        ram16_set(0x70, ram16(0x70) + 2);
        w = ind16(0x70, 0);
        ram16_set(0x44, w);
        ram16_set(0x70, ram16(0x70) + 2);
        c->a = w;
        SetNZ16(ram16(0x70));
        CallLong(0xCC7BC3);
    }
}

/* CC:7CFC  Loads two palette blocks from [$6A]++ via CC:7D2F into $7E:2420 + $C0 / $E0. */
static void CC7CFC(void)
{
    Cpu *c = g_cpu;
    uint16_t x0 = c->x;
    SetM8(0);
    uint16_t w = ind16(0x6A, 0);
    ram16_set(0x6D, w);
    ram16_set(0x6A, ram16(0x6A) + 1);
    w = ind16(0x6A, 0);
    ram16_set(0x6E, w);
    ram16_set(0x6A, ram16(0x6A) + 2);
    c->y = 0;
    c->x = 0xC0;
    c->a = w;
    SetNZ16(0xC0);
    CallLong(0xCC7D2F);
    SetM8(0);
    w = ind16(0x6A, 0);
    ram16_set(0x6D, w);
    ram16_set(0x6A, ram16(0x6A) + 1);
    w = ind16(0x6A, 0);
    ram16_set(0x6E, w);
    c->y = 0;
    c->x = 0xE0;
    c->a = w;
    SetNZ16(0xE0);
    CallLong(0xCC7D2F);
    SetM8(0);
    c->x = x0;
    SetNZ16(x0);
    Ret_RTL();
}

/* CC:556B  Animation script step ($7F0030,x = position, $7F0010,x = script, $7F0032,x = delay):
 * opcode 0 = wait, 1 = restart, else a DMA block via CC:55F4. */
static void CC556B(void)
{
    Cpu *c = g_cpu;
    uint16_t x = c->x;
    SetM8(0);
    load_cv();
    for (;;) {
        if (ram16(0x7F0032 + x)) break;
        uint16_t p = adc16(ram16(0x7F0030 + x), ram16(0x7F0010 + x), 0);
        ram16_set(0x6A, p);
        ram8_set(0x6C, ram8(0x7F0012 + x));
        ram16_set(0x6D, ind16(0x6A, 0));
        ram16_set(0x6A, (uint16_t)(p + 2));
        uint8_t v = ind8(0x6A, 0);
        ram8_set(0x6F, v);
        fc = 1;
        if (v == 0) {
            ram16_set(0x7F0032 + x, ram16(0x6D));
        } else if (v == 1) {
            ram16_set(0x7F0030 + x, 0);
            ram16_set(0x7F0032 + x, 0);
            continue;
        } else {
            ram16_set(0x6A, ind16(0x6D, 0));
            ram8_set(0x6C, ind8(0x6D, 2));
            ram16_set(0x42, ind16(0x6D, 3));
            ram16_set(0x44, 0x40);
            c->a = 0x40;
            c->y = 3;
            SetNZ16(0x40);
            store_cv();
            CallLong(0xCC55F4);
            SetM8(0);
            load_cv();
        }
        break;
    }
    uint16_t t = ram16(0x7F0032 + x);
    c->a = t;
    SetNZ16(t);
    if (t) {
        t--;
        ram16_set(0x7F0032 + x, t);
        c->a = t;
        SetNZ16(t);
        if (t) { store_cv(); Ret_RTL(); return; }
    }
    uint16_t s = adc16(ram16(0x7F0030 + x), 3, 0);
    ram16_set(0x7F0030 + x, s);
    c->a = s;
    SetNZ16(s);
    store_cv();
    Ret_RTL();
}

/* CC:5466  Draws a tile row stream to VRAM $4000+: $7F0032,x indexes CC:5557 (below 5) or the
 * table at CA:E6F4 with $36+$34; tiles through CA:E8F4 with an animated palette; steps $36 by $10
 * to $80, then $32, $34; at the end $30 = $FFFF. */
static void CC5466(void)
{
    Cpu *c = g_cpu;
    uint16_t x = c->x, y = 0, a;
    SetM8(0);
    load_cv();
    a = ram16(0x7F0030 + x);
    c->a = a;
    SetNZ16(a);
    if (a) {
        a--;
        ram16_set(0x7F0030 + x, a);
        c->a = a;
        SetNZ16(a);
        Ret_RTL();
        return;
    }
    ram16_set(0x7F0030 + x, 1);
    ram16_set(0x7F0036 + x, 0);
    for (;;) {
        a = ram16(0x7F0032 + x);
        cmp16(a, 5);
        if (!fc) {
            ram16_set(0x6A, 0x5557);
            ram8_set(0x6C, 0xCC);
            y = ram16(0x7F0032 + x);
        } else {
            ram16_set(0x7F0032 + x, 0xFFFF);
            ram16_set(0x6A, 0xE6F4);
            ram8_set(0x6C, 0xCA);
            y = adc16(ram16(0x7F0036 + x), ram16(0x7F0034 + x), 0);
        }
        uint16_t idx = ind8(0x6A, y);
        uint16_t w = PeekLong16(0xCAE8F4 + idx * 2);
        ram16_set(0x40, w);
        uint8_t h = ram8(0x41) & 0xE3;
        h |= (uint8_t)(((ram8(0x7E5C3E) & 3) + 1) << 2);
        ram8_set(0x41, h);
        uint16_t q = ram16(0x7F0036 + x) << 1;
        q = adc16(q, ram16(0x7F0034 + x), 0);
        q = adc16(q, 0x4000, 0);
        ram16_set(0x42, q);
        ppu_w(0x2116, q & 0xFF);
        ppu_w(0x2117, q >> 8);
        ppu_w(0x2118, ram8(0x40));
        ppu_w(0x2119, ram8(0x41));
        a = adc16(ram16(0x7F0036 + x), 0x10, 0);
        ram16_set(0x7F0036 + x, a);
        int cont = !(a >= 0x80);
        fc = a >= 0x80;
        c->a = a;
        if (!cont) break;
    }
    c->y = y;
    ram16_set(0x7F0036 + x, 0);
    a = ram16(0x7F0032 + x) + 1;
    ram16_set(0x7F0032 + x, a);
    c->a = a;
    SetNZ16(a);
    if (a) { store_cv(); Ret_RTL(); return; }
    a = ram16(0x7F0034 + x) + 1;
    ram16_set(0x7F0034 + x, a);
    c->a = a;
    uint16_t r = cmp16(a, 0x11);
    SetNZ16(r);
    if (!fc) { store_cv(); Ret_RTL(); return; }
    ram16_set(0x7F0030 + x, 0xFFFF);
    ram16_set(0x7F0034 + x, 0);
    c->a = 0;
    SetNZ16(0);
    store_cv();
    Ret_RTL();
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


#define HOOKS_CC \
    { 0xCCA573, "BoxHasP1",          BoxHasP1,          FX, 0, 0 }, \
    { 0xCC9775, "BossBoxHitsObj",    BossBoxHitsObj,    FX, 0, 0 }, \
    { 0xCC9F42, "BossFollowCtl",     BossFollowCtl,     FX, 0, 0 }, \
    { 0xCCE2AF, "CCE2AF", CCE2AF, 0, 0, 0 }, \
    { 0xCCE3D0, "CCE3D0", CCE3D0, FX, 0, 0 }, \
    { 0xCCE32E, "CCE32E", CCE32E, FX, 0, 0 }, \
    { 0xCC2CB8, "CC2CB8", CC2CB8, FX, 0, 0 }, \
    { 0xCCE70A, "CCE70A", CCE70A, 0, 0, 0 }, \
    { 0xCCE998, "CCE998", CCE998, FX, 0, 0 }, \
    { 0xCC7C1A, "CC7C1A", CC7C1A, FX, 0, 0 }, \
    { 0xCC7D2F, "CC7D2F", CC7D2F, FX, 0, 0 }, \
    { 0xCC3E41, "CC3E41", CC3E41, 0, 0, 0 }, \
    { 0xCCE787, "BossMoveY", CCE787, 0, 0, 0 }, \
    { 0xCCE74E, "BossMoveX", CCE74E, 0, 0, 0 }, \
    { 0xCCE90F, "CCE90F", CCE90F, 0, 0, 0 }, \
    { 0xCCE88A, "CCE88A", CCE88A, 0, 0, 0 }, \
    { 0xCCE446, "CCE446", CCE446, FX, 0, 0 }, \
    { 0xCCE95E, "CCE95E", CCE95E, FX, 0, 0 }, \
    { 0xCC6C2B, "CC6C2B", CC6C2B, FX, 0, 0 }, \
    { 0xCC44EE, "CC44EE", CC44EE, FX, 0, 0 }, \
    { 0xCC6CC2, "CC6CC2", CC6CC2, FX, 0, 0 }, \
    { 0xCC661F, "CC661F", CC661F, FX, 0, 0 }, \
    { 0xCC69C1, "CC69C1", CC69C1, FX, 0, 0 }, \
    { 0xCC6105, "CC6105", CC6105, FX, 0, 0 }, \
    { 0xCC7DED, "CC7DED", CC7DED, FX, 0, 0 }, \
    { 0xCCEAC4, "BossEngineTick", CCEAC4, FX, 0, NO_SHADOW }, \
    { 0xCCEB03, "BossEngineTick@1", CCEAC4, 0, 0, NO_SHADOW }, \
    { 0xCCEB14, "BossEngineTick@2", CCEAC4, 0, 0, NO_SHADOW }, \
    { 0xCCEB20, "BossEngineTick@3", CCEAC4, 0, 0, NO_SHADOW }, \
    { 0xCC5A92, "CC5A92", CC5A92, 0, 0, 0 }, \
    { 0xCC5A61, "CC5A61", CC5A61, FX, 0, 0 }, \
    { 0xCC9EAA, "CC9EAA", CC9EAA, 0, 0, 0 }, \
    { 0xCC9E5F, "CC9E5F", CC9E5F, 0, 0, 0 }, \
    { 0xCC7BC3, "CC7BC3", CC7BC3, FX, 0, 0 }, \
    { 0xCC55F4, "CC55F4", CC55F4, 0, 0, 0 }, \
    { 0xCC1ABA, "DrawDigitRow", Scenes_DrawDigitRow, FX, 0, 0 }, \
    { 0xCCEB31, "BossEngineReset", CCEB31, FX, 0, 0 }, \
    { 0xCC14C0, "CC14C0", CC14C0, 0, 0, 0 }, \
    { 0xCC7CC2, "CC7CC2", CC7CC2, 0, 0, 0 }, \
    { 0xCC7C4B, "CC7C4B", CC7C4B, 0, 0, 0 }, \
    { 0xCC7B24, "CC7B24", CC7B24, FX, 0, 0 }, \
    { 0xCC7A64, "CC7A64", CC7A64, 0, 0, 0 }, \
    { 0xCC613A, "CC613A", CC613A, FX, 0, 0 }, \
    { 0xCC43E2, "CC43E2", CC43E2, FX, 0, 0 }, \
    { 0xCC4BB8, "CC4BB8", CC4BB8, 0, 0, 0 }, \
    { 0xCC51E6, "CC51E6", CC51E6, 0, 0, 0 }, \
    { 0xCC29DF, "CC29DF", CC29DF, FX, 0, 0 }, \
    { 0xCC37B5, "CC37B5", CC37B5, 0, 0, 0 }, \
    { 0xCC2722, "CC2722", CC2722, 0, 0, 0 }, \
    { 0xCC28FC, "CC28FC", CC28FC, FX, 0, 0 }, \
    { 0xCCDCA5, "CCDCA5", CCDCA5, FX, 0, 0 }, \
    { 0xCC5032, "CC5032", CC5032, FX, 0, 0 }, \
    { 0xCC4471, "ListCursorStepHorizontal", Scenes_ListCursorStepHorizontal, 0, 0, 0 }, \
    { 0xCC6BAE, "ListCursorStepVertical", Scenes_ListCursorStepVertical, 0, 0, 0 }, \
    { 0xCC66E0, "OptionRowStepFloor", Scenes_OptionRowStepFloor, 0, 0, 0 }, \
    { 0xCC689B, "OptionRowStepFloorB", Scenes_OptionRowStepFloorB, 0, 0, 0 }, \
    { 0xCC6563, "OptionRowStep", Scenes_OptionRowStep, 0, 0, 0 }, \
    { 0xCC19E0, "PasswordDigitStep", Scenes_PasswordDigitStep, 0, 0, 0 }, \
    { 0xCC61AA, "RecordCountStep", Scenes_RecordCountStep, 0, 0, 0 }, \
    { 0xCCE49E, "CCE49E", CCE49E, FX, 0, 0 }, \
    { 0xCCE2F3, "CCE2F3", CCE2F3, FX, 0, 0 }, \
    { 0xCCE7D4, "CCE7D4", CCE7D4, FX, 0, 0 }, \
    { 0xCCA247, "CCA247", CCA247, FX, 0, 0 }, \
    { 0xCC79CB, "CC79CB", CC79CB, 0, 0, 0 }, \
    { 0xCC79FE, "CC79FE", CC79FE, 0, 0, 0 }, \
    { 0xCC7A31, "CC7A31", CC7A31, 0, 0, 0 }, \
    { 0xCC7982, "CC7982", CC7982, 0, 0, 0 }, \
    { 0xCC29C5, "CC29C5", CC29C5, 0, 0, 0 }, \
    { 0xCC2AB3, "CC2AB3", CC2AB3, 0, 0, 0 }, \
    { 0xCC292B, "CC292B", CC292B, 0, 0, 0 }, \
    { 0xCC2C91, "CC2C91", CC2C91, 0, 0, 0 }, \
    { 0xCC2BA8, "CC2BA8", CC2BA8, 0, 0, 0 }, \
    { 0xCC2B01, "CC2B01", CC2B01, FX, 0, 0 }, \
    { 0xCC2BC2, "CC2BC2", CC2BC2, FX, 0, 0 }, \
    { 0xCC2952, "CC2952", CC2952, FX, 0, 0 }, \
    { 0xCC7784, "CC7784", CC7784, 0, 0, 0 }, \
    { 0xCC96AF, "CC96AF", CC96AF, 0, 0, 0 }, \
    { 0xCC7B8B, "CC7B8B", CC7B8B, 0, 0, 0 }, \
    { 0xCC7AEA, "CC7AEA", CC7AEA, 0, 0, 0 }, \
    { 0xCC556B, "CC556B", CC556B, FX, 0, 0 }, \
    { 0xCC5466, "CC5466", CC5466, FX, 0, 0 }, \
    { 0xCC1AA0, "DrawPasswordDigits", Scenes_DrawPasswordDigits, FX, 0, 0 }, \
    { 0xCC1A9C, "PasswordRedrawMove", Scenes_PasswordRedrawMove, FX, 0, 0 }, \
    { 0xCC7CFC, "CC7CFC", CC7CFC, FX, 0, 0 },
