/* Routines translated by the objects work item (see docs/port-parallel.md).
 * Functions first, then a macro listing the hook table entries.
 * Included by game.c after the shared helpers, so obj_r/obj_w/ppu_w/adc16 ... are visible. */

/* --- sprite pieces (C0:9C7B and everything it calls) --- */

/* C0:9D93 core: piece pointer $79-$7B = object's +$79..; +$7D = 0, +$7C = count. */
static void ob_pieces_start(void)
{
    ram8_set(0x79, ind8(0x6A, 0x79));
    ram8_set(0x7A, ind8(0x6A, 0x7A));
    ram8_set(0x7B, ind8(0x6A, 0x7B));
    ind8_set(0x6A, 0x7D, 0);
    ind8_set(0x6A, 0x7C, ind8(0x79, 0));
    ram16_set(0x79, ram16(0x79) + 1);
}

static void ob_next_piece(void) { ram16_set(0x79, ram16(0x79) + 5); }

/* C0:9F9A core (see PieceToOamTail): copy x, y, tile, attr to the OAM slot. */
static void ob_piece_tail(void)
{
    uint16_t x = (uint16_t)(ind16(0x6A, 0x80) << 2);
    if (ind16(0x6A, 0x04) & 0x0040) return;
    WriteLong8(OamBuffer + x, ind8(0x6A, 0x82));
    WriteLong8(OamBuffer + x + 1, ind8(0x6A, 0x84));
    WriteLong8(OamBuffer + x + 2, ind8(0x6A, 0x87));
    WriteLong8(OamBuffer + x + 3, ind8(0x6A, 0x86));
    uint16_t w = ind16(0x6A, 0x52);
    if (!(w & 0x0001) || !(w & 0x0100) || (w & 0x1000)) return;
    WriteLong8(OamBuffer + x + 3, ind8(0x6A, 0x86) & 0xCF);
}

/* C0:A056 core: palette (+$06 << 1) into attr bits 1-3 unless +$06 is negative. */
static void ob_piece_palette(void)
{
    uint16_t pal = ind16(0x6A, 6);
    if (pal & 0x8000) return;
    uint8_t shifted = (uint8_t)(pal << 1);
    ram8_set(0x4E, shifted);
    ind8_set(0x6A, 0x86, (ind8(0x6A, 0x86) & 0xF1) | shifted);
}

/* C0:9DBB core: attr byte (+$87) for a tile index >= $3C0 from a table at C5:FC07. */
static void ob_piece_special_attr(uint16_t a, uint16_t y)
{
    uint16_t w;
    if (a < 0x03CA) {
        uint8_t b = ind8(0x6A, 0x42);
        w = PeekLong16(0xC5FC17 + (uint8_t)(b << 1));
    } else {
        w = ind16(0x6A, y);
    }
    uint8_t v = PeekLong8(0xC5FC07 + (w & 0x0F));
    ram8_set(0x4A, v);
    if (ind16(0x6A, y) & 0x0020) {
        v = (v & 0x0F) | 0x40;
        ram8_set(0x4A, v);
    }
    ind8_set(0x6A, 0x87, v);
}

/* C0:9E15 core: tile/attr of a piece, attr from the object's tile list (+$88..). */
static void ob_piece_attr9E15(void)
{
    ind8_set(0x6A, 0x86, ind8(0x79, 2) & 0xFE);
    uint8_t st = ram8(0x1A);
    if ((st & 0xF0) == 0x40 && (st & 0x0F) != 7)
        ind8_set(0x6A, 0x86, ind8(0x6A, 0x86) | 0x30);
    ram8_set(0x4D, ind8(0x79, 3) & 0x0F);
    ram8_set(0x4C, ind8(0x79, 4));
    uint16_t y = 0x88;
    for (;;) {
        uint16_t a = ind16(0x6A, y) & 0x03FF;
        if (a == ram16(0x4C)) break;
        y += 2;
    }
    uint16_t a = ind16(0x6A, y) & 0x03FF;
    if (a >= 0x03C0) {
        ob_piece_special_attr(a, y);
    } else {
        uint16_t v = ind16(0x6A, y);
        ind8_set(0x6A, 0x87, (uint8_t)((v >> 8) >> 2));
    }
    ob_piece_palette();
}

/* C0:9E05: one piece to OAM (hidden-piece list variant). */
static void ob_piece_draw(void)
{
    SpritePieceOffset_core();
    ob_piece_attr9E15();
    SpriteHighBits_core();
    CallLong(0xC09F9A);   /* PieceToOamTail: leaves the registers */
}

/* C0:9F8E: one piece to OAM (plain variant). */
static void ob_piece_draw_plain(void)
{
    SpritePieceOffset_core();
    SpritePieceAttr_core();
    SpriteHighBits_core();
    CallLong(0xC09F9A);   /* PieceToOamTail: leaves the registers */
}

/* C0:9EDA: copy $48 bytes from C5:$4C to 7E:($4A + $7800) (mvn, X = source, Y = dest); carry/overflow as the adds. */
static void ob_copy_piece_gfx(void)
{
    uint16_t dst = adc16(ram16(0x4A), 0x7800, 0);
    uint16_t src = adc16(ram16(0x4C), 0, 0);
    uint16_t n = ram16(0x48);
    uint32_t count = n ? n : 0x10000;
    for (uint32_t i = 0; i < count; i++) {
        ram8_set(0x7E0000 | dst, PeekLong8(0xC50000 | src));
        dst++;
        src++;
    }
    ram16_set(0x46, 0);
}

/* C0:9EA0: the two 64-byte rows of a graphics block for piece entry (word v at +y). */
static void ob_piece_gfx_rows(uint16_t v, uint16_t y)
{
    ram16_set(0x4C, (uint16_t)((v & 0x03FF) << 5));
    ram16_set(0x4A, (ind16(0x6A, y) & 0xFC00) >> 5);
    ram16_set(0x48, 0x40);
    ob_copy_piece_gfx();
    ram16_set(0x4C, adc16(ram16(0x4C), 0x0200, 0));
    ram16_set(0x4A, adc16(ram16(0x4A), 0x0200, 0));
    ram16_set(0x48, 0x40);
    ob_copy_piece_gfx();
}

/* C0:9E7D: copy the graphics of every tile entry (+$88.. up to a negative word) and set $BB. */
static void ob_piece_gfx_all(void)
{
    uint16_t y = 0x88;
    for (;;) {
        uint16_t v = ind16(0x6A, y);
        if (v & 0x8000) break;
        if ((v & 0x03FF) < 0x03C0) ob_piece_gfx_rows(v, y);
        y += 2;
    }
    ram8_set(0xBB, 0x80);
}

/* C0:9F2F: tag entries of the tile list with the object's id and a first-entry flag. */
static void ob_piece_tag_tiles(void)
{
    ram16_set(0x4C, (uint16_t)((ram16(0x6A) & 0x7FFF) << 4));
    ram16_set(0x4A, 0);
    uint16_t y = 0x88;
    for (;;) {
        uint16_t a = ind16(0x6A, y);
        if (a & 0x8000) return;
        if (a < 0x03C0) {
            ind16_set(0x6A, y, a | ram16(0x4C) | ram16(0x4A));
            ram16_set(0x4A, 0x0800);
        }
        y += 2;
    }
}

/* C0:9F58: build the tile list (+$88..) from the pieces' bytes 3-4. */
static void ob_piece_build_list(void)
{
    ob_pieces_start();
    ram16_set(0x4E, ind16(0x6A, 0x7C));
    ram16_set(0x79, ram16(0x79) + 3);
    uint16_t y = 0x88;
    do {
        uint16_t w = ind16(0x79, 0);
        w = (uint16_t)((w << 8) | (w >> 8)) & 0x7FFF;
        ind16_set(0x6A, y, w);
        ob_next_piece();
        y += 2;
        ram16_set(0x4E, ram16(0x4E) - 1);
    } while (ram16(0x4E));
    ind16_set(0x6A, y, 0xFFFF);
}

/* Find a free OAM slot from +$80 in the slot table at $7E2000 and claim it. */
static void ob_claim_slot(void)
{
    for (;;) {
        uint16_t slot = ind16(0x6A, 0x80);
        uint16_t x = (uint16_t)(slot << 1);
        if (!ram16(0x7E2000 + x)) {
            ram16_set(0x7E2000 + x, 0xFFFF);
            return;
        }
        ind16_set(0x6A, 0x80, slot + 1);
    }
}

/* C0:9CBC: the pieces of an object into free OAM slots from slot $14 on. */
static void ob_pieces_free_slots(void)
{
    ob_pieces_start();
    ind16_set(0x6A, 0x80, 0x14);
    for (;;) {
        ob_claim_slot();
        ob_piece_draw();
        ob_next_piece();
        uint16_t n = ind16(0x6A, 0x7C) - 1;
        if (!n) return;
        ind16_set(0x6A, 0x7C, n);
    }
}

/* C0:9D03: the pieces into consecutive slots starting at the object's +$08. */
static void ob_pieces_fixed_slots(void)
{
    ob_pieces_start();
    ind16_set(0x6A, 0x80, ind16(0x6A, 0x08));
    for (;;) {
        ob_piece_draw();
        ob_next_piece();
        ind16_set(0x6A, 0x80, ind16(0x6A, 0x80) + 1);
        uint16_t n = ind16(0x6A, 0x7C) - 1;
        if (!n) return;
        ind16_set(0x6A, 0x7C, n);
    }
}

/* C0:9D36: pieces with the plain drawing, slots from +$08 (or $20/$50 when 0). */
static void ob_pieces_plain(void)
{
    ob_pieces_start();
    ind16_set(0x6A, 0x80, 0);
    if (!ind16(0x6A, 0x08))
        ind16_set(0x6A, 0x80, (ram16(0xB9) & 0x8000) ? 0x50 : 0x20);
    for (;;) {
        ob_claim_slot();
        ob_piece_draw_plain();
        ob_next_piece();
        uint16_t n = ind16(0x6A, 0x7C) - 1;
        if (!n) return;
        ind16_set(0x6A, 0x7C, n);
    }
}

/* C0:9C7B  Draws an object's sprite pieces if its flag word is negative (bit 13 clear). */
static void ObjDrawPieces(void)
{
    uint16_t flags = ind16(0x6A, 0);
    xlda(flags);
    if (!(flags & 0x8000)) { Ret_RTL(); return; }
    xbit(flags, 0x2000);
    if (flags & 0x2000) { Ret_RTL(); return; }
    xlda(ram16(0x6A)); xcmp(ram16(0x6A), 0x8400);
    if (ram16(0x6A) >= 0x8400) {
        ob_pieces_plain();
    } else {
        uint16_t v = xl16(0x0E);
        xbit(v, 1);
        if (v & 1) {
            v &= 0xFFFE; xlda(v);
            ind16_set(0x6A, 0x0E, v);
            ob_piece_build_list();
            ob_piece_tag_tiles();
            ob_piece_gfx_all();
        }
        xlda(ram16(0xB9));
        if (ram16(0xB9) & 0x8000) ob_pieces_fixed_slots();
        else ob_pieces_free_slots();
    }
    g_cpu->y = 0x7C;   /* every drawing path ends on ldy #$7C; lda [$6A],y; dec A = 0 */
    xlda(0);
    Ret_RTL();
}

/* --- object scene-direction flags (C0:22E2, C0:2357, C0:23AD) --- */

/* After "lda $40" (A = d): bit #m1 -> [$6A] &= andmask, else bit #m2 ->
 * [$6A] |= orbit; the registers as the asm leaves them. */
static void ob_dir_pair(uint16_t d, uint16_t m1, uint16_t m2, uint16_t andmask, uint16_t orbit)
{
    uint16_t a;
    xbit(d, m1);
    if (d & m1) {
        a = ind16(0x6A, 0); xlda(a);
        a &= andmask; xlda(a);
        ind16_set(0x6A, 0, a);
        return;
    }
    xbit(d, m2);
    if (d & m2) {
        a = ind16(0x6A, 0); xlda(a);
        a |= orbit; xlda(a);
        ind16_set(0x6A, 0, a);
    }
}

/* C0:23AD  direction bits of +$6E (and +$CA blocking bits) into [$6A] bits 0-1. */
static void ob_dir_flags_stage2(void)
{
    uint16_t d = xl16(0x6E), a;
    ram16_set(0x40, d);
    a = xl16(0xCA); xbit(a, 0x100);
    if (!(a & 0x100)) { xlda(d); ob_dir_pair(d, 0x100, 0x200, 0xFFFE, 1); }
    a = xl16(0xCA); xbit(a, 0x200);
    if (!(a & 0x200)) { xlda(d); ob_dir_pair(d, 0x400, 0x800, 0xFFFD, 2); }
}

/* C0:2357 core: [$6A] bits 0/1 follow the direction bits of +$6E ($100/$200, $400/$800). */
static void ob_dir_flags(void)
{
    uint16_t a = ram16(0xB9), d;
    xlda(a);
    if (!(a & 0x8000)) {
        a = xl16(2);
        if (a & 0x8000) return;
    }
    a = ram16(0x1A); xlda(a); xcmp(a, 2);
    if (a == 2) { ob_dir_flags_stage2(); return; }
    d = xl16(0x6E);
    ram16_set(0x40, d);
    ob_dir_pair(d, 0x100, 0x200, 0xFFFE, 1);
    xlda(d);
    ob_dir_pair(d, 0x400, 0x800, 0xFFFD, 2);
}

static void ObjDirFlags(void)
{
    ob_dir_flags();
    Ret_RTL();
}

/* C0:22E2  Tracks +$6E direction bits (mask $0F00) in +$6C and +$0E bits 12-13. */
static void ObjDirTrack(void)
{
    Cpu *c = g_cpu;
    uint16_t a = ind16(0x6A, 0), f, d, old;
    xlda(a);
    if (!(a & 0x8000)) { Ret_RTL(); return; }
    a = xl16(0x6E); xbit(a, 0x10);
    if (a & 0x10) xlda(0);
    f = xl16(0x0E) & 0xEFFF; xlda(f);
    ram16_set(0x4E, f);
    d = xl16(0x6E) & 0x0F00; xlda(d);
    ram16_set(0x4A, d);
    if (d) {
        f = ram16(0x4E); xlda(f);
        f |= 0x1000; xlda(f);
        f &= 0xBFFF; xlda(f);
        ram16_set(0x4E, f);
    }
    f = ram16(0x4E); xlda(f);
    f &= 0xDFFF; xlda(f);
    ram16_set(0x4E, f);
    old = xl16(0x6C);
    xcmp(old, d);
    if (old != d) {
        xlda(d);
        ind16_set(0x6A, 0x6C, d);
        if (d) { xlda(d >> 7); SetFlag(FC, 0); }
        f = ram16(0x4E); xlda(f);
        f |= 0x2000; xlda(f);
        ram16_set(0x4E, f);
    }
    f = ram16(0x4E); xlda(f);
    c->y = 0x0E;
    ind16_set(0x6A, 0x0E, f);
    xlda(0x52);
    a = ind16(0x6A, 0x0E); xlda(a); xbit(a, 1);
    if (!(a & 1)) CallLong(0xC02357);
    Ret_RTL();
}

/* --- PPU register writers --- */

/* C0:159E  Scroll registers: BG1 from $7E5EFF/$5EF9, BG2 from $5F01/$5F00 ..., the y of
 * layer 3 minus one ($60); skipped when $B9 bit 11 is set. */
static void ScrollRegsFromStage(void)
{
    Cpu *c = g_cpu;
    c->a = ram16(0xB9);
    SetNZ16(c->a);
    if (c->a & 0x0800) { SetFlag(FZ, 0); Ret_RTL(); return; }
    uint16_t y = ram16(StageOriginY) - 1;
    SetNZ16(y);
    ram16_set(0x60, y);
    ppu_w(0x210E, ram8(0x7E5EF9));
    ppu_w(0x210E, ram8(0x7E5EFA));
    ppu_w(0x210D, ram8(0x7E5EFF));
    ppu_w(0x210D, ram8(0x7E5F00));
    ppu_w(0x2110, y & 0xFF);
    ppu_w(0x2110, y >> 8);
    ppu_w(0x210F, ram8(StageOriginX));
    ppu_w(0x210F, ram8(0x7E5F02));
    ppu_w(0x2112, ram8(0x7E5EFD));
    ppu_w(0x2112, ram8(0x7E5EFE));
    ppu_w(0x2111, ram8(0x7E5F03));
    ppu_w(0x2111, ram8(0x7E5F04));
    c->a = (y & 0xFF00) | ram8(0x7E5F04);
    SetNZ8(ram8(0x7E5F04));
    Ret_RTL();
}

/* C0:209F  DMA channel 4: $0220 bytes from $7E2200 to OAM at address 0. */
static void DmaOamCh4(void)
{
    ppu_w(0x2102, 0);
    ppu_w(0x2103, 0);
    ppu_w(0x4340, 0x00);
    ppu_w(0x4341, 0x04);
    ppu_w(0x4342, 0x00);
    ppu_w(0x4343, 0x22);
    ppu_w(0x4344, 0x7E);
    ppu_w(0x4345, 0x20);
    ppu_w(0x4346, 0x02);
    ppu_w(0x420B, 0x10);
    g_cpu->a = (g_cpu->a & 0xFF00) | 0x10;
    SetNZ8(0x10);
    Ret_RTL();
}

/* --- scene setup (C0:0000) --- */

static void ob_screen_regs(uint8_t main_, uint8_t sub, uint8_t cgwsel, uint8_t cgadsub)
{
    WriteLong8(0x00212C, main_);
    WriteLong8(0x00212D, sub);
    WriteLong8(0x002130, cgwsel);
    WriteLong8(0x002131, cgadsub);
    WriteLong8(0x002132, 0xE0);
}

/* lda.b #imm with 8-bit A: low byte, 8-bit N/Z. */
static void ob_a8(uint8_t v) { g_cpu->a = (g_cpu->a & 0xFF00) | v; SetNZ8(v); }

/* C0:01A4 / C0:01C9: copy $E0 bytes of palette data (C1:D9A6 / C1:D8C6) to $7E2440
 * once (flag bit 0 / bit 1 of $7E5E2C). Leaves what the loop leaves. */
static void ob_load_pal(uint16_t bit, uint32_t src)
{
    uint16_t a = ram16(0x7E5E2C);
    xlda(a); xbit(a, bit);
    if (a & bit) return;
    xlda(bit);
    ram16_set(0x7E5E2C, bit);
    for (uint16_t i = 0; i < 0x70 * 2; i += 2)
        ram16_set(0x7E2440 + i, PeekLong16(src + i));
    xlda(PeekLong16(src + 0xDE));
    g_cpu->x = 0xE0; g_cpu->y = 0;
    SetFlag(FN, 0); SetFlag(FZ, 1);
}

/* C0:0072: stage group 2 (world 2) background scroll and screen regs. */
static void ob_scene_w2(void)
{
    uint16_t st = ram16(0x1A) & 0x0F;
    xlda(st); xcmp(st, 6);
    if (st >= 6) {
        xlda(0); ram16_set(0x7E5EF9, 0);
        xlda(0); ram16_set(0x7E5EFF, 0);
        return;
    }
    int plain = 1;
    uint16_t m = ram16(0x7E5D5C);
    xlda(m); xbit(m, 1);
    if (m & 1) {
        uint16_t a = ram16(0x7E5D5E);
        xlda(a); xcmp(a, 0x250);
        if (a >= 0x250) plain = 0;
        else { xcmp(a, 0x40); if (a < 0x40) plain = 0; }
    }
    if (plain) {
        xlda(0); ram16_set(0x7E5EF9, 0);
        xlda(0); ram16_set(0x7E5EFF, 0);
        ob_screen_regs(0x17, 0x15, 0x02, 0x42);
    } else {
        xlda(0); ram16_set(0x7E5EF9, 0);
        xlda(0x100); ram16_set(0x7E5EFF, 0x0100);
        ob_screen_regs(0x17, 0x16, 0x02, 0x41);
    }
    ob_a8(0xE0);
}

/* C0:0104: stage group 5 (switch / lights). */
static void ob_scene_w5(void)
{
    uint16_t st = ram16(0x1A) & 0x0F;
    xlda(st); xcmp(st, 6);
    if (st >= 6) {
        xlda(0); ram16_set(0x7E5EF9, 0);
        xlda(0); ram16_set(0x7E5EFF, 0);
        return;
    }
    uint8_t cap;
    uint16_t m = ram16(0x7E5AAC);
    xlda(m); xbit(m, 1);
    if (m & 1) {
        xlda(0); ram16_set(0x7E5EF9, 0);
        xlda(0); ram16_set(0x7E5EFF, 0);
        ob_load_pal(1, 0xC1D9A6);
        ob_screen_regs(0x17, 0x15, 0x02, 0x42);
        cap = 0x0F;
    } else {
        xlda(0); ram16_set(0x7E5EF9, 0);
        xlda(0x100); ram16_set(0x7E5EFF, 0x0100);
        ob_load_pal(2, 0xC1D8C6);
        ob_screen_regs(0x17, 0x16, 0x02, 0x41);
        cap = 0x08;
    }
    ob_a8(0xE0);
    uint8_t v = ram8(0x30);
    ob_a8(v);
    cmp8(v, cap);
    SetFlag(FC, fc); SetNZ8(v - cap);
    if (v >= cap) { ob_a8(cap); ram8_set(0x30, cap); }
}

/* C0:0000  Screen designation / colour math registers for the scene. */
static void SceneScreenRegs(void)
{
    uint16_t a = ram16(0xB9);
    xlda(a);
    if (!(a & 0x8000)) {
        uint16_t st = ram16(0x1A);
        xlda(st); a = st & 0xF0; xlda(a);
        xcmp(a, 0x20);
        if (a == 0x20) { ob_scene_w2(); Ret_RTL(); return; }
        xcmp(a, 0x50);
        if (a == 0x50) { ob_scene_w5(); Ret_RTL(); return; }
        xcmp(a, 0x40);
        if (a == 0x40) {
            uint16_t t = st & 0x0F;
            xlda(t); xcmp(t, 7);
            if (t != 7) { ob_screen_regs(0x16, 0x01, 0x02, 0x20); ob_a8(0xE0); Ret_RTL(); return; }
        }
    }
    ob_screen_regs(0x17, 0x14, 0x02, 0x42);
    ob_a8(0xE0);
    Ret_RTL();
}

/* --- object control flags (C0:A8D3 ...) --- */

/* C0:A8D3  Movement-wish bits: $7E5BFC = $100/$200 (x velocity set, bit 0 of [$6A]) |
 * $400/$800 (y velocity set, bit 1), else the direction bits of +$6E. */
static void ob_wish(void)
{
    uint16_t a = 0, b = 0;
    if (ind16(0x6A, 0x14) | ind16(0x6A, 0x16)) {
        a = 0x0100;
        if (ind16(0x6A, 0) & 1) a = 0x0200;
    }
    if (ind16(0x6A, 0x1C) | ind16(0x6A, 0x1E)) {
        b = 0x0400;
        if (ind16(0x6A, 0) & 2) b = 0x0800;
    }
    ram16_set(0x40, a);
    ram16_set(0x42, b);
    ram16_set(0x7E5BFC, a | b);
    if (!(a | b)) {
        uint16_t d = ind16(0x6A, 0x6E) & 0x0F00;
        if (d) ram16_set(0x7E5BFC, d);
    }
}

static void ObjWish(void)
{
    ob_wish();
    uint16_t ab = ram16(0x40) | ram16(0x42);
    if (ab) { g_cpu->a = ab; g_cpu->y = 0x1E; SetNZ16(ab); }
    else { uint16_t d = ind16(0x6A, 0x6E) & 0x0F00; g_cpu->a = d; g_cpu->y = 0x6E; SetNZ16(d); }
    Ret_RTL();
}

/* C0:A92A: wish, then carry clear only if the object sits on the cell recorded at
 * $7E5C2C/$7E5C30 (never on stage 2). */
static void ob_wish_cell(void)
{
    ob_wish();
    {
        uint16_t ab = ram16(0x40) | ram16(0x42);
        if (ab) { g_cpu->a = ab; g_cpu->y = 0x1E; SetNZ16(ab); }
        else { uint16_t d = ind16(0x6A, 0x6E) & 0x0F00; g_cpu->a = d; g_cpu->y = 0x6E; SetNZ16(d); }
    }
    uint16_t st = ram16(0x1A);
    g_cpu->a = st; SetNZ16(cmp16(st, 2));
    if (st != 2) {
        uint16_t x = ind16(0x6A, 0x10);
        g_cpu->a = x; g_cpu->y = 0x10; SetNZ16(cmp16(x, ram16(0x7E5C2C)));
        if (x == ram16(0x7E5C2C)) {
            uint16_t y = ind16(0x6A, 0x18);
            g_cpu->a = y; g_cpu->y = 0x18; SetNZ16(cmp16(y, ram16(0x7E5C30)));
            if (y == ram16(0x7E5C30)) { fc = 0; return; }
        }
    }
    fc = 1;
}

static void ObjWishCell(void)
{
    ob_wish_cell();
    SetFlag(FC, fc);
    Ret_RTL();
}

/* C0:A978: carry set when the object's linked slot (+$62) holds $DC at $7E807E + that. */
static void ob_link_check(void)
{
    uint16_t x = ind16(0x6A, 0x62) & 0x7FFF;
    fc = ram16(0x7E807E + x) == 0x00DC;
}

/* C0:A94F: +$6E keeps bit 7 and one direction group; +$5C = the result swapped, doubled.
 * Carry = bit 7 of the result. */
static void ob_dir_pack(void)
{
    uint16_t d = ind16(0x6A, 0x6E);
    ram16_set(0x5E, d & 0x0080);
    uint16_t t = d & 0x0300;
    if (!t) t = d & 0x0C00;
    t |= ram16(0x5E);
    ind16_set(0x6A, 0x6E, t);
    uint16_t sw = (uint16_t)((t << 8) | (t >> 8));
    fc = sw >> 15;
    ind16_set(0x6A, 0x5C, (uint16_t)(sw << 1));
}

/* C0:A98E  Object control: on a link-controlled object packs the direction (then continues
 * at C0:AE25); otherwise, when the object left its recorded cell, records the cell and
 * runs the handler chosen by the wish bits (table C0:AC0B), or C0:B94D/B964 for kind $C1. */
static void ObjControl(void)
{
    Cpu *c = g_cpu;
    load_cv();
    if (!(ram16(0xB9) & 0x8000) && (ind16(0x6A, 2) & 0x8000)) {
        ob_link_check();
        if (!fc) { store_cv(); Ret_RTL(); return; }
        ob_dir_pack();
        store_cv();
        JumpLong(0xC0AE25);
        return;
    }
    ob_wish_cell();
    if (!fc) { store_cv(); Ret_RTL(); return; }
    uint16_t kind = ind8(0x6A, 0xB4);
    cmp16(kind, 0xC1);
    store_cv();
    if (kind == 0xC1) {
        c->a = kind;
        CallLong(0xC0B94D);
        CallLong(0xC0B964);
        Ret_RTL();
        return;
    }
    ind16_set(0x6A, 0x5C, 0);
    ram16_set(0x7E5BFA, ind16(0x6A, 0x18));
    ram16_set(0x7E5BF8, ind16(0x6A, 0x10));
    ram16_set(0x7E5BF4, 0);
    uint16_t x = (ram16(0x7E5BFC) & 0x0F00) >> 6;
    uint32_t t = 0xC0AC0B + x;
    uint8_t b0 = PeekLong8(t), b1 = PeekLong8(t + 1), b2 = PeekLong8(t + 2);
    ram8_set(0x7F, b0);
    ram8_set(0x80, b1);
    ram8_set(0x81, b2);
    SetFlag(FC, 0);
    c->a = (c->a & 0) | b2;
    c->x = x + 2;
    c->y = 0x10;
    SetNZ8(b2);
    JumpLong((uint32_t)b2 << 16 | b1 << 8 | b0);
}

#define NormalGameFlag_dp 0xBC

/* --- stage map decoding (C0:F672, C0:F840, C0:F1F5) --- */

/* C0:F672 / C0:F840  Run-length decode of a map: pointer at [$76] (F672) or [$70] (F840) ->
 * header word (count $4A = low byte, row length $4C = high byte; total cells = their
 * product, kept in $4C and NormalGameFlag), then words (run length - 1 in bits 10-15, tile
 * in bits 0-9) expanded to $7F:E000. */
static void ob_decode_runs(uint8_t pp)
{
    ram8_set(0x79, ind8(pp, 0));
    ram8_set(0x7A, ind8(pp, 1));
    ram8_set(0x7B, ram8(pp + 2));
    uint16_t w = ind16(0x79, 0);
    ram16_set(0x4A, w & 0xFF);
    fc = 0;
    ram16_set(0x4C, w >> 8);
    uint16_t sum = 0;
    do {
        sum = adc16(sum, ram16(0x4C), 0);
        ram16_set(0x4A, ram16(0x4A) - 1);
    } while (ram16(0x4A));
    ram16_set(0x4C, sum);
    ram16_set(NormalGameFlag_dp, sum);
    ram16_set(0x79, adc16(2, ram16(0x79), 0));
    ram16_set(0x4E, 0);
    for (;;) {
        uint16_t h = ind16(0x79, 0);
        fc = 0;
        ram16_set(0x4A, ((h & 0xFC00) >> 10) + 1);
        uint16_t tile = h & 0x03FF;
        for (;;) {
            g_cpu->x = ram16(0x4E);
            ram16_set(0x7FE000 + g_cpu->x, tile);
            ram16_set(0x4E, ram16(0x4E) + 2);
            ram16_set(0x4C, ram16(0x4C) - 1);
            if (!ram16(0x4C)) {
                g_cpu->a = tile;
                g_cpu->y = w;
                SetNZ16(0);
                return;
            }
            ram16_set(0x4A, ram16(0x4A) - 1);
            if (!ram16(0x4A)) break;
        }
        ram16_set(0x79, adc16(2, ram16(0x79), 0));
    }
}

static void DecodeMapRuns76(void)
{
    load_cv();
    ob_decode_runs(0x76);
    store_cv();
    Ret_RTL();
}

static void DecodeMapRuns70(void)
{
    load_cv();
    ob_decode_runs(0x70);
    store_cv();
    Ret_RTL();
}

/* C0:F1F5  Copies $7FF000 -> TileGfxMap2 ($7FB000) and CellItems ($7FD000) -> $7E4828, $1000 bytes each. */
static void CopyCellMaps(void)
{
    for (uint16_t x = 0; x < 0x1000; x += 2) {
        ram16_set(TileGfxMap2 + x, ram16(0x7FF000 + x));
        ram16_set(0x7E4828 + x, ram16(CellItems + x));
    }
    g_cpu->a = ram16(CellItems + 0xFFE);
    g_cpu->x = 0x1000;
    g_cpu->y = 0;
    SetNZ16(0);
    Ret_RTL();
}

/* --- random numbers (C0:0CDF Random etc.) --- */

/* C0:0D24 Mul16x16: $44 = $42 * $40 (low 16 bits, shift and add), $40 = 0. */
static void ob_mul16(void)
{
    for (int i = 0; i < 16; i++) {
        uint16_t m = ram16(0x44);
        fc = m >> 15;
        ram16_set(0x44, m << 1);
        m = ram16(0x40);
        fc = m >> 15;
        ram16_set(0x40, m << 1);
        if (fc) ram16_set(0x44, adc16(ram16(0x42), ram16(0x44), 0));
    }
}

/* C0:0CF9 Mul8x16: $40:$44 = ($D8 high byte) * $42. */
static void ob_mul8(void)
{
    ram16_set(0x44, 0);
    ram16_set(0x40, 0);
    for (int i = 0; i < 8; i++) {
        uint16_t m = ram16(0x44);
        fc = m >> 15;
        ram16_set(0x44, m << 1);
        uint16_t r = ram16(0x40);
        int c2 = r >> 15;
        ram16_set(0x40, (r << 1) | fc);
        fc = c2;
        uint16_t d = ram16(0xD8);
        fc = d >> 15;
        ram16_set(0xD8, d << 1);
        if (fc) {
            ram16_set(0x44, adc16(ram16(0x42), ram16(0x44), 0));
            if (fc) ram16_set(0x40, ram16(0x40) + 1);
        }
    }
}

/* C0:0CDF Random: seed $D6 = seed|1 times $0383 (16 bit); returns ($0383-scaled) X-range
 * value in A = high word of (X low byte * new seed). */
static uint16_t ob_random(uint16_t x)
{
    ram16_set(0x40, ram16(0xD6) | 1);
    ram16_set(0x42, 0x0383);
    ob_mul16();
    ram16_set(0x42, ram16(0x44));
    ram16_set(0xD6, ram16(0x44));
    ram16_set(0xD8, (uint16_t)((x << 8) | (x >> 8)));
    ob_mul8();
    return ram16(0x40);
}

/* C0:0CAA  Random number into the ring at $0400 and into a player slot's +$BA field. */
static void RandomPerFrame(void)
{
    Cpu *c = g_cpu;
    load_cv();
    uint16_t r = ob_random(ram16(0xD6));
    ram16_set(0x000400, r);
    ram16_set(0x000400 + (ram16(0x32) & 0x1E), r);
    uint16_t base = ram16(0x7E5C3A);
    c->x = adc16(base, 0xBA, 0);
    ram16_set(Player1 + c->x, r);
    c->y = r;
    c->a = adc16(ram16(0x7E5C3A), 0x0100, 0) & 0x0300;
    SetNZ16(c->a);
    ram16_set(0x7E5C3A, c->a);
    store_cv();
    Ret_RTL();
}

/* --- per-object tick routines --- */

/* C0:A120  Object timer (+$0C): counts down unless $0FFF (none); at zero sets +$0E bit 0
 * and runs the script step C0:249D. Only for objects with the active bit. */
static void ObjTimerTick(void)
{
    load_cv();
    uint16_t v0 = ind16(0x6A, 0);
    g_cpu->a = v0; SetNZ16(v0);
    if (v0 & 0x8000) {
        uint16_t v = ind16(0x6A, 0x0C);
        g_cpu->y = 0x0C; g_cpu->a = v; SetNZ16(v);
        int run = 1;
        if (v) {
            SetNZ16(cmp16(v, 0x0FFF));
            if (v == 0x0FFF) run = 0;
            else {
                v--;
                ind16_set(0x6A, 0x0C, v);
                g_cpu->a = v; SetNZ16(v);
                if (v) run = 0;
            }
        }
        if (run) {
            uint16_t e = ind16(0x6A, 0x0E) | 1;
            ind16_set(0x6A, 0x0E, e);
            g_cpu->y = 0x0E; g_cpu->a = e; SetNZ16(e);
            store_cv();
            CallLong(0xC0249D);
            Ret_RTL();
            return;
        }
    }
    store_cv();
    Ret_RTL();
}

/* C0:224A  With +$0E bit 12 clear: toggles bit 13 (or, when bit 14 is clear, sets bits 13-14,
 * reloads the frame data and clears +$6C); with it set and (bit 13 set or +$0C = $0FFF)
 * reloads the frame data. */
static void ObjFrameReload(void)
{
    uint16_t a = ind16(0x6A, 0), v;
    xlda(a);
    if (!(a & 0x8000)) { Ret_RTL(); return; }
    v = xl16(0x0E);
    ram16_set(0x4C, v);
    xbit(v, 0x1000);
    if (!(v & 0x1000)) {                       /* C0:2276 ObjFrameToggle */
        a = xl16(0x0E); xbit(a, 0x4000);
        if (a & 0x4000) {
            a &= 0xDFFF; xlda(a);
            ind16_set(0x6A, 0x0E, a);
            Ret_RTL();
            return;
        }
        a |= 0x6000; xlda(a);
        ind16_set(0x6A, 0x0E, a);
        CallLong(0xC021B0);
        CallLong(0xC021DC);
        g_cpu->y = 0x6C; xlda(0);
        ind16_set(0x6A, 0x6C, 0);
        Ret_RTL();
        return;
    }
    xlda(v); xbit(v, 0x2000);
    if (!(v & 0x2000)) {
        a = xl16(0x0C); xcmp(a, 0x0FFF);
        if (a != 0x0FFF) { Ret_RTL(); return; }
    }
    CallLong(0xC021B0);
    CallLong(0xC021DC);
    Ret_RTL();
}

/* C0:A4F7  Looks up the graphics index of the object's cell into +$AA, then ObjTileUpdate. */
static void ObjCellGfx(void)
{
    Cpu *c = g_cpu;
    ram16_set(0x4C, ind16(0x6A, 0x18));
    ram16_set(0x4A, ind16(0x6A, 0x10));
    CallLong(0xC0A515);
    uint16_t v = ram16(0x46);
    ind16_set(0x6A, 0xAA, v);
    c->a = v;
    c->y = 0xAA;
    CallLong(0xC0BEA6);
    Ret_RTL();
}

/* --- neighbour bomb scans (C0:AA13, AA93, AB0F, AB8B) --- */

/* Looks through the object list ($7E2620) for a bomb-like object (id >= $8400, type $EF or
 * +$52 bit 5 or +$02 bit 9) that is within 8 pixels on the first axis and 1..14 pixels
 * away on the other axis; then runs C0:B951 and C0:B968 and returns carry set (else clear).
 * first_y: the first axis is y (+$18), else x (+$10). obj_minus_self: the second difference is
 * object minus self (else self minus object, and the object's coordinate goes to $56). */
static void ob_scan_bombs(int first_y, int obj_minus_self)
{
    Cpu *c = g_cpu;
    uint16_t o1 = first_y ? 0x18 : 0x10, o2 = first_y ? 0x10 : 0x18;
    ram16_set(0x5E, ind16(0x6A, 0x10));
    ram16_set(0x5A, ind16(0x6A, 0x18));
    ram8_set(0x6F, ram8(0x6C));
    ram16_set(0x5C, 0);
    uint16_t self1 = ram16(first_y ? 0x5A : 0x5E), self2 = ram16(first_y ? 0x5E : 0x5A);
    uint16_t yy = 0x18;
    for (;;) {
        uint16_t x = ram16(0x5C);
        uint16_t o = ram16(0x7E2620 + x);
        if (o == 0xFFFF) { c->a = 0xFFFF; c->x = x; c->y = yy; SetNZ16(0); fc = 0; return; }
        cmp16(o, 0x8400);
        if (o >= 0x8400) {
            ram16_set(0x6D, o);
            int pass;
            yy = 0x7E;
            pass = ind16(0x6D, 0x7E) == 0x00EF;
            if (!pass) { yy = 0x52; pass = (ind16(0x6D, 0x52) & 0x20) != 0; }
            if (!pass) { yy = 0x02; pass = (ind16(0x6D, 2) & 0x200) != 0; }
            if (pass) {
                yy = o1;
                uint16_t d = sbc16(ind16(0x6D, o1), self1, 1);
                if (d & 0x8000) d = -d;
                cmp16(d, 8);
                if (d < 8) {
                    yy = o2;
                    uint16_t m = ind16(0x6D, o2);
                    uint16_t d2;
                    if (obj_minus_self) d2 = sbc16(m, self2, 1);
                    else { ram16_set(0x56, m); d2 = sbc16(self2, m, 1); }
                    cmp16(d2, 0x0F);
                    if (d2 != 0 && d2 < 0x0F) {
                        c->a = d2;
                        c->x = x;
                        c->y = o2;
                        store_cv();
                        CallLong(0xC0B951);
                        CallLong(0xC0B968);
                        fc = 1;
                        fv = GetFlag(FV);
                        return;
                    }
                }
            }
        }
        ram16_set(0x5C, ram16(0x5C) + 2);
    }
}

static void BombScanAx(void) { load_cv(); ob_scan_bombs(0, 0); store_cv(); Ret_RTL(); }
static void BombScanBx(void) { load_cv(); ob_scan_bombs(0, 1); store_cv(); Ret_RTL(); }
static void BombScanCy(void) { load_cv(); ob_scan_bombs(1, 1); store_cv(); Ret_RTL(); }
static void BombScanDy(void) { load_cv(); ob_scan_bombs(1, 0); store_cv(); Ret_RTL(); }

/* --- object script interpreter (C0:249D, loop head C0:24B2) --- */

/* C0:24B2  Dispatch of the script step at [$73]: the top nibble picks a handler address
 * (3 bytes in a 4-byte entry of the table at C0:24DE), which is jumped to through [$7F]. */
static void ob_script_dispatch(void)
{
    Cpu *c = g_cpu;
    uint16_t x = (ind16(0x73, 0) & 0xF000) >> 10;
    uint32_t t = 0xC024DE + x;
    uint8_t b0 = PeekLong8(t), b1 = PeekLong8(t + 1), b2 = PeekLong8(t + 2);
    ram8_set(0x7F, b0);
    ram8_set(0x80, b1);
    ram8_set(0x81, b2);
    c->a = b2;
    c->x = x + 2;
    SetNZ8(b2);
    SetFlag(FC, 0);
    JumpLong((uint32_t)b2 << 16 | b1 << 8 | b0);
}

static void ScriptStep(void)
{
    g_cpu->y = 0x72;
    ram8_set(0x73, ind8(0x6A, 0x70));
    ram8_set(0x74, ind8(0x6A, 0x71));
    ram8_set(0x75, ind8(0x6A, 0x72));
    ob_script_dispatch();
}

static void ScriptLoop(void) { ob_script_dispatch(); }

#define HOOKS_OBJECTS_B \
    { 0xC00000, "SceneScreenRegs", SceneScreenRegs, FM | FX, 0, 0 }, \
    { 0xC0A8D3, "ObjWish", ObjWish, FM | FX, 0, 0 }, \
    { 0xC0F672, "DecodeMapRuns76", DecodeMapRuns76, FM | FX, 0, 0 }, \
    { 0xC0F840, "DecodeMapRuns70", DecodeMapRuns70, FM | FX, 0, 0 }, \
    { 0xC0F1F5, "CopyCellMaps", CopyCellMaps, FM | FX, 0, 0 }, \
    { 0xC00CAA, "RandomPerFrame", RandomPerFrame, FM | FX, 0, 0 }, \
    { 0xC0A120, "ObjTimerTick", ObjTimerTick, FM | FX, 0, 0 }, \
    { 0xC0224A, "ObjFrameReload", ObjFrameReload, FM | FX, 0, 0 }, \
    { 0xC0A4F7, "ObjCellGfx", ObjCellGfx, FM | FX, 0, 0 }, \
    { 0xC0AA13, "BombScanAx", BombScanAx, FM | FX, 0, 0 }, \
    { 0xC0AA93, "BombScanBx", BombScanBx, FM | FX, 0, 0 }, \
    { 0xC0AB0F, "BombScanCy", BombScanCy, FM | FX, 0, 0 }, \
    { 0xC0AB8B, "BombScanDy", BombScanDy, FM | FX, 0, 0 }, \
    { 0xC0249D, "ScriptStep", ScriptStep, FM | FX, 0, 0 }, \
    { 0xC024B2, "ScriptLoop", ScriptLoop, FM | FX, 0, 0 }, \
    { 0xC0A98E, "ObjControl", ObjControl, FM | FX, 0, 0 }, \
    { 0xC0A92A, "ObjWishCell", ObjWishCell, FM | FX, 0, 0 },
#define HOOKS_OBJECTS \
    { 0xC09C7B, "ObjDrawPieces", ObjDrawPieces, FM | FX, 0, 0 }, \
    { 0xC0F085, "CellMapsA", Stage_CellBitmapsA, FM | FX, 0, 0 }, \
    { 0xC0F14E, "CellMapsB", Stage_CellBitmapsB, FM | FX, 0, 0 }, \
    { 0xC022E2, "ObjDirTrack", ObjDirTrack, FM | FX, 0, 0 }, \
    { 0xC02357, "ObjDirFlags", ObjDirFlags, FM | FX, 0, 0 }, \
    { 0xC0159E, "ScrollRegsFromStage", ScrollRegsFromStage, FM | FX, 0, 0 }, \
    { 0xC0209F, "DmaOamCh4", DmaOamCh4, FM | FX, 0, 0 }, \
    HOOKS_OBJECTS_B
