/* Routines translated by the c0a work item (see docs/port-parallel.md, round 2).
 * Included by game.c after the shared helpers.
 *
 * Convention: *_core() functions assume the carry/overflow in the globals
 * fc/fv (load_cv() before, store_cv() after); c0a_call() runs interpreted
 * or hooked code in between. */

static void c0a_call(uint32_t addr) { store_cv(); CallLong(addr); load_cv(); }

/* Register-exact helpers: each mirrors one instruction (16-bit accumulator unless
 * noted) so a routine's last instructions leave A/X/Y/N/Z as the asm does. */
static void c0a_lda(uint16_t v) { g_cpu->a = v; SetNZ16(v); }
static void c0a_lda8(uint8_t v) { g_cpu->a = (g_cpu->a & 0xFF00) | v; SetNZ8(v); }
static void c0a_bitz(uint16_t m) { SetFlag(FZ, !(g_cpu->a & m)); }
static void c0a_cmp(uint16_t a, uint16_t b) { fc = a >= b; SetNZ16((uint16_t)(a - b)); }
static uint16_t c0a_swap(uint16_t v) { return (uint16_t)(v << 8 | v >> 8); }
#define C0A_WRAP(name, core) \
    static void name(void) { load_cv(); core(); store_cv(); Ret_RTL(); }

/* C0:2975  Carry set when the cell tile at +$62 is $DC and $7E80C0+ has bit 11. */
static void c0a_2975_core(void)
{
    Cpu *c = g_cpu;
    c->y = 0x62;
    uint16_t x = ind16(0x6A, 0x62) & 0x7FFF;
    c->x = x;
    uint16_t a = ram16(0x7E807E + x);
    c0a_lda(a);
    SetNZ16((uint16_t)(a - 0xDC));
    if (a != 0xDC) { fc = 0; return; }
    a = ram16(0x7E80C0 + x);
    c0a_lda(a); c0a_bitz(0x800);
    fc = (a & 0x800) != 0;
}
C0A_WRAP(C0A_Sub2975, c0a_2975_core)

/* C0:2994  Zeroes eight words of the object at [$97]. */
static void c0a_2994_core(void)
{
    static const uint8_t off[] = { 0x14, 0x16, 0x24, 0x26, 0x1C, 0x1E, 0x2C, 0x2E };
    for (int i = 0; i < 8; i++) ind16_set(0x97, off[i], 0);
    g_cpu->a = 0; g_cpu->y = 0x2E;
    SetNZ16(0x2E);
}
static void C0A_Sub2994(void) { c0a_2994_core(); Ret_RTL(); }

/* C0:29C0  Runs C0:8BDA with [$6A] pointing at the object [$97] (saves and restores $40/$6A). */
static void c0a_29C0_core(void)
{
    ram16_set(0x7E5CB2, ram16(0x40));
    ram16_set(0x7E5CAE, ram16(0x6A));
    ram8_set(0x7E5CB0, ram8(0x6C));
    ram16_set(0x6A, ram16(0x97));
    ram8_set(0x6C, ram8(0x99));
    SetM8(0);
    c0a_call(0xC08BDA);
    ram16_set(0x40, ram16(0x7E5CB2));
    ram16_set(0x6A, ram16(0x7E5CAE));
    ram8_set(0x6C, ram8(0x7E5CB0));
    g_cpu->a = (ram16(0x7E5CAE) & 0xFF00) | ram8(0x7E5CB0);
    SetNZ8(ram8(0x7E5CB0));
    SetM8(0);
}
C0A_WRAP(C0A_Sub29C0, c0a_29C0_core)

/* C0:29FD  Object [$6A] with +$6E bit 6: marks +$0E bit 9 once and, for every
 * enemy of the object list whose +$52 bit 5 and +$06 point back at this object
 * (and whose cell is not tile $43), zeroes its velocities and runs C0:8BDA on it. */
static void c0a_29FD_core(void)
{
    Cpu *c = g_cpu;
    c->y = 0x6E;
    uint16_t w = ind16(0x6A, 0x6E);
    c0a_lda(w); c0a_bitz(0x40);
    c->y = 0x0E;
    uint16_t e = ind16(0x6A, 0x0E);
    if (!(w & 0x40)) {
        e &= 0xFDFF;
        ind16_set(0x6A, 0x0E, e);
        c0a_lda(e);
        return;
    }
    c0a_lda(e); c0a_bitz(0x200);
    if (e & 0x200) return;
    e |= 0x200;
    ind16_set(0x6A, 0x0E, e);
    ram8_set(0x99, 0x7E);
    c->a = (e & 0xFF00) | 0x7E;
    SetNZ8(0x7E);
    ram16_set(0x40, 0);
    for (;;) {
        uint16_t x = ram16(0x40);
        uint16_t a = ram16(0x7E2620 + x);
        c->x = x;
        c0a_lda(a); c0a_cmp(a, 0xFFFF);
        if (a == 0xFFFF) return;
        c0a_cmp(a, 0x8400);
        if (a >= 0x8400) {
            ram16_set(0x97, a);
            c->y = 0x52;
            w = ind16(0x97, 0x52);
            c0a_lda(w); c0a_bitz(0x20);
            if (w & 0x20) {
                c->y = 6;
                uint16_t v = ind16(0x97, 6);
                c0a_lda(v);
                ram16_set(0x42, v);
                uint16_t t = ram16(0x6A) & 0x7FFF;
                c0a_lda(t);
                t = c0a_swap(t);
                c->a = t; SetNZ8(t & 0xFF);
                c0a_cmp(t, ram16(0x42));
                if (t == ram16(0x42)) {
                    c->y = 0xA8;
                    uint16_t cell = ind16(0x97, 0xA8);
                    c0a_lda(cell);
                    c->x = cell;
                    uint16_t tile = ram16(TileMap + cell);
                    c0a_lda(tile); c0a_cmp(tile, 0x43);
                    if (tile != 0x43) {
                        c0a_2994_core();
                        c0a_29C0_core();
                    }
                }
            }
        }
        ram16_set(0x40, ram16(0x40) + 2);
    }
}
C0A_WRAP(C0A_Sub29FD, c0a_29FD_core)

/* C0:2B25  Collects the live bombs of owner $48 (bomb +$06) into $7E29E0 (pointers)
 * and $7E2A10 (+$05 = fuse), both $FFFF-terminated; carry set at exit. */
static void c0a_2B25_core(void)
{
    Cpu *c = g_cpu;
    uint16_t y = c->y;
    ram8_set(0x7C, 0x00); ram8_set(0x7D, 0x20); ram8_set(0x7E, 0x7F);
    ram16_set(0x7E29E0, 0xFFFF);
    ram16_set(0x7E2A10, 0xFFFF);
    ram16_set(0x40, 0);
    ram16_set(0x42, 0);
    for (;;) {
        uint16_t x = ram16(0x40);
        uint16_t b = ram16(BombList + x);
        if (b == 0xFFFF) {
            c->a = 0xFFFF; c->x = x; c->y = y;
            fc = 1;
            SetNZ16(0);
            return;
        }
        ram16_set(0x7C, b);
        uint16_t w = ind16(0x7C, 0);
        if (!(w & 0x4000) && (w & 1)) {
            y = 6;
            uint8_t o = ind8(0x7C, 6);
            if (o == ram8(0x48)) {
                uint16_t k = ram16(0x42);
                ram16_set(0x7E29E0 + k, b);
                y = 5;
                ram16_set(0x7E2A10 + k, ind8(0x7C, 5));
                k += 2;
                ram16_set(0x42, k);
                ram16_set(0x7E29E0 + k, 0xFFFF);
                ram16_set(0x7E2A10 + k, 0xFFFF);
            }
        }
        ram16_set(0x40, ram16(0x40) + 2);
    }
}
C0A_WRAP(C0A_Sub2B25, c0a_2B25_core)

/* C0:2AB5  Sorts the collected bombs by fuse (ascending) and flags the first
 * one not yet marked (bit 12): its +$04 = 2 and bit 7 set. */
static void c0a_2AB5_core(void)
{
    Cpu *c = g_cpu;
    uint16_t w = ram16(0x7E29E0);
    c0a_lda(w);
    if (w & 0x8000) return;
    w = ram16(0x7E29E2);
    c0a_lda(w);
    uint16_t x;
    if (!(w & 0x8000)) {
        for (x = 2;; x += 2) {
            uint16_t a = ram16(0x7E2A10 + x);
            c->x = x;
            c0a_lda(a);
            if (a & 0x8000) break;
            uint16_t first = ram16(0x7E2A10);
            c0a_cmp(a, first);
            if (!fc) {
                uint16_t t = ram16(0x7E29E0 + x);
                ram16_set(0x7E2A10 + x, first);
                ram16_set(0x7E2A10, a);
                ram16_set(0x7E29E0 + x, ram16(0x7E29E0));
                ram16_set(0x7E29E0, t);
                c->a = t; c->y = t;
                SetNZ16(t);
            }
        }
    }
    x = 0;
    for (;;) {
        uint16_t a = ram16(0x7E29E0 + x);
        c->x = x;
        c0a_lda(a);
        if (a & 0x8000) {
            a = ram16(0x7E29E0);
            c0a_lda(a);
            ram16_set(0x7C, a);
            break;
        }
        ram16_set(0x7C, a);
        w = ind16(0x7C, 0);
        c0a_lda(w); c0a_bitz(0x1000);
        if (!(w & 0x1000)) break;
        x += 2;
    }
    c->y = 4;
    ind8_set(0x7C, 4, 2);
    uint16_t v = 0x80 | ind16(0x7C, 0);
    ind16_set(0x7C, 0, v);
    c0a_lda(v);
}
C0A_WRAP(C0A_Sub2AB5, c0a_2AB5_core)

/* C0:2A7A  Object [$6A]: with +$6E bit 15 and +$0E bit 11 not yet set, sets it
 * and does the bomb ordering for owner = [$6A] >> 8. */
static void c0a_2A7A_core(void)
{
    Cpu *c = g_cpu;
    c->y = 0x6E;
    uint16_t w = ind16(0x6A, 0x6E);
    c0a_lda(w); c0a_bitz(0x8000);
    c->y = 0x0E;
    uint16_t e = ind16(0x6A, 0x0E);
    if (!(w & 0x8000)) {
        e &= 0xF7FF;
        ind16_set(0x6A, 0x0E, e);
        c0a_lda(e);
        return;
    }
    c0a_lda(e); c0a_bitz(0x800);
    if (e & 0x800) return;
    e |= 0x800;
    ind16_set(0x6A, 0x0E, e);
    c0a_lda(e);
    uint16_t v = ram16(0x6A) & 0x07FF;
    c0a_lda(v);
    v = c0a_swap(v);
    c->a = v; SetNZ8(v & 0xFF);
    ram16_set(0x48, v);
    c0a_2B25_core();
    c0a_2AB5_core();
}
C0A_WRAP(C0A_Sub2A7A, c0a_2A7A_core)

/* C0:2945  Per-object bomb handling for an active player object [$6A]. */
static void c0a_2945_core(void)
{
    Cpu *c = g_cpu;
    uint16_t w = ind16(0x6A, 0);
    c0a_lda(w);
    if (!(w & 0x8000)) return;
    c0a_bitz(0x800);
    if (w & 0x800) return;
    c->y = 0x52;
    w = ind16(0x6A, 0x52);
    c0a_lda(w); c0a_bitz(1);
    if (w & 1) return;
    c->y = 2;
    w = ind16(0x6A, 2);
    c0a_lda(w);
    if (w & 0x8000) {
        c0a_2975_core();
        if (!fc) return;
    }
    c0a_call(0xC03082);        /* BombButton */
    SetM8(0);
    c0a_2A7A_core();
    c0a_29FD_core();
}
C0A_WRAP(C0A_Sub2945, c0a_2945_core)

/* C0:362B  Object [$6A]: counts down +$FC, else steps the +$F9 index into the table
 * at C5:EE5D (word per step; bit 15 = sets +$04 bit 6; $FFFF wraps the index). */
static void c0a_362B_core(void)
{
    Cpu *c = g_cpu;
    c->y = 0xFC;
    uint16_t cnt = ind16(0x6A, 0xFC);
    c0a_lda(cnt);
    if (cnt) {
        cnt--;
        c0a_lda(cnt);
        if (cnt) { ind16_set(0x6A, 0xFC, cnt); return; }
    }
    for (;;) {
        c->y = 0xF9;
        uint8_t i = ind8(0x6A, 0xF9);
        uint16_t ax = (c->a & 0xFF00) | i;
        c->a = ax;
        ind8_set(0x6A, 0xF9, i + 1);
        fc = ax >> 15;
        uint16_t t = (uint16_t)(ax << 1) & 0xFF;
        c->a = t; c->x = t; SetNZ16(t);
        uint16_t v = PeekLong16(0xC5EE5D + t);
        c0a_lda(v); c0a_cmp(v, 0xFFFF);
        if (v == 0xFFFF) {
            c->y = 0xF9; c->a = 0; SetNZ16(0);
            ind8_set(0x6A, 0xF9, 0);
            continue;
        }
        c->x = v;
        ind16_set(0x6A, 0xFC, v & 0x7FFF);
        uint16_t f = ind16(0x6A, 4) & 0xFFBF;
        ind16_set(0x6A, 4, f);
        c->y = 4;
        c0a_lda(v); c0a_bitz(0x8000);
        if (v & 0x8000) {
            f |= 0x40;
            ind16_set(0x6A, 4, f);
            c0a_lda(f);
        }
        return;
    }
}
C0A_WRAP(C0A_Sub362B, c0a_362B_core)

/* C0:3686  Object [$6A]: with +$F5 = 0/1 (stepping animation) sets +$04 bit 7, else
 * clears +$04 bits 6-7 and copies the +$E0..+$E2 counters to +$F0..+$F2. */
static void c0a_3686_core(void)
{
    Cpu *c = g_cpu;
    uint16_t w = ind16(0x6A, 0);
    c0a_lda(w);
    if (!(w & 0x8000)) return;
    c->y = 0xF5;
    uint8_t m = ind8(0x6A, 0xF5);
    c->a = (w & 0xFF00) | m; SetNZ8(m);
    if (m) {
        fc = 1;
        SetNZ8((uint8_t)(m - 1));
        if (m == 1) { SetM8(0); c0a_362B_core(); }
        c->y = 4;
        uint16_t f = ind16(0x6A, 4) | 0x80;
        ind16_set(0x6A, 4, f);
        c0a_lda(f);
        return;
    }
    c->y = 4;
    uint16_t f = ind16(0x6A, 4);
    c0a_lda(f); c0a_bitz(0x80);
    if (!(f & 0x80)) return;
    f &= 0xFF3F;
    ind16_set(0x6A, 4, f);
    uint8_t d = ind8(0x6A, 0xE1), sub = ind8(0x6A, 0xF8);
    uint8_t r = (uint8_t)(d - sub);
    ind8_set(0x6A, 0xF0, ind8(0x6A, 0xE0));
    ind8_set(0x6A, 0xF2, ind8(0x6A, 0xE2));
    ind8_set(0x6A, 0xF1, r);
    fc = d >= sub;
    fv = ((d ^ sub) & (d ^ r) & 0x80) != 0;
    c->a = (f & 0xFF00) | r;
    c->y = 0xF1;
    SetNZ16(0xF1);
}
static void C0A_Sub3686(void) { load_cv(); c0a_3686_core(); store_cv(); SetM8(0); Ret_RTL(); }

/* C0:0C36  Fades $30 (screen brightness) up by one every third frame towards $0F. */
static void C0A_Sub0C36(void)
{
    Cpu *c = g_cpu;
    uint8_t b = ram8(0x30);
    uint16_t a = b & 0x0F;
    c0a_lda(a);
    SetFlag(FC, a >= 0x0F);
    SetNZ16((uint16_t)(a - 0x0F));
    if (a < 0x0F) {
        uint16_t t = ram16(0x7E5E32) + 1;
        ram16_set(0x7E5E32, t);
        c0a_lda(t);
        SetFlag(FC, t >= 3);
        SetNZ16((uint16_t)(t - 3));
        if (t >= 3) {
            c->a = (t & 0xFF00) | b;
            SetFlag(FC, b >= 0x0F);
            SetNZ8((uint8_t)(b - 0x0F));
            if (b != 0x0F) { ram8_set(0x30, b + 1); SetNZ8((uint8_t)(b + 1)); }
        }
    }
    SetM8(0);
    Ret_RTL();
}

/* C0:0A27  Counts the time-up timer ($7E5C56) down unless 0 or $FFFF. */
static void C0A_Sub0A27(void)
{
    uint16_t t = ram16(0x7E5C56);
    c0a_lda(t);
    if (t) {
        SetFlag(FC, t == 0xFFFF);
        SetNZ16((uint16_t)(t + 1));
        if (t != 0xFFFF) {
            ram16_set(0x7E5C56, t - 1);
            c0a_lda(t - 1);
        }
    }
    Ret_RTL();
}

/* C0:14F4  Copies $10 words from [$73] to [$6D],Y, X times (advancing $73 by 32 per
 * round, $40 ends 0, Y += 32 X, X ends 0). */
static void C0A_Sub14F4(void)
{
    Cpu *c = g_cpu;
    uint16_t y = c->y, x = c->x;
    uint32_t dst = ram16(0x6D) | (uint32_t)ram8(0x6F) << 16;
    uint32_t bank = (uint32_t)ram8(0x75) << 16;
    uint16_t src = ram16(0x73);
    uint16_t a = 0;
    do {
        for (int i = 0; i < 16; i++) {
            a = PeekLong16(bank | src);
            WriteLong16(dst + y, a);
            y += 2; src += 2;
        }
        x--;
    } while (x);
    ram16_set(0x73, src);
    ram16_set(0x40, 0);
    c->a = a; c->x = 0; c->y = y;
    SetNZ16(0);
    Ret_RTL();
}

/* C0:0617  Every other frame: the player-slot blink counters; toggles the $7E2420+$BE word
 * (7D83/BF) when its countdown ($7E5C62) ran out; then the four per-player pad
 * graphics uploads C0:06B7, 076B, 081D, 08CF (the last three in battle mode only). */
static void c0a_player_gfx(unsigned n, uint16_t mask, uint16_t toggle, uint32_t cnt,
                           uint32_t a0, uint32_t a1, uint32_t b0, uint32_t b1)
{
    uint32_t base = 0x7E80F5 + 0x100 * n;
    uint8_t b = ram8(base);
    uint16_t v;
    int zero_case;
    c0a_lda8(b);
    if (n == 0) SetFlag(FC, 1);              /* cmp.b #0 */
    SetM8(0);
    if (b == 0) {
        v = ram16(0x7E5C60);
        c0a_lda(v); c0a_bitz(mask);
        if (v & mask) return;
        v |= mask;
        ram16_set(0x7E5C60, v); c0a_lda(v);
        zero_case = 1;
    } else {
        v = ram16(0x7E5C60) & ~mask;
        ram16_set(0x7E5C60, v); c0a_lda(v);
        uint16_t t = ram16(cnt);
        c0a_lda(t);
        if (t) { ram16_set(cnt, t - 1); c0a_lda(t - 1); return; }
        ram16_set(cnt, 3); c0a_lda(3);
        v = ram16(0x7E5C60); c0a_lda(v);
        v ^= toggle; c0a_lda(v);
        ram16_set(0x7E5C60, v); c0a_bitz(toggle);
        zero_case = !(v & toggle);
    }
    uint16_t w = ram16(0x7E8004 + 0x100 * n);
    c0a_lda(w); c0a_bitz(0x100);
    int hi = (w & 0x100) != 0;
    CallLong(zero_case ? (hi ? a0 : a1) : (hi ? b0 : b1));
}

static void c0a_0617_core(void)
{
    Cpu *c = g_cpu;
    uint16_t w = ram16(0x32);
    c0a_lda(w); c0a_bitz(1);
    if (!(w & 1)) return;
    uint16_t t = ram16(0x7E5C62);
    c0a_lda(t);
    if (t) {
        ram16_set(0x7E5C62, t - 1); c0a_lda(t - 1);
    } else {
        ram16_set(0x7E5C62, 1); c0a_lda(1);
        uint16_t v = ram16(0x7E5C60); c0a_lda(v);
        v ^= 0x10; c0a_lda(v);
        ram16_set(0x7E5C60, v);
        c->y = 0xBF; SetNZ16(c->y); c0a_bitz(0x10);
        if (v & 0x10) { c->y = 0x7D83; SetNZ16(c->y); }
        c->x = 0xBE; SetNZ16(c->x);
        c0a_lda(c->y);
        ram16_set(0x7E2420 + 0xBE, c->y);
    }
    ram8_set(0x6D, 0x20); ram8_set(0x6E, 0x24); ram8_set(0x6F, 0x7E);
    c0a_lda8(0x7E);
    SetM8(0);
    c0a_player_gfx(0, 0x800, 0x08, 0x7E5C64, 0xC0101C, 0xC01037, 0xC00676, 0xC00691);
    w = ram16(0xB9);
    c0a_lda(w);
    if (w & 0x8000) {
        c0a_player_gfx(1, 0x400, 0x04, 0x7E5C66, 0xC010DC, 0xC010F7, 0xC0072A, 0xC00745);
        c0a_player_gfx(2, 0x200, 0x02, 0x7E5C68, 0xC0119C, 0xC011B7, 0xC007DC, 0xC007F7);
        c0a_player_gfx(3, 0x100, 0x01, 0x7E5C6A, 0xC0125C, 0xC01277, 0xC0088E, 0xC008A9);
    }
}
static void C0A_Sub0617(void) { c0a_0617_core(); SetM8(0); Ret_RTL(); }

/* Players n (0-3) are at $7E8000 + $100 n. When player j (alive: bit 11 and +$52 bit 0
 * clear) stands on the cell of player i, swaps their +$F5/+$E9 bytes once (flag
 * `bit` in $7E5C5E) and restarts both objects with C0:01EE; the flag clears when
 * they part. Carry follows the last compare/callee. */
static void c0a_pair(unsigned i, unsigned j, uint16_t bit)
{
    Cpu *c = g_cpu;
    uint32_t A = 0x7E8000 + 0x100 * i, B = 0x7E8000 + 0x100 * j;
    uint16_t w = ram16(B);
    c0a_lda(w); c0a_bitz(0x800);
    if (w & 0x800) return;
    w = ram16(B + 0x52);
    c0a_lda(w); c0a_bitz(1);
    if (w & 1) return;
    uint16_t ca = ram16(A + 0xA8), cb = ram16(B + 0xA8);
    c0a_lda(ca); c0a_cmp(ca, cb);
    if (ca != cb) {
        w = ram16(0x7E5C5E) & ~bit;
        ram16_set(0x7E5C5E, w);
        c0a_lda(w);
        return;
    }
    w = ram16(0x7E5C5E);
    c0a_lda(w); c0a_bitz(bit);
    if (w & bit) return;
    w |= bit;
    ram16_set(0x7E5C5E, w);
    c0a_lda(w);
    SetM8(1);
    static const uint8_t offs[] = { 0xF5, 0xE9 };
    for (int k = 0; k < 2; k++) {
        c0a_lda8(ram8(A + offs[k]));
        c->x = c->a; SetNZ16(c->x);
        c0a_lda8(ram8(B + offs[k]));
        ram8_set(A + offs[k], c->a & 0xFF);
        c->a = (c->a & 0xFF00) | (c->x & 0xFF); SetNZ8(c->a & 0xFF);
        ram8_set(B + offs[k], c->a & 0xFF);
    }
    for (int k = 0; k < 2; k++) {
        uint32_t o = k ? B : A;
        ram8_set(0x6A, 0); ram8_set(0x6B, (o >> 8) & 0xFF); ram8_set(0x6C, 0x7E);
        c0a_lda8(0x7E);
        SetM8(0);
        c0a_call(0xC001EE);
        SetM8(1);
    }
    SetM8(0);
}

/* C0:02AB  Player 0 against players 1-3 (entry: +$52 bit 0 of player 0 clear). */
static void c0a_02AB_core(void)
{
    c0a_lda(ram16(0x7E8052)); c0a_bitz(1);
    if (ram16(0x7E8052) & 1) return;
    c0a_pair(0, 1, 0x01); c0a_pair(0, 2, 0x02); c0a_pair(0, 3, 0x04);
}
C0A_WRAP(C0A_Sub02AB, c0a_02AB_core)

/* C0:0445  Player 1 against players 2-3. */
static void c0a_0445_core(void)
{
    c0a_lda(ram16(0x7E8152)); c0a_bitz(1);
    if (ram16(0x7E8152) & 1) return;
    c0a_pair(1, 2, 0x08); c0a_pair(1, 3, 0x10);
}
C0A_WRAP(C0A_Sub0445, c0a_0445_core)

/* C0:055A  Player 2 against player 3. */
static void c0a_055A_core(void)
{
    c0a_lda(ram16(0x7E8252)); c0a_bitz(1);
    if (ram16(0x7E8252) & 1) return;
    c0a_pair(2, 3, 0x20);
}
C0A_WRAP(C0A_Sub055A, c0a_055A_core)

/* C0:05EA  Battle mode: player-vs-player cell sharing for every player alive. */
static void C0A_Sub05EA(void)
{
    uint16_t w = ram16(0xB9);
    c0a_lda(w);
    if (!(w & 0x8000)) { Ret_RTL(); return; }
    load_cv();
    w = ram16(0x7E8000); c0a_lda(w); c0a_bitz(0x800);
    if (!(w & 0x800)) c0a_02AB_core();
    w = ram16(0x7E8100); c0a_lda(w); c0a_bitz(0x800);
    if (!(w & 0x800)) c0a_0445_core();
    w = ram16(0x7E8200); c0a_lda(w); c0a_bitz(0x800);
    if (!(w & 0x800)) c0a_055A_core();
    store_cv();
    SetM8(0);
    Ret_RTL();
}


/* Dispatch through a 3-byte table entry copied to $7F-$81 then jml [$7F]: leaves the
 * registers as the asm does (A keeps its high byte, X = x + 2, N/Z of the byte). */
static void c0a_jml7F(uint32_t tbl, uint16_t x, uint16_t a_before, uint16_t y)
{
    Cpu *c = g_cpu;
    uint8_t b0 = PeekLong8(tbl + x), b1 = PeekLong8(tbl + x + 1), b2 = PeekLong8(tbl + x + 2);
    ram8_set(0x7F, b0); ram8_set(0x80, b1); ram8_set(0x81, b2);
    c->a = (a_before & 0xFF00) | b2;
    c->x = (uint16_t)(x + 2);
    c->y = y;
    SetNZ8(b2);
    SetM8(0);
    JumpLong(b0 | b1 << 8 | b2 << 16);
}

/* C0:8230  Active object [$6A] (bit 11 clear, +$7E bit 7 clear): jumps through the table
 * at C0:826D indexed by +$7E bits 8-11 (4 bytes per entry). */
static void C0A_Sub8230(void)
{
    Cpu *c = g_cpu;
    uint16_t w = ind16(0x6A, 0);
    c0a_lda(w);
    if (!(w & 0x8000)) { Ret_RTL(); return; }
    c0a_bitz(0x800);
    if (w & 0x800) { Ret_RTL(); return; }
    c->y = 0x7E;
    uint16_t v = ind16(0x6A, 0x7E);
    c0a_lda(v); c0a_bitz(0x80);
    if (v & 0x80) { Ret_RTL(); return; }
    uint16_t g = (v & 0x0F00) >> 6;
    SetFlag(FC, 0);
    c0a_jml7F(0xC0826D, g, g, 0x7E);
}

/* C0:5741  Jumps through the stage table at C5:EB7F (4 bytes per stage). */
static void C0A_Sub5741(void)
{
    uint16_t st = ram16(0x1A);
    SetFlag(FC, (st >> 14) & 1);
    c0a_jml7F(0xC5EB7F, (uint16_t)(st << 2), (uint16_t)(st << 2), g_cpu->y);
}

/* C0:4337  BattleTileHandler: by the cell's item code ($09 -> C0:4468, $11 -> C0:4DE1),
 * else through the table at C5:EBBF indexed by the tile & $3F. */
static void C0A_BattleTile(void)
{
    Cpu *c = g_cpu;
    uint16_t cell = ind16(0x6A, 0xA8);
    uint16_t a = PeekLong16(CellItems + cell) & 0x3F;
    c->x = cell; c->y = 0xA8; c->a = a;
    if (a == 9 || a == 0x11) {
        SetFlag(FC, 1);
        SetNZ16(a - (a == 9 ? 9 : 0x11));
        JumpLong(a == 9 ? 0xC04468 : 0xC04DE1);
        return;
    }
    SetFlag(FC, 0);
    uint16_t t = (PeekLong16(TileMap + cell) & 0x3F) << 2;
    c0a_jml7F(0xC5EBBF, t, t, 0xA8);
}

/* C0:986A  Object [$6A] with +$B4 & $3F = 4: C0:980D, then jumps through the table at
 * C5:F145 indexed by the graphics code of +$AA. */
static void C0A_Sub986A(void)
{
    uint8_t v = ind8(0x6A, 0xB4) & 0x3F;
    g_cpu->y = 0xB4;
    g_cpu->a = v;
    SetFlag(FC, v >= 4);
    SetNZ8((uint8_t)(v - 4));
    if (v != 4) { SetM8(0); Ret_RTL(); return; }
    SetM8(0);
    CallLong(0xC0980D);
    SetM8(0);
    uint16_t g = (PeekLong8(TileGfxMap + ind16(0x6A, 0xAA)) & 0xFF) << 1;
    SetFlag(FC, 0);
    c0a_jml7F(0xC5F145, g, g, 0xAA);
}

/* C0:21B0  Object [$6A]: copies the 3-byte pointer at C2:01A5 + 4 * (+$50) to +$76 and $7C. */
static void C0A_Sub21B0(void)
{
    Cpu *c = g_cpu;
    uint16_t o = ind16(0x6A, 0x50);
    uint16_t x = o << 2;
    SetFlag(FC, (o >> 14) & 1);
    for (int i = 0; i < 3; i++) {
        uint8_t b = PeekLong8(0xC201A5 + x + i);
        ind8_set(0x6A, 0x76 + i, b);
        ram8_set(0x7C + i, b);
    }
    uint8_t b2 = PeekLong8(0xC201A5 + x + 2);
    c->a = (x & 0xFF00) | b2; c->x = x + 2; c->y = 0x78;
    SetNZ8(b2);
    SetM8(0);
    Ret_RTL();
}

/* C0:21DC  Object [$6A]: picks the 2-byte entry from the table at [$76] (C2:01CD + 4 * +$50)
 * at +$6A (or +$20 further when +$6E has bits 8-11) and adds it to $7C; copies the
 * 2 bytes at [$7C] and the 3rd table byte to +$70..+$72; clears +$0C. */
static void C0A_Sub21DC(void)
{
    Cpu *c = g_cpu;
    uint16_t x = ind16(0x6A, 0x50) << 2;
    for (int i = 0; i < 3; i++) ram8_set(0x76 + i, PeekLong8(0xC201CD + x + i));
    uint16_t o = ind16(0x6A, 0x6A);
    ram16_set(0x46, ind16(0x76, o));
    if (ind16(0x6A, 0x6E) & 0x0F00)
        ram16_set(0x46, ind16(0x76, (uint16_t)(o + 0x20)));
    load_cv();
    ram16_set(0x7C, adc16(ram16(0x46), ram16(0x7C), 0));
    store_cv();
    ind8_set(0x6A, 0x70, ind8(0x7C, 0));
    ind8_set(0x6A, 0x71, ind8(0x7C, 1));
    ind8_set(0x6A, 0x72, ram8(0x78));
    ind16_set(0x6A, 0x0C, 0);
    c->a = 0; c->y = 0x0C; c->x = o;
    SetNZ16(0x0C);
    SetM8(0);
    Ret_RTL();
}

/* C0:1EB1  Clears OAM and the object area, NmiFrames/$34 = 0, the object list $7E2620 ($200 words) = $FFFF. */
static void C0A_Sub1EB1(void)
{
    Cpu *c = g_cpu;
    SetM8(0); SetX8(0);
    CallLong(0xC020FA);
    SetM8(0); SetX8(0);
    CallLong(0xC01ED5);
    SetM8(0); SetX8(0);
    ram16_set(0x32, 0);
    ram16_set(0x34, 0);
    for (int i = 0; i < 0x200; i++) ram16_set(0x7E2620 + 2 * i, 0xFFFF);
    c->a = 0xFFFF; c->x = 0x400; c->y = 0;
    SetNZ16(0);
    Ret_RTL();
}

/* C0:28F6  Builds the object lists: $7E2620 = pointers and $7E26A0 = cells (+$A8) of the 32
 * objects at $7E8000 + $100 n whose first word has bit 15 set; $FFFF terminated. */
static void C0A_Sub28F6(void)
{
    Cpu *c = g_cpu;
    ram8_set(0x6A, 0); ram8_set(0x6B, 0x80); ram8_set(0x6C, 0x7E);
    ram16_set(0xB7, 0);
    ram16_set(0x7E2620, 0xFFFF);
    uint16_t x = 0;
    for (int n = 0; n < 0x20; n++) {
        uint16_t p = 0x8000 + 0x100 * n;
        if (PeekLong16(0x7E0000 + p) & 0x8000) {
            ram16_set(0x7E2620 + x, p);
            ram16_set(0x7E26A0 + x, PeekLong16(0x7E0000 + p + 0xA8));
            x += 2;
            ram16_set(0x7E2620 + x, 0xFFFF);
            ram16_set(0x7E26A0 + x, 0xFFFF);
        }
    }
    ram16_set(0x6A, 0xA000);
    ram16_set(0x1E, 0);
    SetFlag(FC, 0); SetFlag(FV, 0);
    c->a = 0xA000; c->x = x; c->y = 0xA8;
    SetNZ16(0);
    Ret_RTL();
}

/* C0:0E88  Copies $1C0 bytes (one 16-bit move per byte step) from C5:FD75 to $7E3730. */
static void C0A_Sub0E88(void)
{
    Cpu *c = g_cpu;
    uint16_t a = 0;
    for (int i = 0; i < 0x1C0; i++) {      /* x advances by one: overlapping words */
        a = PeekLong16(0xC5FD75 + i);
        ram16_set(0x7E3730 + i, a);
    }
    c->a = a; c->x = 0x1C0; c->y = 0;
    SetNZ16(0);
    Ret_RTL();
}

/* C0:1582  Zeroes the whole palette (CGRAM address 0, $200 data bytes). */
static void C0A_Sub1582(void)
{
    ppu_w(0x2121, 0);
    for (int i = 0; i < 0x100; i++) { ppu_w(0x2122, 0); ppu_w(0x2122, 0); }
    g_cpu->y = 0;
    g_cpu->a &= 0xFF00;
    SetNZ16(0);
    SetM8(0);
    Ret_RTL();
}

/* C0:1D63  $7F0000 and $7E3D88: $100 words = $FFFF. */
static void C0A_Sub1D63(void)
{
    Cpu *c = g_cpu;
    for (int i = 0; i < 0x100; i++) { ram16_set(0x7F0000 + 2 * i, 0xFFFF); ram16_set(0x7E3D88 + 2 * i, 0xFFFF); }
    c->a = 0xFFFF; c->x = 0x200; c->y = 0;
    SetNZ16(0);
    Ret_RTL();
}

/* C0:14DD  Like C0:14F4, the source pointer in $70. */
static void C0A_Sub14DD(void)
{
    Cpu *c = g_cpu;
    uint16_t y = c->y, x = c->x;
    uint32_t dst = ram16(0x6D) | (uint32_t)ram8(0x6F) << 16;
    uint32_t bank = (uint32_t)ram8(0x72) << 16;
    uint16_t src = ram16(0x70);
    uint16_t a = 0;
    do {
        for (int i = 0; i < 16; i++) {
            a = PeekLong16(bank | src);
            WriteLong16(dst + y, a);
            y += 2; src += 2;
        }
        x--;
    } while (x);
    ram16_set(0x70, src);
    ram16_set(0x40, 0);
    c->a = a; c->x = 0; c->y = y;
    SetNZ16(0);
    Ret_RTL();
}

/* C0:1FB5  Copies $80 words from the stage's two table pointers (C5:D9A2 / C5:D9B9, by
 * world) to $7F7100 and $7F7300. */
static void C0A_Sub1FB5(void)
{
    Cpu *c = g_cpu;
    uint16_t x = (ram16(0x1A) & 0xF0) >> 2;
    ram8_set(0x97, PeekLong8(0xC5D9A2 + x));     ram8_set(0x94, PeekLong8(0xC5D9B9 + x));
    ram8_set(0x98, PeekLong8(0xC5D9A2 + x + 1)); ram8_set(0x95, PeekLong8(0xC5D9B9 + x + 1));
    ram8_set(0x99, PeekLong8(0xC5D9A2 + x + 2)); ram8_set(0x96, PeekLong8(0xC5D9B9 + x + 2));
    uint16_t a = 0;
    for (int i = 0; i < 0x80; i++) {
        a = ind16(0x97, 2 * i);
        ram16_set(0x7F7100 + 2 * i, a);
        a = ind16(0x94, 2 * i);
        ram16_set(0x7F7300 + 2 * i, a);
    }
    ram16_set(0x40, 0);
    SetFlag(FC, 0);
    c->a = a; c->x = 0x100; c->y = 0x100;
    SetNZ16(0);
    SetM8(0);
    Ret_RTL();
}

/* C0:1F79  Copies $20 words from C7:0100 to $7F6C00 and from C7:0140 to $7F6E00. */
static void C0A_Sub1F79(void)
{
    Cpu *c = g_cpu;
    uint16_t a = 0;
    ram8_set(0x97, 0x00); ram8_set(0x94, 0x40); ram8_set(0x98, 0x01);
    ram8_set(0x95, 0x01); ram8_set(0x99, 0xC7); ram8_set(0x96, 0xC7);
    for (int i = 0; i < 0x20; i++) {
        a = PeekLong16(0xC70100 + 2 * i);
        ram16_set(0x7F6C00 + 2 * i, a);
        a = PeekLong16(0xC70140 + 2 * i);
        ram16_set(0x7F6E00 + 2 * i, a);
    }
    ram16_set(0x40, 0);
    c->a = a; c->x = 0x40; c->y = 0x40;
    SetNZ16(0);
    SetM8(0);
    Ret_RTL();
}

/* C0:1D7A  Clears the first word of the 40 bomb objects at $7F2000 + $100 n. */
static void C0A_Sub1D7A(void)
{
    Cpu *c = g_cpu;
    for (int n = 0; n < 0x28; n++) ram16_set(0x7F2000 + 0x100 * n, 0);
    c->a = 0x2800; c->x = 0x2800; c->y = 0;
    SetFlag(FC, 0); SetFlag(FV, 0);
    SetNZ16(0);
    Ret_RTL();
}

/* C0:2869  For the four players in list order ($7E2A70): object +$08 = $30 + 8 n. */
static void C0A_Sub2869(void)
{
    ram16_set(0x20, 0x30);
    ram16_set(0x22, 4);
    ram8_set(0x6A, 0); ram8_set(0x6B, 0x80); ram8_set(0x6C, 0x7E);
    for (int i = 0; i < 4; i++) {
        ram16_set(0x6A, ram16(0x7E2A70 + 2 * i) & 0xFF00);
        ind16_set(0x6A, 8, ram16(0x20));
        ram16_set(0x20, ram16(0x20) + 8);
    }
    ram16_set(0x22, 0);
    g_cpu->a = ram16(0x20); g_cpu->x = 8; g_cpu->y = 8;
    SetFlag(FC, 0); SetFlag(FV, 0);
    SetNZ16(0);
    Ret_RTL();
}

/* C0:2821  Builds the sort list of the four players ($7E2A70: object + $18 low byte), sorts it,
 * numbers the objects (C0:2869). */
static void C0A_Sub2821(void)
{
    for (int i = 0; i < 4; i++)
        ram16_set(0x7E2A70 + 2 * i, (ram16(0x7E8018 + 0x100 * i) & 0xFF) | (0x8000 + 0x100 * i));
    ram16_set(0x7E2A78, 0xFFFF);
    SetM8(0); SetX8(0);
    CallLong(0xC028A7);
    SetM8(0); SetX8(0);
    CallLong(0xC02869);
    SetM8(0);
    Ret_RTL();
}

/* C0:139E  $30 words from C1:DF5C to $7E25C0, then $10 words from C1:DF9C + 2 * (stage & $F0)
 * over its start. */
static void C0A_Sub139E(void)
{
    Cpu *c = g_cpu;
    uint16_t a = 0;
    for (int i = 0; i < 0x30; i++) {
        a = PeekLong16(0xC1DF5C + 2 * i);
        ram16_set(0x7E25C0 + 2 * i, a);
    }
    uint16_t o = (ram16(0x1A) & 0xF0) << 1;
    for (int i = 0; i < 0x10; i++) {
        a = PeekLong16(0xC1DF9C + o + 2 * i);
        ram16_set(0x7E25C0 + 2 * i, a);
    }
    ram16_set(0x40, o + 0x20);
    SetFlag(FC, 0);
    c->a = a; c->x = 0x20; c->y = 0;
    SetNZ16(0);
    Ret_RTL();
}

/* C0:1DCB  A = n: X = Y = 3 n (0 if n = 0), $40 = n. */
static void C0A_Sub1DCB(void)
{
    Cpu *c = g_cpu;
    uint16_t a = c->a;
    c->x = 0; c->y = 0;
    if (!a) { SetNZ16(0); Ret_RTL(); return; }
    ram16_set(0x40, a);
    load_cv();
    uint16_t r = adc16((uint16_t)(a << 1), a, 0);
    store_cv();
    c->a = r; c->x = r; c->y = r;
    SetNZ16(r);
    Ret_RTL();
}

/* C0:9712  Fills $7FE000 with up to $80 free cells of the playfield (scan from cell $204 on),
 * carry set at exit. */
static void C0A_Sub9712(void)
{
    Cpu *c = g_cpu;
    uint16_t x = c->x, y = c->y;
    ram16_set(0x7FE000, 0xFFFF);
    ram16_set(0x40, 0);
    ram16_set(0x42, 0x204);
    for (;;) {
        uint16_t a = ram16(0x42);
        if (a >= 0x800) {
            if (ram16(0x7FE000) == 0xFFFF) {
                c->a = 0xFFFF; SetFlag(FC, 1); SetNZ16(0);
                break;
            }
            a = 0x204;
            ram16_set(0x42, a);
        }
        x = a & 0x7FF;
        uint16_t t = ram16(TileMap + x);
        int fr = t == 0 || !(t == 0x12 || t == 0x13 || t == 0x11 || t == 0x44 || t == 1 || (t & 0xC0));
        if (fr) {
            uint16_t k = ram16(0x40);
            ram16_set(0x7FE000 + k, x);
            y = x;
            x = k;
            ram16_set(0x40, k + 2);
            if ((uint16_t)(k + 2) >= 0x100) {
                c->a = k + 2; SetFlag(FC, 1); SetNZ16((uint16_t)(k + 2 - 0x100));
                break;
            }
        }
        uint16_t n = ram16(0x42) + 2;
        ram16_set(0x42, n);
        if (n >= 0x800) {
            uint16_t w = ram16(0x7FE000 + x);
            if (w & 0x8000) { c->a = w; SetFlag(FC, 1); SetNZ16(w); break; }
        }
    }
    c->x = x; c->y = y;
    Ret_RTL();
}

/* C0:1E1D  The battle-mode object pass: lists (C0:28F6), C1:05F7, OAM clear, player sort
 * (C0:2821), then per object of $7E2620 (not +$04 bit 1): cell graphics, and with the
 * screen fade at full ($30 & $F): direction tracking and C0:3686 unless +$7E has high bits,
 * tile handlers, C0:2945; then the frame reload, wrap, timer and sprite drawing. */
static void C0A_Sub1E1D(void)
{
    Cpu *c = g_cpu;
    SetM8(0); SetX8(0);
    CallLong(0xC028F6); CallLong(0xC105F7); CallLong(0xC020FA); CallLong(0xC02821);
    ram16_set(0x1C, 0);
    ram16_set(0x20, 0);
    for (;;) {
        uint16_t x = ram16(0x1C);
        uint16_t a = ram16(0x7E2620 + x);
        c->x = x;
        if (a == 0xFFFF) { c->a = 0xFFFF; SetFlag(FC, 1); SetNZ16(0); break; }
        ram16_set(0x6A, a);
        c->y = 4;
        c0a_lda(ind16(0x6A, 4)); c0a_bitz(2);
        if (!(ind16(0x6A, 4) & 2)) {
            SetM8(0); SetX8(0);
            CallLong(0xC0A4F7);
            SetM8(0);
            c->a = ram8(0x30) & 0x0F;
            SetFlag(FC, c->a >= 0x0F);
            if ((ram8(0x30) & 0x0F) == 0x0F) {
                c->y = 0x7E; c->a = ind16(0x6A, 0x7E) & 0xFF00;
                if (!(ind16(0x6A, 0x7E) & 0xFF00)) {
                    CallLong(0xC0C54B); CallLong(0xC022E2); CallLong(0xC03686);
                }
                CallLong(0xC04337); CallLong(0xC065F1); CallLong(0xC05741);
                CallLong(0xC0A474); CallLong(0xC08230); CallLong(0xC02945);
            }
            SetM8(0);
            CallLong(0xC0224A); CallLong(0xC0A146); CallLong(0xC0A120); CallLong(0xC09C7B);
        }
        ram16_set(0x1C, ram16(0x1C) + 2);
        ram16_set(0x20, ram16(0x20) + 1);
    }
    uint16_t w = ram16(0x32);
    c0a_lda(w); c0a_bitz(1);
    if (w & 1) {
        uint16_t t = ram16(0x7E5E5A) + 1;
        ram16_set(0x7E5E5A, t);
        c0a_lda(t);
    }
    SetM8(0);
    Ret_RTL();
}


/* C0:167C / 16D3 / 172A  Player 2/3/4 pad filter: with the player alive, not locked
 * (+$04 bit 0, +$52 bit 0) and its pad-state byte (& $1F) = 1, drops the opposite-direction
 * pairs of the pad word at dp (both of bits 8-9, both of bits 10-11) and mirrors it to the
 * object's +$6E. */
static void c0a_padfix(uint32_t obj, uint8_t flagdp, uint8_t paddp)
{
    Cpu *c = g_cpu;
    SetM8(0);
    uint16_t w = ram16(obj);
    c->a = w; SetNZ16(w);
    SetFlag(FZ, !(w & 0x800));
    if (w & 0x800) return;
    w = ram16(obj + 4);
    c->a = w; SetNZ16(w); SetFlag(FZ, !(w & 1));
    if (w & 1) return;
    w = ram16(obj + 0x52);
    c->a = w; SetNZ16(w); SetFlag(FZ, !(w & 1));
    if (w & 1) return;
    uint8_t f = ram8(flagdp) & 0x1F;
    c->a = (w & 0xFF00) | f;
    SetFlag(FC, f >= 1);
    SetNZ8(f - 1);
    if (f != 1) return;
    uint16_t v = ram16(paddp);
    int cc = (v & 0x300) == 0x300;
    if (cc) v &= 0xFCFF;
    cc = (v & 0xC00) == 0xC00;
    if (cc) v &= 0xF3FF;
    ram16_set(0x40, v);
    ram16_set(paddp, v);
    ram16_set(obj + 0x6E, v);
    SetFlag(FC, cc);
    c->a = v; SetNZ16(v);
}
static void C0A_Sub167C(void) { c0a_padfix(0x7E8100, 0xCE, 0xC5); Ret_RTL(); }
static void C0A_Sub16D3(void) { c0a_padfix(0x7E8200, 0xCF, 0xC7); Ret_RTL(); }
static void C0A_Sub172A(void) { c0a_padfix(0x7E8300, 0xD0, 0xC9); Ret_RTL(); }

/* C0:65F1  Runs C0:6616 and C0:6658 unless ($1C6E set: stage 1 or 2; clear: stage != $0B). */
static void C0A_Sub65F1(void)
{
    uint16_t s = ram16(0x1A);
    c0a_lda(PeekLong16(0x001C6E));
    if (PeekLong16(0x001C6E)) {
        c0a_lda(s);
        SetFlag(FC, s >= 2); SetNZ16((uint16_t)(s - 2));
        if (s == 2) { Ret_RTL(); return; }
        SetFlag(FC, s >= 1); SetNZ16((uint16_t)(s - 1));
        if (s == 1) { Ret_RTL(); return; }
    } else {
        c0a_lda(s);
        SetFlag(FC, s >= 0x0B); SetNZ16((uint16_t)(s - 0x0B));
        if (s != 0x0B) { Ret_RTL(); return; }
    }
    CallLong(0xC06616);
    CallLong(0xC06658);
    Ret_RTL();
}

/* C0:36E6  Jumps through the stage table at C0:3707 (4 bytes per stage). */
static void C0A_Sub36E6(void)
{
    uint16_t st = ram16(0x1A);
    SetFlag(FC, (st >> 14) & 1);
    c0a_jml7F(0xC03707, (uint16_t)(st << 2), (uint16_t)(st << 2), g_cpu->y);
}

/* C0:9615  Outside stage 4, with $7FE000 >= 0: finds the first entry of $7E3B48 (skipping
 * $FFFE) and runs C0:963E when it is not the $FFFF end marker. */
static void C0A_Sub9615(void)
{
    Cpu *c = g_cpu;
    uint16_t s = ram16(0x1A);
    c0a_lda(s);
    SetFlag(FC, s >= 4); SetNZ16((uint16_t)(s - 4));
    if (s == 4) { Ret_RTL(); return; }
    uint16_t w = ram16(0x7FE000);
    c0a_lda(w);
    if (w & 0x8000) { Ret_RTL(); return; }
    uint16_t x = 0;
    for (;;) {
        uint16_t a = ram16(0x7E3B48 + x);
        c->x = x;
        c0a_lda(a);
        SetFlag(FC, a >= 0xFFFF); SetNZ16((uint16_t)(a + 1));
        if (a == 0xFFFF) { Ret_RTL(); return; }
        SetFlag(FC, a >= 0xFFFE); SetNZ16((uint16_t)(a + 2));
        if (a != 0xFFFE) break;
        x += 2;
    }
    CallLong(0xC0963E);
    Ret_RTL();
}

/* C0:211A  If $BB is set: DMA channel 3 copies $0400 bytes from $7E7800 to VRAM $6000, then $BB = 0. */
static void C0A_Sub211A(void)
{
    c0a_lda8(ram8(0xBB));
    if (ram8(0xBB)) {
        c0a_lda8(0x08);
        ppu_w(0x4330, 0x01); ppu_w(0x4331, 0x18);
        ppu_w(0x2116, 0x00); ppu_w(0x2117, 0x60);
        ppu_w(0x4332, 0x00); ppu_w(0x4333, 0x78); ppu_w(0x4334, 0x7E);
        ppu_w(0x4335, 0x00); ppu_w(0x4336, 0x04);
        ppu_w(0x420B, 0x08);
        ram8_set(0xBB, 0);
    }
    SetM8(0);
    Ret_RTL();
}

/* C0:0AC8  Battle mode: players 1+2 or players 3+4 all dead (bit 11)? then the match ends ($B9 bit 14, $BE = $100). */
static void C0A_Sub0AC8(void)
{
    uint16_t d01 = ram16(0x7E8000) & 0x800 & ram16(0x7E8100);
    ram16_set(0x40, ram16(0x7E8000) & 0x0800);
    if (!d01) {
        ram16_set(0x40, ram16(0x7E8200) & 0x0800);
        if (!(ram16(0x7E8300) & 0x0800 & ram16(0x40))) { c0a_lda(0); Ret_RTL(); return; }
    }
    ram16_set(0xB9, ram16(0xB9) | 0x4000);
    ram16_set(0x7E5E20, 0x8000);
    ram16_set(0xBE, 0x0100);
    c0a_lda(0x0100);
    Ret_RTL();
}

/* C0:0A38  Per-frame end-of-match logic (time-up timer C0:0A27, players left alive, pad abort). */
static void c0a_0A38_end(uint16_t m, uint16_t be)
{
    Cpu *c = g_cpu;
    ram16_set(0xB9, m | 0x4000);
    ram16_set(0x7E5E20, 0x8000);
    ram16_set(0xBE, be);
    c->a = be;
    SetFlag(FN, 0);
    SetFlag(FZ, 0);
}
static void C0A_Sub0A38(void)
{
    Cpu *c = g_cpu;
    uint16_t m = ram16(0xB9);
    c->a = m;
    if (m & 0x4000) {
        uint16_t v = ram16(0xBE) - 1;
        ram16_set(0xBE, v);
        SetNZ16(v);
        Ret_RTL();
        return;
    }
    SetFlag(FZ, !(m & 0x1000));
    if (m & 0x1000) {
        uint16_t j = ram16(0xC3);
        c->a = j;
        SetNZ16(j);
        int end = j != 0;
        if (!end) {
            uint16_t t = ram16(0x7E5C6C) - 1;
            ram16_set(0x7E5C6C, t);
            c->a = t;
            SetNZ16(t);
            end = t == 0;
        }
        if (end) {
            c0a_0A38_end(m, 0x0010);
            Ret_RTL();
            return;
        }
    }
    CallLong(0xC00A27);
    m = ram16(0xB9);
    c->a = m;
    SetFlag(FZ, !(m & 0x2000));
    if (m & 0x2000) { CallLong(0xC00AC8); Ret_RTL(); return; }
    uint16_t n = 0;
    for (int i = 0; i < 4; i++) if (ram16(0x7E8000 + 0x100 * i) & 0x800) n++;
    ram16_set(0x40, n);
    c->x = 0x400;
    c->y = 0;
    c->a = n;
    SetFlag(FC, n >= 3);
    SetFlag(FZ, n == 3);
    SetFlag(FN, ((uint16_t)(n - 3)) & 0x8000);
    if (n >= 3) c0a_0A38_end(m, 0x0100);
    Ret_RTL();
}

/* C0:1514 / C0:150B  DMA channel 7 ($2116 = $6A/$6B, source $6D-$6F, $40/$41 bytes) to VRAM;
 * C0:150B first blanks the screen ($2100 = $80). */
static void c0a_1514_core(void)
{
    ppu_w(0x2116, ram8(0x6A)); ppu_w(0x2117, ram8(0x6B));
    ppu_w(0x4370, 0x01); ppu_w(0x4371, 0x18);
    ppu_w(0x4372, ram8(0x6D)); ppu_w(0x4373, ram8(0x6E)); ppu_w(0x4374, ram8(0x6F));
    ppu_w(0x4375, ram8(0x40)); ppu_w(0x4376, ram8(0x41));
    ppu_w(0x420B, 0x80);
    /* lda #$80 / sta $420B / rep #$20: A low byte $80 (B kept), N set */
    g_cpu->a = (g_cpu->a & 0xFF00) | 0x80;
    SetNZ8(0x80);
    SetM8(0);
}
static void C0A_Sub1514(void) { c0a_1514_core(); Ret_RTL(); }
static void C0A_Sub150B(void) { SetM8(1); ppu_w(0x2100, 0x80); c0a_1514_core(); Ret_RTL(); }

/* C0:207C  Uploads $4000 bytes from $7F6000 to VRAM $6000 (via C0:150B). */
static void C0A_Sub207C(void)
{
    ram8_set(0x6A, 0x00); ram8_set(0x6B, 0x60);
    ram8_set(0x6D, 0x00); ram8_set(0x6E, 0x60); ram8_set(0x6F, 0x7F);
    ram8_set(0x40, 0x00); ram8_set(0x41, 0x40);
    SetM8(1); ppu_w(0x2100, 0x80); c0a_1514_core();
    Ret_RTL();
}

/* C0:2401  Object [$6A] from the 14-byte record at [$70] (the object slot index in $1C). */
static void C0A_Sub2401(void)
{
    Cpu *c = g_cpu;
    ind16_set(0x6A, 0x0A, ram16(0x1C));
    ind16_set(0x6A, 0x00, ind16(0x70, 0));
    ind16_set(0x6A, 0x04, ind16(0x70, 2));
    ind16_set(0x6A, 0x10, ind16(0x70, 4));
    ind16_set(0x6A, 0x18, ind16(0x70, 6));
    ind16_set(0x6A, 0x7E, ind16(0x70, 8));
    uint16_t v = ind16(0x70, 0x0A);
    ind16_set(0x6A, 0x06, v);
    ind16_set(0x6A, 0x2A, v);
    ind16_set(0x6A, 0x50, ind16(0x70, 0x0C));
    ind16_set(0x6A, 0x0C, 0);
    ind16_set(0x6A, 0x0E, 0);
    ind16_set(0x6A, 0x52, 0);
    c->a = 0; c->y = 0x52;
    SetNZ16(0x52);
    Ret_RTL();
}

/* C0:2196  Initialises object [$6A] from the record at [$70]: C0:2401, +$6C/+$6E = 0, C0:21B0, C0:21DC. */
static void c0a_2196_core(void)
{
    SetM8(0);
    CallLong(0xC02401);
    ind16_set(0x6A, 0x6C, 0);
    ind16_set(0x6A, 0x6E, 0);
    g_cpu->a = 0; g_cpu->y = 0x6E;
    CallLong(0xC021B0);
    CallLong(0xC021DC);
}
static void C0A_Sub2196(void) { c0a_2196_core(); Ret_RTL(); }

/* C0:2153  Takes the next object slot ($7E8000 + $100 * $B5++) and the record at C2:00E9 + 2 * $1C
 * into [$70], then initialises it (C0:2196). */
static void C0A_Sub2153(void)
{
    Cpu *c = g_cpu;
    ram8_set(0x6A, 0); ram8_set(0x6B, 0x80); ram8_set(0x6C, 0x7E);
    load_cv();
    ram16_set(0x6A, adc16((uint16_t)(ram16(0xB5) << 8), 0x8000, 0));
    store_cv();
    ram16_set(0xB5, ram16(0xB5) + 1);
    uint16_t y = ram16(0x1C) << 1;
    ram8_set(0x7F, 0xE9); ram8_set(0x80, 0x00); ram8_set(0x81, 0xC2);
    ram8_set(0x70, PeekLong8(0xC200E9 + y));
    ram8_set(0x71, PeekLong8(0xC200E9 + y + 1));
    ram8_set(0x72, 0xC2);
    c->y = y + 2;
    c0a_2196_core();
    Ret_RTL();
}


/* --- moving objects stepping through cells (C0:5A73 and its callees); fields of the object [$6A]:
 * +$04 bit 2 moving, bit 3 started, +$5E direction (2 up, 4 down, 8 left, $10 right),
 * +$C6 phase, +$C7 step counter, +$C8 pointer (word) to the partner object in the same bank,
 * +$CC/+$CD position bytes. */

/* C0:5F45  $40 = the pad bits (direction pairs reduced) of the controller of the object
 * [$6A] (index = bits 8-11 of its address); objects with +$04 bit 0 use C0:5F25. */
static void c0a_5F45_core(void)
{
    Cpu *c = g_cpu;
    c->y = 4;
    uint16_t f = ind16(0x6A, 4);
    c0a_lda(f); c0a_bitz(1);
    if (f & 1) {
        SetM8(0);
        c0a_call(0xC05F25);
        ram16_set(0x40, c->a);
        return;
    }
    uint16_t idx = ((ram16(0x6A) & 0x0F00) >> 8) << 1;
    c->x = idx;
    uint16_t v = ram16(0xC3 + idx);
    ram16_set(0x40, v);
    uint16_t a = v & 0x300;
    c0a_lda(a); c0a_cmp(a, 0x300);
    if (a == 0x300) { v &= 0xFCFF; ram16_set(0x40, v); c0a_lda(v); }
    a = v & 0xC00;
    c0a_lda(a); c0a_cmp(a, 0xC00);
    if (a == 0xC00) { v &= 0xF3FF; ram16_set(0x40, v); c0a_lda(v); }
    a = v & 0x300;
    c0a_lda(a);
    if (!a) { a = v & 0xC00; c0a_lda(a); }
    ram16_set(0x40, a);
}
C0A_WRAP(C0A_Sub5F45, c0a_5F45_core)

/* C0:5B23  Counts +$C7; at $12 or $16 picks a new direction from C5:EA17 / C5:EA29. */
static void c0a_5B23_core(void)
{
    Cpu *c = g_cpu;
    c->y = 0xC7;
    uint16_t n = (ind8(0x6A, 0xC7) + 1) & 0xFF;
    ind8_set(0x6A, 0xC7, n);
    c->a = n;
    c0a_cmp(n, 0x12);
    uint32_t tbl;
    if (n == 0x12) tbl = 0xC5EA17;
    else {
        c0a_cmp(n, 0x16);
        if (n != 0x16) return;
        tbl = 0xC5EA29;
    }
    c->y = 0x5E;
    uint16_t d = ind16(0x6A, 0x5E);
    c->x = d;
    ind16_set(0x6A, 0x6A, PeekLong16(tbl + d));
    uint16_t e = (ind16(0x6A, 0x0E) | 0x3000) & 0x3FFF;
    ind16_set(0x6A, 0x0E, e);
    ind16_set(0x6A, 0x0C, 0);
    ind16_set(0x6A, 0x6E, 0);
    c->a = 0; c->y = 0x6E;
    SetNZ16(0x6E);
}
C0A_WRAP(C0A_Sub5B23, c0a_5B23_core)

/* C0:5ED8 / 5E8B  Sets x velocity (+$14: 1 or 0, +$16: $3000/$9000/$D000) on both objects from $40. */
static void c0a_vel2(uint16_t w14, uint16_t w16)
{
    ind16_set(0x6A, 0x14, w14); ind16_set(0x73, 0x14, w14);
    ind16_set(0x6A, 0x16, w16); ind16_set(0x73, 0x16, w16);
    g_cpu->y = 0x16;
    c0a_lda(w16);
}
static void c0a_5ED8_core(void)
{
    uint16_t v = ram16(0x40) & 0x300;
    c0a_lda(v);
    if (!v) { c0a_vel2(1, 0x3000); return; }
    v = ram16(0x40);
    c0a_lda(v); c0a_bitz(0x100);
    if (v & 0x100) c0a_vel2(1, 0x9000);
    else c0a_vel2(0, 0xD000);
}
static void c0a_5E8B_core(void)
{
    uint16_t v = ram16(0x40) & 0x300;
    c0a_lda(v);
    if (!v) { c0a_vel2(1, 0x3000); return; }
    v = ram16(0x40);
    c0a_lda(v); c0a_bitz(0x100);
    if (!(v & 0x100)) c0a_vel2(1, 0x9000);
    else c0a_vel2(0, 0xD000);
}
/* C0:5E4A / 5E09  Every other frame nudges +$CC and the partner's +$18 by one. */
static void c0a_nudge(int up_when_bit, uint16_t bit)
{
    Cpu *c = g_cpu;
    uint16_t n = ram16(0x32);
    c0a_lda(n); c0a_bitz(1);
    if (n & 1) return;
    uint16_t v = ram16(0x40) & 0x0C00;
    c0a_lda(v);
    if (!v) return;
    v = ram16(0x40);
    c0a_lda(v); c0a_bitz(bit);
    int inc = ((v & bit) != 0) == up_when_bit;
    c->y = 0xCC;
    uint8_t b = ind8(0x6A, 0xCC);
    c->a = (v & 0xFF00) | b;
    b = inc ? b + 1 : b - 1;
    c->a = (c->a & 0xFF00) | b; SetNZ8(b);
    ind8_set(0x6A, 0xCC, b);
    c->y = 0x18;
    uint16_t p = ind16(0x73, 0x18);
    p = inc ? p + 1 : p - 1;
    ind16_set(0x73, 0x18, p);
    c0a_lda(p);
}

/* C0:5DA7  Phase +$C6: without bit 3 C0:5C7F finds the direction; with it the pad bits
 * ($40) steer the object along its direction +$5E. */
static void c0a_5DA7_core(void)
{
    Cpu *c = g_cpu;
    c->y = 0xC6;
    uint8_t ph = ind8(0x6A, 0xC6);
    c->a = (c->a & 0xFF00) | ph;
    c0a_bitz(8);
    if (!(ph & 8)) {
        SetM8(0);
        c0a_call(0xC05C7F);
        return;
    }
    c0a_5F45_core();
    c->y = 0xC8;
    uint16_t w = ind16(0x6A, 0xC8);
    ram16_set(0x73, w);
    ram8_set(0x75, ram8(0x6C));
    c->a = (w & 0xFF00) | ram8(0x6C);
    c->y = 0x5E;
    uint16_t a = ind16(0x6A, 0x5E);
    c0a_lda(a);
    c0a_cmp(a, 2);
    if (a != 2) {
        c0a_cmp(a, 4);
        if (a != 4) {
            c0a_cmp(a, 8);
        }
    }
    c->y = 0xC2;
    ind16_set(0x6A, 0xC2, a);
    if (a == 2) c0a_5ED8_core();
    else if (a == 4) c0a_5E8B_core();
    else if (a == 8) c0a_nudge(1, 0x400);
    else c0a_nudge(0, 0x800);
}
C0A_WRAP(C0A_Sub5DA7, c0a_5DA7_core)

/* C0:5C07 / 5BD6 / 5C39  Carry set when the object reached its target position (+$18 low byte >= +$CC)
 * in direction +$5E; sets $7E5D02 when it stands on tile $43. */
static void c0a_5C07_core(void)
{
    Cpu *c = g_cpu;
    c->y = 0xCC;
    uint16_t t = ind16(0x6A, 0xCC) & 0xFF;
    ram16_set(0x40, t);
    c->y = 0x18;
    uint16_t a = ind16(0x6A, 0x18) & 0xFF;
    c0a_lda(a);
    c0a_cmp(a, t);
    if (a < t) { fc = 0; return; }
    c->y = 0xB4;
    uint16_t b = ind8(0x6A, 0xB4);
    c0a_lda(b);
    c0a_cmp(b, 0x43);
    if (b == 0x43) { ram16_set(0x7E5D02, 1); c0a_lda(1); }
    fc = 1;
}
static void c0a_5BD6_core(void)
{
    Cpu *c = g_cpu;
    uint16_t m = ram16(0xB9);
    c0a_lda(m);
    if (m & 0x8000) {
        c->y = 0xCD;
        uint16_t v = ind8(0x6A, 0xCD) & 0xF0;
        c0a_lda(v); c0a_cmp(v, 0xB8);
        if (v >= 0xB8) {
            c->y = 0xCC;
            uint8_t cc = ind8(0x6A, 0xCC);
            c->a = cc; SetNZ8(cc);
            uint16_t u = cc & 0x80;
            c0a_lda(u);
            if (!u) {
                c->y = 0x18;
                uint16_t w = ind16(0x6A, 0x18) & 0x80;
                c0a_lda(w);
                if (w) { fc = 0; return; }
            }
        }
    }
    c0a_5C07_core();
}
static void c0a_5C39_core(void)
{
    Cpu *c = g_cpu;
    uint16_t m = ram16(0xB9);
    c0a_lda(m);
    if (m & 0x8000) {
        c->y = 0xCD;
        uint16_t v = ind8(0x6A, 0xCD) & 0xF0;
        c0a_lda(v); c0a_cmp(v, 0x40);
        if (v < 0x40) {
            c->y = 0x18;
            uint16_t w = ind16(0x6A, 0x18) & 0x80;
            c0a_lda(w);
            if (w) {
                c->y = 0xCC;
                uint8_t cc = ind8(0x6A, 0xCC);
                c->a = cc; SetNZ8(cc);
                uint16_t u = cc & 0x80;
                c0a_lda(u);
                if (!u) { fc = 0; return; }
            }
        }
    }
    c0a_5C07_core();
}
static void c0a_5BAE_core(void)
{
    uint16_t d = ind16(0x6A, 0x5E);
    if (d == 2 || d == 4) c0a_5C07_core();
    else if (d == 8) c0a_5BD6_core();
    else c0a_5C39_core();
}
C0A_WRAP(C0A_Sub5BAE, c0a_5BAE_core)

/* C0:5B89  The partner object [$73] (+$C8) back to its start: +$00 = 0, +$10 = $1FF, +$18 = $F0. */
static void c0a_5B89_core(void)
{
    ram16_set(0x73, ind16(0x6A, 0xC8));
    ram8_set(0x75, ram8(0x6C));
    ind16_set(0x73, 0, 0);
    ind16_set(0x73, 0x10, 0x01FF);
    ind16_set(0x73, 0x18, 0x00F0);
    g_cpu->a = 0xF0; g_cpu->y = 0x18;
    SetNZ16(0xF0);
}
static void C0A_Sub5B89(void) { c0a_5B89_core(); Ret_RTL(); }

/* C0:5A73  Per-frame step of an object that moves cell by cell. */
static void c0a_5A73_core(void)
{
    Cpu *c = g_cpu;
    uint16_t w = ind16(0x6A, 0);
    c0a_lda(w); c0a_bitz(0x800);
    if (w & 0x800) return;
    c->y = 4;
    uint16_t f = ind16(0x6A, 4);
    c0a_lda(f); c0a_bitz(4);
    if (!(f & 4)) {
        c->y = 0xC7;
        ind8_set(0x6A, 0xC7, 0);
        c->a = f & 0xFF00;
        SetNZ8(0);
        SetM8(0);
        return;
    }
    c0a_5B23_core();
    c0a_5DA7_core();
    c->y = 4;
    f = ind16(0x6A, 4);
    c0a_lda(f); c0a_bitz(8);
    if (!(f & 8)) {
        c->y = 0x1C;
        w = ind16(0x6A, 0x1C);
        c0a_lda(w);
        if (w) return;
        c->y = 4;
        f = ind16(0x6A, 4) | 8;
        c0a_lda(f);
        ind16_set(0x6A, 4, f);
    }
    c0a_5BAE_core();
    if (!fc) return;
    c0a_5B89_core();
    c->a = 0; c->y = 0xC6;
    ind8_set(0x6A, 0xC6, 0);
    SetNZ8(0);
    c->y = 4;
    f = ind16(0x6A, 4) & 0xFFF3;
    ind16_set(0x6A, 4, f);
    c0a_lda(f);
    ind16_set(0x6A, 0x18, ind16(0x6A, 0xCC) & 0xFF);
    ind16_set(0x6A, 0x6A, ind16(0x6A, 0x5E));
    ind16_set(0x6A, 0x50, ind16(0x6A, 0x56));
    f = ind16(0x6A, 0x52) & 0xC000;
    ind16_set(0x6A, 0x52, f);
    uint16_t e = (ind16(0x6A, 0x0E) | 0x3000) & 0x3FFF;
    ind16_set(0x6A, 0x0E, e);
    c->y = 0x0E;
    c0a_lda(e);
    SetM8(0);
    c0a_call(0xC08D3A);
    c0a_call(0xC08D52);
    c0a_call(0xC0BEA6);
    uint16_t v = ram16(0x7E5D02);
    c0a_lda(v);
    if (v) c0a_call(0xC0838C);
}
C0A_WRAP(C0A_Sub5A73, c0a_5A73_core)


/* C0:2460  The stage's object script: $B5 = 0 and $B2-$B4 = the pointer at C2:001E (battle
 * mode: C2:0000) + 2 * stage. */
static void C0A_Sub2460(void)
{
    Cpu *c = g_cpu;
    ram16_set(0xB5, 0);
    uint16_t sg = ram16(0x1A);
    uint16_t y = (uint16_t)(sg << 1);
    uint16_t m = ram16(0xB9);
    uint32_t base = (m & 0x8000) ? 0xC20000 : 0xC2001E;
    SetFlag(FC, sg >> 15);
    ram8_set(0x7F, base & 0xFF); ram8_set(0x80, 0x00); ram8_set(0x81, 0xC2);
    ram8_set(0xB2, PeekLong8(base + y));
    ram8_set(0xB3, PeekLong8(base + y + 1));
    ram8_set(0xB4, 0xC2);
    c->y = (uint16_t)(y + 2);
    c->a = (m & 0xFF00) | 0xC2;
    SetNZ8(0xC2);
    SetM8(0);
    Ret_RTL();
}

/* C0:1D91  Runs the stage script ($B2 pointer): every byte below $80 is an object slot
 * ($1C) created by C0:2153; the first byte with bit 7 gives $1E (its low 7 bits) and $20 (the next byte). */
static void C0A_Sub1D91(void)
{
    Cpu *c = g_cpu;
    uint8_t b;
    CallLong(0xC02460);
    for (;;) {
        b = PeekLong8((uint32_t)ram8(0xB4) << 16 | ram16(0xB2));
        c->a = b; SetNZ8(b);
        if (b & 0x80) break;
        SetM8(0);
        ram16_set(0x1C, b);
        CallLong(0xC02153);
        load_cv();
        uint16_t v = adc16(ram16(0xB2), 1, 0);
        store_cv();
        ram16_set(0xB2, v);
        c->a = v; SetNZ16(v);
    }
    c->a = b & 0x7F;
    ram16_set(0x1E, b & 0x7F);
    c->y++;
    SetNZ16(c->y);
    uint8_t d = PeekLong8(((uint32_t)ram8(0xB4) << 16 | ram16(0xB2)) + c->y);
    c->a = d; SetNZ8(d);
    ram16_set(0x20, d);
    SetM8(0);
    Ret_RTL();
}

/* C0:0BD6  The fade-out: three NMI waits ($0BDD, $0BFC, $0C22: each a loop that waits for
 * NmiCount to change, X times), the middle one repeated for brightness $0F down to 0.
 * Continuation hooks sit at the exits of the wait loops (C0:0BE5, 0C04, 0C2A); the
 * waits themselves run in the interpreter. No state outside the registers, WRAM and
 * the stack. */
static void c0a_wait_prep(uint32_t loop)
{
    Cpu *c = g_cpu;
    SetM8(0); SetX8(0);
    Push8(c->x >> 8); Push8(c->x & 0xFF);
    Push8(c->a >> 8); Push8(c->a & 0xFF);
    c->x = 1;
    SetNZ16(1);
    JumpLong(loop);
}
static void c0a_wait_pull(void)
{
    Cpu *c = g_cpu;
    uint16_t lo = Pull8();
    c->a = lo | Pull8() << 8;
    SetNZ16(c->a);
    lo = Pull8();
    c->x = lo | Pull8() << 8;
    SetNZ16(c->x);
    SetM8(0); SetX8(0);
}
static void C0A_Sub0BD6(void)
{
    Cpu *c = g_cpu;
    switch (g_entry_pc) {
    default:
        c0a_wait_prep(0xC00BDD);
        return;
    case 0xC00BE5:
        c->x--; SetNZ16(c->x);
        if (c->x) { JumpLong(0xC00BDD); return; }
        c0a_wait_pull();
        CallLong(0xC00B05);
        SetM8(0); SetX8(0);
        ram16_set(0x30, 0x000F);
        c0a_lda(0x000F);
        c0a_wait_prep(0xC00BFC);
        return;
    case 0xC00C04: {
        c->x--; SetNZ16(c->x);
        if (c->x) { JumpLong(0xC00BFC); return; }
        c0a_wait_pull();
        SetM8(1);
        uint8_t v = ram8(0x30) - 1;
        ram8_set(0x30, v);
        SetNZ8(v);
        c->a = (c->a & 0xFF00) | v;
        SetFlag(FC, 1); SetNZ8(v);
        if (v) { c0a_wait_prep(0xC00BFC); return; }
        c->a = (c->a & 0xFF00) | 0x80;
        SetNZ8(0x80);
        ram8_set(0x30, 0x80);
        c0a_wait_prep(0xC00C22);
        return;
    }
    case 0xC00C2A:
        c->x--; SetNZ16(c->x);
        if (c->x) { JumpLong(0xC00C22); return; }
        c0a_wait_pull();
        CallLong(0xC00940);
        Ret_RTL();
        return;
    }
}

/* C0:0BDD, 0BFC, 0C22  "lda NmiCount" at the top of the frame-wait loops of FadeOut; only the
   bare "cmp NmiCount / beq" loop that follows stays interpreted. */
static void C0A_FadeWaitTop(void)
{
    uint32_t pc = g_entry_pc;
    c0a_lda(ram16(0x36));
    JumpLong(pc + 3);
}

/* C3:A5CE  The sound-chip upload: blocks "count, destination, bytes" read through the
 * 24-bit pointer $0B-$0D (a zero count ends it) and sent byte by byte through ports
 * $2140/$2141 with the handshake on $2140. When the port does not echo at once (the
 * sound CPU model is timed) the interpreter runs the wait and the continuation
 * hooks at C3:A602 / A624 take over. */
static uint8_t c3_getbyte(void)
{
    Cpu *c = g_cpu;
    uint32_t p = ram8(0x0B) | ram8(0x0C) << 8 | (uint32_t)ram8(0x0D) << 16;
    uint8_t b = PeekLong8(p);
    uint8_t v;
    c->a = (c->a & 0xFF00) | b;
    v = ram8(0x0B) + 1; ram8_set(0x0B, v); SetNZ8(v);
    if (v) return b;
    v = ram8(0x0C) + 1; ram8_set(0x0C, v); SetNZ8(v);
    if (v) return b;
    ram8_set(0x0D, ram8(0x0D) + 1);
    SetNZ8(b);
    return b;
}
static void C0A_SubC3A5CE(void)
{
    Cpu *c = g_cpu;
    uint8_t b, v, a8;
    uint32_t p;
    switch (g_entry_pc) {
    default:
    top:
        SetM8(1); SetX8(1);
        b = c3_getbyte(); ram8_set(0x09, b);
        b = c3_getbyte(); ram8_set(0x0A, b);
        v = b | ram8(0x09);
        c->a = (c->a & 0xFF00) | v; SetNZ8(v);
        if (!v) { Ret_RTL(); return; }
        c->a = (c->a & 0xFF00) | 0xFF; SetNZ8(0xFF);
        WriteLong8(0x002141, 0xFF);
        b = c3_getbyte(); WriteLong8(0x002142, b);
        b = c3_getbyte(); WriteLong8(0x002143, b);
        a8 = ram8(0x08);
        c->a = (c->a & 0xFF00) | a8; SetNZ8(a8);
        WriteLong8(0x002140, a8);
        v = ReadLong8(0x002140);
        if (v != a8) { JumpLong(0xC3A5FC); return; }
        SetFlag(FC, 1); SetNZ8(0);
        /* fall through */
    case 0xC3A602:
        c->x = ram8(0x09); SetNZ8(c->x);
        if (c->x) { v = ram8(0x0A) + 1; ram8_set(0x0A, v); SetNZ8(v); }
        a8 = ram8(0x0D);
        c->a = (c->a & 0xFF00) | a8; SetNZ8(a8);
        c->db = a8; SetNZ8(a8);
        ram8_set(0x08, 0);
        c->y = ram8(0x0B); SetNZ8(c->y);
        ram8_set(0x0B, 0);
    next_byte:
        p = ((uint32_t)ram8(0x0D) << 16 | ram8(0x0C) << 8 | ram8(0x0B)) + c->y;
        b = PeekLong8(p);
        c->a = (c->a & 0xFF00) | b; SetNZ8(b);
        WriteLong8(0x002141, b);
        a8 = ram8(0x08);
        c->a = (c->a & 0xFF00) | a8; SetNZ8(a8);
        WriteLong8(0x002140, a8);
        v = ReadLong8(0x002140);
        if (v != a8) { JumpLong(0xC3A61E); return; }
        SetFlag(FC, 1); SetNZ8(0);
        /* fall through */
    case 0xC3A624:
        c->y = (c->y + 1) & 0xFF; SetNZ8(c->y);
        if (!c->y) goto carry_up;
    after_byte:
        v = ram8(0x08) + 1; ram8_set(0x08, v); SetNZ8(v);
        c->x = (c->x - 1) & 0xFF; SetNZ8(c->x);
        if (c->x) goto next_byte;
        v = ram8(0x0A) - 1; ram8_set(0x0A, v); SetNZ8(v);
        if (v) goto next_byte;
        v = ram8(0x08) + 1; ram8_set(0x08, v); SetNZ8(v);
        if (!v) { v = ram8(0x08) + 1; ram8_set(0x08, v); SetNZ8(v); }
        ram8_set(0x0B, c->y);
        goto top;
    carry_up:
        v = ram8(0x0C) + 1; ram8_set(0x0C, v); SetNZ8(v);
        if (!v) {
            v = ram8(0x0D) + 1; ram8_set(0x0D, v);
            c->a = (c->a & 0xFF00) | v; SetNZ8(v);
            c->db = v; SetNZ8(v);
        }
        goto after_byte;
    }
}

/* ---- Round 4 (2026-12-07): entry points that were still interpreted ---- */

/* Instruction-exact helpers working on the CPU flags directly (no fc/fv). */
#define OBJ(off) ind16(0x6A, (off))
#define OBJ_SET(off, v) ind16_set(0x6A, (off), (v))
static void c0a_ldy(uint16_t v) { g_cpu->y = v; SetNZ16(v); }
static void c0a_ldx(uint16_t v) { g_cpu->x = v; SetNZ16(v); }
static uint16_t c0a_add(uint16_t a, uint16_t b)   /* clc ; adc */
{
    uint32_t r = (uint32_t)a + b;
    SetFlag(FC, r > 0xFFFF);
    SetFlag(FV, (~(a ^ b) & (a ^ r) & 0x8000) != 0);
    SetNZ16((uint16_t)r);
    return (uint16_t)r;
}
static void c0a_cmpf(uint16_t a, uint16_t b) { SetFlag(FC, a >= b); SetNZ16((uint16_t)(a - b)); }

/* C0:FD80  jml [$7F]: the script handler picked by the dispatch. */
static void C0A_ScriptJump(void)
{
    JumpLong(ram8(0x7F) | ram8(0x80) << 8 | (uint32_t)ram8(0x81) << 16);
}

/* C0:2526  Script op: skip the word ($73 += 2). */
static void C0A_Sub2526(void)
{
    uint16_t v = c0a_add(ram16(0x73), 2);
    c0a_lda(v);
    ram16_set(0x73, v);
    JumpLong(0xC024B2);
}

/* C0:24FB  Script op: copy bytes +2, +3 of the step and $75 into the object's +$79..$7B. */
static void C0A_Sub24FB(void)
{
    Cpu *c = g_cpu;
    SetM8(1);
    c->y = 2;  c0a_lda8(ind8(0x73, 2));
    c->y = 0x79; ind8_set(0x6A, 0x79, c->a & 0xFF);
    c->y = 3;  c0a_lda8(ind8(0x73, 3));
    c->y = 0x7A; ind8_set(0x6A, 0x7A, c->a & 0xFF);
    c0a_lda8(ram8(0x75));
    c->y = 0x7B; ind8_set(0x6A, 0x7B, c->a & 0xFF);
    SetM8(0);
    uint16_t v = c0a_add(ram16(0x73), 4);
    c->a = v;
    ram16_set(0x73, v);
    JumpLong(0xC024B2);
}

/* C0:2532  Script op: the object's +$0C = step & $0FFF, then step pointer (+2) saved
 * to the object's +$70..$72. */
static void C0A_Sub2532(void)
{
    Cpu *c = g_cpu;
    c0a_lda(ind16(0x73, 0) & 0x0FFF);
    c->y = 0x0C;
    ind16_set(0x6A, 0x0C, c->a);
    uint16_t v = c0a_add(ram16(0x73), 2);
    c->a = v;
    ram16_set(0x73, v);
    c->y = 0x70;
    SetM8(1);
    c0a_lda8(ram8(0x73)); ind8_set(0x6A, 0x70, ram8(0x73));
    c->y = 0x71;
    c0a_lda8(ram8(0x74)); ind8_set(0x6A, 0x71, ram8(0x74));
    c->y = 0x72;
    c0a_lda8(ram8(0x75)); ind8_set(0x6A, 0x72, ram8(0x75));
    SetM8(0);
    Ret_RTL();
}

/* C0:F708  Builds the cell maps from the decoded run list ($7FE000) through the tile
 * ($7C) and graphics ($79) pointers: TileMap gets one byte per cell, TileGfxMap two
 * (in four 32x32 blocks, two halves each, with separate write cursors $42 and $44). */
static void C0A_SubF708(void)
{
    Cpu *c = g_cpu;
    uint32_t p79 = dp_ptr(0x79), p7c = dp_ptr(0x7C);
    uint16_t d40 = 0, d42 = 0, d44 = 0x0800;
    uint16_t x = 0, y = 0, a = 0;
    for (int blk = 0; blk < 2; blk++) {
        for (int row = 0; row < 32; row++) {
            for (int half = 0; half < 2; half++) {
                uint16_t *cur = half ? &d44 : &d42;
                for (int i = 0; i < 32; i++) {
                    uint16_t w = ram16(0x7FE000 + d40) & 0x03FF;
                    ram8_set(TileMap + d40, PeekLong8(p7c + w));
                    y = (uint16_t)(w << 1);
                    a = PeekLong16(p79 + y);
                    x = *cur;
                    ram16_set(TileGfxMap + x, a);
                    *cur += 2;
                    d40 += 2;
                }
            }
        }
        if (blk == 0) { d42 = 0x1000; d44 = 0x1800; }
    }
    ram16_set(0x40, d40); ram16_set(0x42, d42); ram16_set(0x44, d44);
    ram16_set(0x46, 0); ram16_set(0x4E, 0);
    c->a = a; c->x = x; c->y = y;
    SetFlag(FC, 0);
    SetNZ16(0);
    Ret_RTL();
}

/* C0:D504  Sets $97-$99 (a pointer into the table at C5:D5B6) from the object's slot. */
static void C0A_SubD504(void)
{
    Cpu *c = g_cpu;
    c0a_lda(ram16(0x6A) & 0x0F00);
    SetM8(1);
    c->a = (uint16_t)(c->a << 8 | c->a >> 8);
    SetNZ8(c->a & 0xFF);
    SetM8(0);
    CallLong(0xC01DCB);
    SetM8(1);
    uint32_t t = 0xC5D5B6 + c->x;
    c0a_lda8(PeekLong8(t));     ram8_set(0x97, c->a & 0xFF); c->x++;
    c0a_lda8(PeekLong8(t + 1)); ram8_set(0x98, c->a & 0xFF); c->x++;
    c0a_lda8(PeekLong8(t + 2)); ram8_set(0x99, c->a & 0xFF);
    SetM8(0);
    Ret_RTL();
}

/* C0:CD2C  The object's +$DA = cell step for the held direction (bits of +$6E). */
static void C0A_SubCD2C(void)
{
    Cpu *c = g_cpu;
    c0a_ldy(0x6E);
    uint16_t a = OBJ(0x6E);
    c0a_lda(a);
    uint16_t x = 0xFFFE;
    c0a_ldx(x);
    c0a_bitz(0x200);
    if (!(a & 0x200)) {
        x = 2; c0a_ldx(x); c0a_bitz(0x100);
        if (!(a & 0x100)) {
            x = 0xFF80; c0a_ldx(x); c0a_bitz(0x800);
            if (!(a & 0x800)) { x = 0x80; c0a_ldx(x); }
        }
    }
    c0a_lda(x);
    c0a_ldy(0xDA);
    OBJ_SET(0xDA, x);
    (void)c;
    Ret_RTL();
}

/* C0:CDF1  Carry set when ... clears the move bits and flags the script slot when the
 * target cell holds a wall/blast (see NearCellCentre). */
static void C0A_SubCDF1(void)
{
    Cpu *c = g_cpu;
    CallLong(0xC0CD2C);
    c0a_ldy(0xDA);
    uint16_t a = OBJ(0xDA);
    c0a_lda(a);
    c0a_ldy(0xA8);
    a = c0a_add(a, OBJ(0xA8));
    c0a_lda(a);
    c->x = a; SetNZ16(a);
    a = PeekLong16(TileMap + c->x);
    c0a_lda(a);
    c0a_cmpf(a, 1);
    if (a != 1) {
        c0a_cmpf(a, 0x43);
        if (a != 0x43) {
            a = PeekLong16(BlastMap + c->x);
            c0a_lda(a);
            if (!a) { SetFlag(FC, 0); Ret_RTL(); return; }
        }
    }
    c0a_lda(4);
    ram16_set(0x52, 4);
    CallLong(0xC19BFB);
    if (!GetFlag(FC)) { Ret_RTL(); return; }
    c0a_ldy(0x6E);
    a = OBJ(0x6E) & 0xF0FF;
    c0a_lda(a);
    OBJ_SET(0x6E, a);
    c0a_ldy(2);
    ind16_set(0x94, 2, a);
    Ret_RTL();
}

/* C0:CD53  Steps the object along the path list at [$97] (4-byte entries: bits for +$6E,
 * a repeat count), turning toward each cell centre. */
static void C0A_SubCD53(void)
{
    Cpu *c = g_cpu;
    CallLong(0xC0D504);
    c0a_lda(ram16(0x97));
    ram16_set(0x94, c->a);
    SetM8(1);
    c0a_lda8(ram8(0x99));
    ram8_set(0x96, c->a & 0xFF);
    SetM8(0);
    for (;;) {
        uint16_t a = ind16(0x94, 0);
        c0a_lda(a);
        if (a & 0x8000) {
            c0a_ldy(0xBE);
            a = OBJ(0xBE) & 0x3FFF;
            c0a_lda(a); OBJ_SET(0xBE, a);
            c0a_lda(0xFFFF);
            ind16_set(0x97, 0, 0xFFFF);
            Ret_RTL();
            return;
        }
        c0a_ldy(2);
        a = ind16(0x94, 2);
        c0a_lda(a);
        if (!a) {
            a = c0a_add(ram16(0x94), 4);
            c->a = a;
            ram16_set(0x94, a);
            continue;
        }
        c0a_ldy(0x6E);
        a = (OBJ(0x6E) & 0xF0FF) | ind16(0x94, 0);
        c0a_lda(a);
        OBJ_SET(0x6E, a);
        c0a_ldy(0xDC);
        a = OBJ(0xDC) + 1;
        c0a_lda(a);
        OBJ_SET(0xDC, a);
        c0a_ldy(0xBE);
        a = OBJ(0xBE);
        c0a_lda(a); c0a_bitz(0x4000);
        if (!(a & 0x4000)) CallLong(0xC0CDF1);
        c0a_ldy(0xA8);
        a = OBJ(0xA8);
        c0a_lda(a);
        c0a_ldy(0xDE);
        c0a_cmpf(a, OBJ(0xDE));
        if (a == OBJ(0xDE)) { Ret_RTL(); return; }
        c0a_ldy(0xF0);
        SetM8(1);
        c0a_lda8(ind8(0x6A, 0xF0));
        SetM8(0);
        a = (c->a & 0xFF) & 0x0007;
        c0a_lda(a);
        SetFlag(FC, 0);
        a = (uint16_t)(a << 1);
        c0a_lda(a);
        c->x = a; SetNZ16(a);
        a = PeekLong16(0xC5D900 + c->x);
        c0a_lda(a);
        ram16_set(0x52, a);
        CallLong(0xC19BFB);
        if (!GetFlag(FC)) { Ret_RTL(); return; }
        c0a_ldy(0xA8);
        a = OBJ(0xA8);
        c0a_lda(a);
        c0a_ldy(0xDE);
        OBJ_SET(0xDE, a);
        c0a_ldy(0xDC);
        c0a_lda(0);
        OBJ_SET(0xDC, 0);
        c0a_ldy(2);
        a = ind16(0x94, 2);
        c0a_lda(a);
        if (a) {
            a--;
            c0a_lda(a);
            ind16_set(0x94, 2, a);
        }
        Ret_RTL();
        return;
    }
}

/* C0:C54B  One update of the moving player-like object: only when its state bit 15 is
 * set, +$0800 clear, and the +$52 / +$04 bits allow. */
static void C0A_SubC54B(void)
{
    uint16_t a = ind16(0x6A, 0);
    c0a_lda(a);
    if (!(a & 0x8000)) { Ret_RTL(); return; }
    c0a_lda(a); c0a_bitz(0x800);
    if (a & 0x800) { Ret_RTL(); return; }
    c0a_ldy(0x52);
    a = OBJ(0x52); c0a_lda(a); c0a_bitz(1);
    if (a & 1) { Ret_RTL(); return; }
    c0a_ldy(4);
    a = OBJ(4); c0a_lda(a); c0a_bitz(1);
    if (!(a & 1)) { Ret_RTL(); return; }
    CallLong(0xC106D8);
    CallLong(0xC0CE32);
    CallLong(0xC0C990);
    CallLong(0xC0CC97);
    CallLong(0xC0CD53);
    CallLong(0xC0C843);
    CallLong(0xC0C5DB);
    Ret_RTL();
}

/* C0:C5DB  Counts +$EE (8 bit); below $40 clears +$6E bit 14, else resets it, refreshes
 * +$DA and, when the cell ahead has bit 7 and +$52 bit 1 is clear, falls to C0:C628. */
static void C0A_SubC5DB(void)
{
    Cpu *c = g_cpu;
    c0a_ldy(0xEE);
    c0a_lda(0);
    SetM8(1);
    c0a_lda8(ind8(0x6A, 0xEE));
    uint8_t v = (c->a & 0xFF) + 1;
    c0a_lda8(v);
    ind8_set(0x6A, 0xEE, v);
    SetM8(0);
    c0a_cmpf(c->a, 0x40);
    if (c->a < 0x40) {
        c0a_ldy(0x6E);
        uint16_t a = OBJ(0x6E) & 0xBFFF;
        c0a_lda(a);
        OBJ_SET(0x6E, a);
        Ret_RTL();
        return;
    }
    c0a_lda(0);
    SetM8(1);
    ind8_set(0x6A, 0xEE, 0);
    SetM8(0);
    CallLong(0xC0CD2C);
    c0a_ldy(0xDA);
    uint16_t a = OBJ(0xDA);
    c0a_lda(a);
    c0a_ldy(0xA8);
    a = c0a_add(a, OBJ(0xA8));
    c0a_lda(a);
    c->x = a; SetNZ16(a);
    a = PeekLong16(TileMap + c->x);
    c0a_lda(a); c0a_bitz(0x80);
    if (!(a & 0x80)) { Ret_RTL(); return; }
    c0a_ldy(0x52);
    a = OBJ(0x52); c0a_lda(a); c0a_bitz(2);
    if (a & 2) { Ret_RTL(); return; }
    JumpLong(0xC0C628);
}

/* C0:C843  Slow-down counter: +$D8 counts up to $80 (then C0:C86D); +$52 bit 1 -> C0:C63D. */
static void C0A_SubC843(void)
{
    c0a_ldy(0x52);
    uint16_t a = OBJ(0x52);
    c0a_lda(a); c0a_bitz(2);
    if (a & 2) { CallLong(0xC0C63D); Ret_RTL(); return; }
    c0a_ldy(0xD6);
    c0a_lda(0);
    OBJ_SET(0xD6, 0);
    c0a_ldy(0xD8);
    a = OBJ(0xD8);
    c0a_lda(a);
    c0a_cmpf(a, 0x80);
    if (a >= 0x80) { CallLong(0xC0C86D); Ret_RTL(); return; }
    a++;
    c0a_lda(a);
    OBJ_SET(0xD8, a);
    Ret_RTL();
}

/* C0:CC97  When the object has no direction bits: C0:C97F; else (after +$DC >= $10)
 * retire the path list and run C0:CCCC / C0:D441. */
static void C0A_SubCC97(void)
{
    c0a_ldy(0x6E);
    uint16_t a = OBJ(0x6E) & 0x0F00;
    c0a_lda(a);
    if (!a) { CallLong(0xC0C97F); Ret_RTL(); return; }
    c0a_ldy(0xDC);
    a = OBJ(0xDC);
    c0a_lda(a);
    c0a_cmpf(a, 0x10);
    if (a < 0x10) { Ret_RTL(); return; }
    CallLong(0xC0D504);
    c0a_ldy(0xBE);
    a = OBJ(0xBE) & 0x3FFF;
    c0a_lda(a);
    OBJ_SET(0xBE, a);
    c0a_lda(0xFFFF);
    ind16_set(0x97, 0, 0xFFFF);
    CallLong(0xC0CCCC);
    CallLong(0xC0D441);
    Ret_RTL();
}

/* C0:CE32  Tile update of the moving object (unless +$BE bit 15), +$DE = +$A8, then the
 * D112 / D0E7 / CE59 / D441 steps. */
static void C0A_SubCE32(void)
{
    c0a_ldy(0xBE);
    uint16_t a = OBJ(0xBE);
    c0a_lda(a);
    if (a & 0x8000) { Ret_RTL(); return; }
    CallLong(0xC0BEA6);
    c0a_ldy(0xA8);
    a = OBJ(0xA8);
    c0a_lda(a);
    c0a_ldy(0xDE);
    OBJ_SET(0xDE, a);
    CallLong(0xC0D112);
    CallLong(0xC0D0E7);
    CallLong(0xC0CE59);
    CallLong(0xC0D441);
    Ret_RTL();
}

/* C0:C990  Blast reaction of the moving object (unless +$BE bit 14), when its cell is in
 * a blast: C0:C9A8..; sets bit $C000 on +$BE and picks a handler from $58. */
/* C0:C9A8  The blast reaction proper (C0:C990 and C0:C97F jump here). */
static void c0a_C9A8_tail(void)
{
    uint16_t a;
    CallLong(0xC17EB5);
    CallLong(0xC17E08);
    CallLong(0xC17CA9);
    CallLong(0xC17D5B);
    CallLong(0xC0D504);
    a = ram16(0x7E5DB8); c0a_lda(a);
    a |= ram16(0x7E5DBC); c0a_lda(a);
    a |= ram16(0x7E5DC4); c0a_lda(a);
    a |= ram16(0x7E5DC0); c0a_lda(a);
    c0a_bitz(0x8000);
    if (!(a & 0x8000)) { CallLong(0xC0CBCC); Ret_RTL(); return; }
    c0a_ldy(0xBE);
    a = OBJ(0xBE) | 0xC000;
    c0a_lda(a);
    OBJ_SET(0xBE, a);
    c0a_ldy(0xDC);
    c0a_lda(0);
    OBJ_SET(0xDC, 0);
    CallLong(0xC0CA11);
    a = ram16(0x58);
    c0a_lda(a);
    c0a_bitz(8);
    if (a & 8) { CallLong(0xC0CB8A); Ret_RTL(); return; }
    c0a_bitz(4);
    if (a & 4) { CallLong(0xC0CB48); Ret_RTL(); return; }
    c0a_bitz(2);
    if (a & 2) { CallLong(0xC0CB06); Ret_RTL(); return; }
    CallLong(0xC0CAC4);
    Ret_RTL();
}
static void C0A_SubC9A8(void) { c0a_C9A8_tail(); }

static void C0A_SubC990(void)
{
    Cpu *c = g_cpu;
    c0a_ldy(0xBE);
    uint16_t a = OBJ(0xBE);
    c0a_lda(a); c0a_bitz(0x4000);
    if (a & 0x4000) { Ret_RTL(); return; }
    c0a_ldy(0xA8);
    a = OBJ(0xA8);
    c0a_lda(a);
    c->x = a; SetNZ16(a);
    a = PeekLong16(BlastMap + c->x);
    c0a_lda(a);
    if (!a) { Ret_RTL(); return; }
    c0a_C9A8_tail();
}

/* sec ; sbc */
static uint16_t c0a_sub(uint16_t a, uint16_t b)
{
    uint32_t r = (uint32_t)a + (uint16_t)~b + 1;
    SetFlag(FC, r > 0xFFFF);
    SetFlag(FV, (~(a ^ (uint16_t)~b) & (a ^ r) & 0x8000) != 0);
    SetNZ16((uint16_t)r);
    return (uint16_t)r;
}

/* C0:AE25  The tail of the movement routines: with the object's +$02 bit 7 clear,
 * remember a new direction in +$5E / +$6A (when +$5C or the stick bits ask for it) and
 * set +$0E to $3000 / clear its top bits. */
static void C0A_SubAE25(void)
{
    SetM8(0);
    uint16_t a, st;
    c0a_ldy(2);
    a = OBJ(2);
    c0a_lda(a); c0a_bitz(0x80);
    if (a & 0x80) { Ret_RTL(); return; }
    st = ram16(0x1A);
    c0a_lda(st);
    c0a_cmpf(st, 9);
    if (st != 9) {
        c0a_cmpf(st, 1);
        if (st != 1) {
            c0a_cmpf(st, 2);
            if (st != 2) goto ae4e;
        }
    }
    c0a_ldy(0x6E);
    a = OBJ(0x6E) & 0x0F00;
    c0a_lda(a);
    if (a) goto ae74;
    Ret_RTL();
    return;
ae4e:
    c0a_ldy(0x5C);
    a = OBJ(0x5C);
    c0a_lda(a);
    if (!a) goto ae74;
ae55:
    c0a_ldy(0x5E);
    c0a_cmpf(a, OBJ(0x5E));
    if (a == OBJ(0x5E)) { Ret_RTL(); return; }
    c0a_ldy(0x5E);
    OBJ_SET(0x5E, a);
    c0a_ldy(0x6A);
    OBJ_SET(0x6A, a);
    c0a_ldy(0x0E);
    a = OBJ(0x0E);
    c0a_lda(a);
    a |= 0x3000; c0a_lda(a);
    a &= 0x3FFF; c0a_lda(a);
    OBJ_SET(0x0E, a);
    Ret_RTL();
    return;
ae74:
    c0a_ldy(0x6E);
    a = OBJ(0x6E) & 0x0F00;
    c0a_lda(a);
    a >>= 7;
    c0a_lda(a);
    SetFlag(FC, 0);
    ram16_set(0x7E5C0C, a);
    a &= 6; c0a_lda(a);
    if (a) goto ae55;
    a = ram16(0x7E5C0C); c0a_lda(a);
    a &= 0x18; c0a_lda(a);
    if (a) goto ae55;
    Ret_RTL();
}

/* C0:8282  Enemy-object update step: bit 3 of +$52 or a non-$FB/bit-7 type picks the
 * move; then C1:2F6C, C0:8302, the type check and the direction bookkeeping. */
static void C0A_Sub8282(void)
{
    Cpu *c = g_cpu;
    uint16_t a;
    c0a_ldy(0x52);
    a = OBJ(0x52);
    c0a_lda(a); c0a_bitz(8);
    if (!(a & 8)) {
        c0a_ldy(0xB4);
        c0a_lda(0);
        SetM8(1);
        c0a_lda8(ind8(0x6A, 0xB4));
        SetM8(0);
        a = c->a;
        c0a_cmpf(a, 0xFB);
        if (a == 0xFB) { CallLong(0xC1043F); Ret_RTL(); return; }
        c0a_bitz(0x80);
        if (!(a & 0x80)) { Ret_RTL(); return; }
        c0a_ldy(0x52);
        a = OBJ(0x52);
        c0a_lda(a); c0a_bitz(1);
        if (a & 1) { Ret_RTL(); return; }
        CallLong(0xC0838C);
    }
    CallLong(0xC12F6C);
    CallLong(0xC08302);
    c0a_ldy(0xB4);
    SetM8(1);
    c0a_lda8(ind8(0x6A, 0xB4));
    SetM8(0);
    a = c->a & 0xFF;
    c0a_lda(a);
    c0a_bitz(0x80);
    if (a & 0x80) { Ret_RTL(); return; }
    c0a_cmpf(a, 0x43);
    if (a == 0x43) { Ret_RTL(); return; }
    CallLong(0xC0456D);
    c0a_ldy(0x5E);
    a = OBJ(0x5E);
    c0a_lda(a);
    c0a_ldy(0x6A);
    OBJ_SET(0x6A, a);
    c0a_ldy(0x56);
    a = OBJ(0x56);
    c0a_lda(a);
    c0a_ldy(0x50);
    OBJ_SET(0x50, a);
    c0a_ldy(0x52);
    c0a_lda(0);
    OBJ_SET(0x52, 0);
    c0a_ldy(0x0E);
    a = OBJ(0x0E);
    c0a_lda(a);
    a |= 0x3000; c0a_lda(a);
    a &= 0x3FFF; c0a_lda(a);
    OBJ_SET(0x0E, a);
    Ret_RTL();
}

/* C0:F354  Fills the VRAM word range at $5800 (2048 words) with 0. */
static void C0A_SubF354(void)
{
    Cpu *c = g_cpu;
    SetM8(1);
    WriteLong8(0x002116, 0);
    WriteLong8(0x002117, 0x58);
    for (int i = 0; i < 0x800; i++) {
        WriteLong8(0x002118, 0);
        WriteLong8(0x002119, 0);
    }
    c->y = 0;
    c->a &= 0xFF00;
    SetNZ16(0);
    SetM8(0);
    Ret_RTL();
}

/* C0:F52B  Scatters random cell restores over the tiles of type 2 along the blast list. */
static void C0A_SubF52B(void)
{
    Cpu *c = g_cpu;
    uint16_t a;
    for (;;) {
        a = ram16(BlastCellType); c0a_lda(a); ram16_set(0x4A, a);
        a = ram16(0x7E5BF0); c0a_lda(a); ram16_set(0x4C, a);
        CallLong(0xC0BFE2);
        c->y = c->a; SetNZ16(c->y);
        c->a = c->x; SetNZ16(c->a);
        ram16_set(0x7E5BFC, c->a);
        c->a = c->y; SetNZ16(c->a);
        a = c->a & 0x3F; c0a_lda(a);
        c0a_cmpf(a, 2);
        if (a == 2) {
            a = ram16(BlastCellType); c0a_lda(a); ram16_set(0x4A, a);
            a = ram16(0x7E5BF0); c0a_lda(a); ram16_set(0x4C, a);
            CallLong(0xC0A515);
            a = ram16(0x46); c0a_lda(a);
            ram16_set(0x7E5BFA, a);
            CallLong(0xC00CAA);
            a = ram16(0x000400); c0a_lda(a);
            c0a_cmpf(a, 0x80);
            if (a >= 0x80) {
                a = ram16(0x7E5BFC); c0a_lda(a); ram16_set(0x42, a);
                a = ram16(0x7E5BFA); c0a_lda(a); ram16_set(0x44, a);
                CallLong(0xC0DDF7);
                a = ram16(0x7E5BF2);
                a--; c0a_lda(a);
                if (!a) { Ret_RTL(); return; }
                ram16_set(0x7E5BF2, a);
                continue;
            }
        }
        a = ram16(BlastCellType); c0a_lda(a);
        a = c0a_add(a, 0x10); c0a_lda(a);
        a &= 0xF0; c0a_lda(a);
        ram16_set(BlastCellType, a);
        if (a) continue;
        a = ram16(0x7E5BF0); c0a_lda(a);
        a = c0a_add(a, 0x10); c0a_lda(a);
        a &= 0xF0; c0a_lda(a);
        ram16_set(0x7E5BF0, a);
    }
}

/* C0:A6FD  Object timer step (when time is not up): +$7E high byte 0 -> C1:29E0/2A3F when
 * +$60 is negative; $04xx -> reset the object; both go on at C0:A675. */
static void C0A_SubA6FD(void)
{
    uint16_t a = ram16(0x7E5C56);
    c0a_lda(a);
    if (a) { Ret_RTL(); return; }
    c0a_ldy(0x7E);
    a = OBJ(0x7E) & 0xFF00;
    c0a_lda(a);
    if (a) {
        c0a_cmpf(a, 0x0400);
        if (a != 0x0400) { Ret_RTL(); return; }
        c0a_lda(0);
        ind16_set(0x6A, 0, 0);
        c0a_ldy(0x10);
        c0a_lda(0x01FF);
        OBJ_SET(0x10, 0x01FF);
        c0a_ldy(0x18);
        c0a_lda(0x00F0);
        OBJ_SET(0x18, 0x00F0);
        JumpLong(0xC0A675);
        return;
    }
    a = ram16(0xB9);
    c0a_lda(a);
    if (!(a & 0x8000)) {
        c0a_ldy(0x60);
        a = OBJ(0x60);
        c0a_lda(a);
        if (a & 0x8000) {
            CallLong(0xC129E0);
            CallLong(0xC12A3F);
        }
    }
    JumpLong(0xC0A675);
}

/* C0:FDEF  Per-frame upload and scroll registers (skipped in mode $1000 with $C0 set). */
static void C0A_SubFDEF(void)
{
    uint16_t a = ram16(0xB9);
    c0a_lda(a);
    c0a_cmpf(a, 0x1000);
    if (a == 0x1000) {
        a = ram16(0xC0);
        c0a_lda(a);
        if (a) { SetM8(0); Ret_RTL(); return; }
    }
    CallLong(0xC0211A);
    CallLong(0xC0F60E);
    CallLong(0xC1348D);
    CallLong(0xC11D41);
    CallLong(0xC11356);
    CallLong(0xC107F1);
    CallLong(0xC0159E);
    SetM8(1);
    c0a_lda8(ram8(0x38));
    WriteLong8(0x00420C, ram8(0x38));
    SetM8(0);
    Ret_RTL();
}

/* C0:C88B, C8C8, C905, C942  Is the object within $5A pixels (both axes) of player 1..4
 * (not itself, and that player not flagged +$0800)?  Then C0:CCE6. */
static void c0a_near(uint16_t base)
{
    uint16_t a = ram16(0x6A);
    c0a_lda(a);
    c0a_cmpf(a, base);
    if (a == base) { Ret_RTL(); return; }
    a = ram16(0x7E0000 + base);
    c0a_lda(a); c0a_bitz(0x800);
    if (a & 0x800) { Ret_RTL(); return; }
    for (int axis = 0; axis < 2; axis++) {
        uint16_t off = axis ? 0x18 : 0x10;
        c0a_ldy(off);
        a = OBJ(off);
        c0a_lda(a);
        a = c0a_sub(a, ram16(0x7E0000 + base + off));
        if (a & 0x8000) {
            a ^= 0xFFFF; c0a_lda(a);
            a++; c0a_lda(a);
        }
        c0a_cmpf(a, ram16(0x5A));
        if (a >= ram16(0x5A)) { Ret_RTL(); return; }
    }
    JumpLong(0xC0CCE6);
}
static void C0A_SubC88B(void) { c0a_near(0x8000); }
static void C0A_SubC8C8(void) { c0a_near(0x8100); }
static void C0A_SubC905(void) { c0a_near(0x8200); }
static void C0A_SubC942(void) { c0a_near(0x8300); }

/* C0:C86D  $5A = the radius for the object's +$D2, then the four player checks. */
static void C0A_SubC86D(void)
{
    Cpu *c = g_cpu;
    c0a_ldy(0xD2);
    uint16_t a = OBJ(0xD2);
    c0a_lda(a);
    SetFlag(FC, a >> 15);
    a = (uint16_t)(a << 1);
    c0a_lda(a);
    c->x = a; SetNZ16(a);
    a = PeekLong16(0xC1CEA6 + c->x);
    c0a_lda(a);
    ram16_set(0x5A, a);
    CallLong(0xC0C88B);
    CallLong(0xC0C8C8);
    CallLong(0xC0C905);
    CallLong(0xC0C942);
    Ret_RTL();
}

/* C0:C97F  If the object's cell is in a blast, the C0:C9A8 reaction. */
static void C0A_SubC97F(void)
{
    Cpu *c = g_cpu;
    c0a_ldy(0xA8);
    uint16_t a = OBJ(0xA8);
    c0a_lda(a);
    c->x = a; SetNZ16(a);
    a = PeekLong16(BlastMap + c->x);
    c0a_lda(a);
    if (!a) { Ret_RTL(); return; }
    JumpLong(0xC0C9A8);
}

/* The four movement routines (one per direction) share a shape: stop the object on the
 * axis, scan the bombs, look at the cell ahead, and either start/stop pushing or
 * run the cell-entry steps; each ends in C0:AE25. */
typedef struct {
    uint32_t stop, scan, adj, cb1;
    int tile_op;                       /* 0 +2, 1 -2, 2 -$80, 3 +$80 */
    int txa;                           /* "txa" before the pre calls */
    uint32_t pre[2];
    uint8_t ya, yb;
    uint32_t ok[3], fail, fin;
} c0a_dirv;

static void c0a_dirmove(const c0a_dirv *v)
{
    Cpu *c = g_cpu;
    uint16_t a, x;
    int to_l3 = 0;
    CallLong(v->stop);
    CallLong(v->scan);
    if (GetFlag(FC)) goto exit;
    CallLong(v->adj);
    c->x = c->a; SetNZ16(c->x);
    c0a_ldy(0xB4);
    SetM8(1);
    c0a_lda8(ind8(0x6A, 0xB4));
    SetM8(0);
    a = c->a & 0x3F; c0a_lda(a);
    c0a_cmpf(a, 3);
    if (a == 3) {
        CallLong(v->cb1);
        c0a_ldy(0xA8);
        a = OBJ(0xA8);
        c0a_lda(a);
        switch (v->tile_op) {
        case 0: a++; c0a_lda(a); a++; c0a_lda(a); break;
        case 1: a--; c0a_lda(a); a--; c0a_lda(a); break;
        case 2: a = c0a_sub(a, 0x80); c0a_lda(a); break;
        default: a = c0a_add(a, 0x80); c0a_lda(a); break;
        }
        x = c->x;
        c->x = a; SetNZ16(a);
        a = PeekLong16(TileMap + c->x);
        c0a_lda(a);
        c->x = x; SetNZ16(x);
        a &= 0x3F; c0a_lda(a);
        c0a_cmpf(a, 3);
        if (a == 3) goto l2;
    } else {
        c->a = c->x; SetNZ16(c->a);
        a = c->a & 0x3F; c0a_lda(a);
        c0a_cmpf(a, 3);
        if (a == 3) goto l2;
    }
l3:
    if (v->txa) { c->a = c->x; SetNZ16(c->a); }
    CallLong(v->pre[0]);
    CallLong(v->pre[1]);
    SetM8(1);
    c0a_ldy(v->ya);
    c0a_lda8(ind8(0x6A, v->ya));
    ram8_set(0x7E5BFE, c->a & 0xFF);
    c->y = v->yb; SetNZ16(c->y);
    c0a_lda8(ind8(0x6A, v->yb));
    ram8_set(0x7E5C00, c->a & 0xFF);
    SetM8(0);
    a = ram16(0x7E5BFE); c0a_lda(a); c0a_bitz(0x80);
    if (a & 0x80) {
        a = ram16(0x7E5C00); c0a_lda(a); c0a_bitz(0x80);
        if (a & 0x80) {
            CallLong(v->ok[0]);
            CallLong(v->ok[1]);
            CallLong(v->ok[2]);
            goto exit;
        }
    }
    SetM8(0);
    CallLong(v->fail);
    goto exit;
l2:
    CallLong(0xC0AFAF);
    if (!GetFlag(FC)) {
        c0a_ldy(0xFA);
        SetM8(1);
        c0a_lda8(ind8(0x6A, 0xFA));
        SetM8(0);
        if (c->a & 0xFF) { to_l3 = 1; }
    }
    if (to_l3) goto l3;
    CallLong(v->fin);
exit:
    JumpLong(0xC0AE25);
}

static const c0a_dirv c0a_dir_AED4 = { 0xC08D52, 0xC0AB0F, 0xC0AE99, 0xC10169, 0, 0, { 0xC0BEFE, 0xC0BF37 }, 0xB0, 0xB1, { 0xC0B252, 0xC0AF76, 0xC0ACD4 }, 0xC0BBCD, 0xC0B94D };
static const c0a_dirv c0a_dir_B2DE = { 0xC08D52, 0xC0AB8B, 0xC0B2A3, 0xC101A0, 1, 0, { 0xC0BFA9, 0xC0BF70 }, 0xB2, 0xB3, { 0xC0B380, 0xC0AF76, 0xC0ACD4 }, 0xC0BCF6, 0xC0B94D };
static const c0a_dirv c0a_dir_B854 = { 0xC08D3A, 0xC0AA13, 0xC0B819, 0xC101D7, 2, 1, { 0xC0BF37, 0xC0BF70 }, 0xB1, 0xB2, { 0xC0B8FE, 0xC0AF76, 0xC0ACD4 }, 0xC0B97B, 0xC0B964 };
static const c0a_dirv c0a_dir_B40C = { 0xC08D3A, 0xC0AA93, 0xC0B3D1, 0xC1020E, 3, 1, { 0xC0BEFE, 0xC0BFA9 }, 0xB0, 0xB3, { 0xC0B4B6, 0xC0AF76, 0xC0ACD4 }, 0xC0BAA4, 0xC0B964 };
static void C0A_SubAED4(void) { c0a_dirmove(&c0a_dir_AED4); }
static void C0A_SubB2DE(void) { c0a_dirmove(&c0a_dir_B2DE); }
static void C0A_SubB854(void) { c0a_dirmove(&c0a_dir_B854); }
static void C0A_SubB40C(void) { c0a_dirmove(&c0a_dir_B40C); }

/* 00:FA27  The reset code's RAM clear: A (0) to all of $7E0000-$7FFFFF, two bytes at a time. */
static void C0A_SubFA27(void)
{
    Cpu *c = g_cpu;
    uint16_t x = c->x;
    int n = 0;
    do {
        ram16_set(0x7E0000 + x, c->a);
        ram16_set(0x7F0000 + x, c->a);
        x += 2;
    } while (x != 0 && ++n < 0x10000);
    c->x = x;
    SetNZ16(x);
    JumpLong(0x00FA33);
}

/* C0:FA39  ... and the low RAM $0000-$1FFF. */
static void C0A_SubFA39(void)
{
    Cpu *c = g_cpu;
    uint16_t x = c->x;
    int n = 0;
    do {
        ram16_set(x, c->a);
        x += 2;
    } while (x != 0x2000 && ++n < 0x10000);
    c->x = x;
    c0a_cmpf(x, 0x2000);
    JumpLong(0x00FA44);
}

/* C0:F415  Clears 2 KB of $7F0300 (the cell-list scratch). */
static void C0A_SubF415(void)
{
    Cpu *c = g_cpu;
    for (int i = 0; i < 0x800; i++) ram16_set(0x7F0300 + 2 * i, 0);
    c->x = 0x1000; c->y = 0; c->a = 0;
    SetNZ16(0);
    Ret_RTL();
}

/* C0:4384 and other bare returns. */
static void C0A_SubRtl(void) { Ret_RTL(); }

/* C0:F428  Collects the cells with tile $C2 and no item (stage 0 has none) into the lists
 * at $7F0300 (cell) and $7F0700 (graphics index). */
static void C0A_SubF428(void)
{
    Cpu *c = g_cpu;
    uint16_t a = ram16(0x1A);
    c0a_lda(a);
    SetFlag(FC, a >> 15);
    a = (uint16_t)(a << 1); c0a_lda(a);
    c->x = a; SetNZ16(a);
    a = PeekLong16(0xC5E2A6 + c->x);
    c0a_lda(a);
    if (!a) { Ret_RTL(); return; }
    CallLong(0xC0F415);
    c0a_lda(0x20);
    ram16_set(0x5E, 0x20); ram16_set(0x58, 0x20);
    ram16_set(0x5C, 0); ram16_set(0x5A, 0); ram16_set(0x50, 0);
    for (;;) {
        a = ram16(0x5C); c0a_lda(a); ram16_set(0x4C, a);
        a = ram16(0x5A); c0a_lda(a); ram16_set(0x4A, a);
        CallLong(0xC0BFE2);
        ram16_set(0x48, c->x);
        a = PeekLong16(TileMap + c->x); c0a_lda(a);
        c0a_cmpf(a, 0xC2);
        if (a == 0xC2) {
            a = PeekLong16(CellItems + c->x); c0a_lda(a);
            if (!a) {
                a = ram16(0x48); c0a_lda(a);
                c0a_ldx(ram16(0x50));
                ram16_set(0x7F0300 + c->x, a);
                a = ram16(0x5C); c0a_lda(a); ram16_set(0x4C, a);
                a = ram16(0x5A); c0a_lda(a); ram16_set(0x4A, a);
                CallLong(0xC0A515);
                a = ram16(0x46); c0a_lda(a);
                c0a_ldx(ram16(0x50));
                ram16_set(0x7F0700 + c->x, a);
                a = ram16(0x50) + 1; SetNZ16(a);
                a++; SetNZ16(a);
                ram16_set(0x50, a);
            }
        }
        a = ram16(0x5A); c0a_lda(a);
        a = c0a_add(a, 0x10); c0a_lda(a);
        ram16_set(0x5A, a);
        a = ram16(0x58) - 1; SetNZ16(a);
        ram16_set(0x58, a);
        if (a) continue;
        c0a_lda(0x20);
        ram16_set(0x58, 0x20);
        a = ram16(0x5C); c0a_lda(a);
        a = c0a_add(a, 0x10); c0a_lda(a);
        ram16_set(0x5C, a);
        ram16_set(0x5A, 0);
        a = ram16(0x5E) - 1; SetNZ16(a);
        ram16_set(0x5E, a);
        if (!a) break;
    }
    Ret_RTL();
}

/* C0:E076  Clears the next blast-map cell of the list at C5:D46A (cursor $7E5DDC) once the
 * bomb list's first word is negative. */
static void C0A_SubE076(void)
{
    Cpu *c = g_cpu;
    uint16_t a = ram16(0x7E2960);
    c0a_lda(a);
    if (!(a & 0x8000)) { Ret_RTL(); return; }
    c0a_lda(0);
    ram16_set(0x7E5DE6, 0);
    a = ram16(0x7E5DDC); c0a_lda(a);
    c->x = a; SetNZ16(a);
    a = PeekLong16(0xC5D46A + c->x); c0a_lda(a);
    if (a & 0x8000) {
        c0a_lda(0);
        ram16_set(0x7E5DDC, 0);
        Ret_RTL();
        return;
    }
    c->x = a; SetNZ16(a);
    c0a_lda(0);
    ram16_set(BlastMap + c->x, 0);
    a = ram16(0x7E5DDC); c0a_lda(a);
    a++; c0a_lda(a);
    a++; c0a_lda(a);
    ram16_set(0x7E5DDC, a);
    Ret_RTL();
}

/* ---- the pushed/kicked bomb handlers (C0:66xx - 68xx) ---- */

/* The usual "$0E = ($0E | $3000) & $3FFF". */
static void c0a_obj0E_3000(void)
{
    c0a_ldy(0x0E);
    uint16_t a = OBJ(0x0E);
    c0a_lda(a);
    a |= 0x3000; c0a_lda(a);
    a &= 0x3FFF; c0a_lda(a);
    OBJ_SET(0x0E, a);
}

/* C0:6302  Calls C1:1080. */
static void C0A_Sub6302(void) { CallLong(0xC11080); Ret_RTL(); }

/* C0:6743 / 6766  Clear / set bit 0 of both objects ([$6A] and [$73]); zero speed X, Y = $8000. */
static void c0a_6743_core(int set)
{
    uint16_t a = ind16(0x6A, 0);
    c0a_lda(a);
    a = set ? (a | 1) : (a & 0xFFFE); c0a_lda(a);
    ind16_set(0x6A, 0, a);
    a = ind16(0x73, 0); c0a_lda(a);
    a = set ? (a | 1) : (a & 0xFFFE); c0a_lda(a);
    ind16_set(0x73, 0, a);
    c0a_ldy(0x14);
    c0a_lda(0);
    OBJ_SET(0x14, 0); ind16_set(0x73, 0x14, 0);
    c0a_ldy(0x16);
    c0a_lda(0x8000);
    OBJ_SET(0x16, 0x8000); ind16_set(0x73, 0x16, 0x8000);
    Ret_RTL();
}
static void C0A_Sub6743(void) { c0a_6743_core(0); }
static void C0A_Sub6766(void) { c0a_6743_core(1); }

/* C0:6789 / 67A6  Every other frame: +$C0 of the object and +$18 of the other one up / down by one. */
static void c0a_6789_core(int dir)
{
    Cpu *c = g_cpu;
    uint16_t a = ram16(0x32);
    c0a_lda(a); c0a_bitz(1);
    if (a & 1) { Ret_RTL(); return; }
    c0a_ldy(0xC0);
    SetM8(1);
    c0a_lda8(ind8(0x6A, 0xC0));
    uint8_t v = (uint8_t)((c->a & 0xFF) + dir);
    c0a_lda8(v);
    ind8_set(0x6A, 0xC0, v);
    SetM8(0);
    c0a_ldy(0x18);
    a = ind16(0x73, 0x18);
    c0a_lda(a);
    a = (uint16_t)(a + dir); c0a_lda(a);
    ind16_set(0x73, 0x18, a);
    Ret_RTL();
}
static void C0A_Sub6789(void) { c0a_6789_core(1); }
static void C0A_Sub67A6(void) { c0a_6789_core(-1); }

/* C0:67C3  Direction from the pad bits in $40 ($100 / $200 / $400 / else): +$C2, +$5E, +$6A. */
static void C0A_Sub67C3(void)
{
    Cpu *c = g_cpu;
    c0a_ldy(2);
    uint16_t a = OBJ(2);
    c0a_lda(a);
    a |= 4; c0a_lda(a);
    OBJ_SET(2, a);
    a = ram16(0x40); c0a_lda(a);
    c0a_ldx(2); c0a_bitz(0x100);
    if (!(a & 0x100)) {
        c0a_ldx(4); c0a_bitz(0x200);
        if (!(a & 0x200)) {
            c0a_ldx(8); c0a_bitz(0x400);
            if (!(a & 0x400)) c0a_ldx(0x10);
        }
    }
    c0a_lda(c->x);
    c0a_ldy(0xC2);
    OBJ_SET(0xC2, c->x);
    c0a_ldy(0x5E);
    OBJ_SET(0x5E, c->x);
    a = PeekLong16(0xC5E817 + c->x); c0a_lda(a);
    c0a_ldy(0x6A);
    OBJ_SET(0x6A, a);
    c0a_obj0E_3000();
    c0a_ldy(0x0C);
    c0a_lda(0);
    OBJ_SET(0x0C, 0);
    c0a_ldy(0x6E);
    OBJ_SET(0x6E, 0);
    Ret_RTL();
}

/* C0:6819  Carry set when (+$18 & $FF) >= (+$C0 & $FF); $7E5D02 = 1 if the type at +$B4 is $43. */
static void C0A_Sub6819(void)
{
    Cpu *c = g_cpu;
    c0a_lda(0);
    ram16_set(0x7E5D02, 0);
    c0a_ldy(0xC0);
    uint16_t a = OBJ(0xC0) & 0xFF;
    c0a_lda(a);
    ram16_set(0x40, a);
    c0a_ldy(0x18);
    a = OBJ(0x18) & 0xFF;
    c0a_lda(a);
    c0a_cmpf(a, ram16(0x40));
    if (a < ram16(0x40)) { SetFlag(FC, 0); Ret_RTL(); return; }
    c0a_ldy(0xB4);
    SetM8(1);
    c0a_lda8(ind8(0x6A, 0xB4));
    SetM8(0);
    a = c->a & 0xFF; c0a_lda(a);
    c0a_cmpf(a, 0x43);
    if (a == 0x43) {
        c0a_lda(1);
        ram16_set(0x7E5D02, 1);
    }
    SetFlag(FC, 1);
    Ret_RTL();
}

/* C0:6852  Starts the push: +$1C = 4, +$2E = $4000, flags, zero speeds; the other object's
 * (at [$73]) motion words are cleared. */
static void C0A_Sub6852(void)
{
    c0a_lda(4);
    c0a_ldy(0x1C);
    OBJ_SET(0x1C, 4);
    c0a_lda(0x4000);
    c0a_ldy(0x2E);
    OBJ_SET(0x2E, 0x4000);
    uint16_t a = ind16(0x6A, 0);
    c0a_lda(a);
    a |= 0x0A; c0a_lda(a);
    ind16_set(0x6A, 0, a);
    c0a_ldy(0x14);
    c0a_lda(0);
    OBJ_SET(0x14, 0);
    c0a_ldy(0x16);
    c0a_lda(0);
    OBJ_SET(0x16, 0);
    c0a_ldy(0x18);
    a = OBJ(0x18) & 0xFF;
    c0a_lda(a);
    c0a_ldy(0xC0);
    OBJ_SET(0xC0, a);
    CallLong(0xC04C0C);
    c0a_lda(0);
    static const uint8_t offs[] = { 0x14, 0x16, 0x24, 0x26, 0x1C, 0x1E, 0x2C, 0x2E };
    for (int i = 0; i < 8; i++) { c0a_ldy(offs[i]); ind16_set(0x73, offs[i], 0); }
    Ret_RTL();
}

/* C0:68B6  The push begins: (if +$52 bit 1) C0:A743 for the neighbour with $6A saved in $85,
 * then +$52 = $0801, +$02 |= 1, +$50 = 7, +$56 from +$04, direction word from +$5E. */
static void C0A_Sub68B6(void)
{
    Cpu *c = g_cpu;
    c0a_ldy(0x52);
    uint16_t a = OBJ(0x52);
    c0a_lda(a); c0a_bitz(2);
    if (a & 2) {
        a = ram16(0x6A); c0a_lda(a);
        ram16_set(0x85, a);
        SetM8(1);
        c0a_lda8(ram8(0x6C));
        ram8_set(0x87, c->a & 0xFF);
        SetM8(0);
        CallLong(0xC0A743);
        a = ram16(0x85); c0a_lda(a);
        ram16_set(0x6A, a);
        SetM8(1);
        c0a_lda8(ram8(0x87));
        ram8_set(0x6C, c->a & 0xFF);
        SetM8(0);
    }
    c0a_ldy(0x52);
    c0a_lda(0x0801);
    OBJ_SET(0x52, 0x0801);
    c0a_ldy(2);
    a = OBJ(2); c0a_lda(a);
    a |= 1; c0a_lda(a);
    OBJ_SET(2, a);
    c0a_ldy(0x50);
    c0a_lda(7);
    OBJ_SET(0x50, 7);
    c0a_lda(0);
    c0a_ldy(0x56);
    OBJ_SET(0x56, 0);
    c0a_ldy(4);
    a = OBJ(4); c0a_lda(a); c0a_bitz(0x100);
    if (a & 0x100) {
        c0a_lda(2);
        c0a_ldy(0x56);
        OBJ_SET(0x56, 2);
    }
    c0a_ldy(0x5E);
    a = OBJ(0x5E); c0a_lda(a);
    c->x = a; SetNZ16(a);
    a = PeekLong16(0xC5E817 + c->x); c0a_lda(a);
    c0a_ldy(0x6A);
    OBJ_SET(0x6A, a);
    c0a_obj0E_3000();
    c0a_ldy(0x0C);
    c0a_lda(0);
    OBJ_SET(0x0C, 0);
    c0a_ldy(0x6E);
    OBJ_SET(0x6E, 0);
    Ret_RTL();
}

/* C0:6616  +$6E bit 14 starts the push (once: +$0E bit 8), else clears +$0E bit 8. */
static void C0A_Sub6616(void)
{
    c0a_ldy(0x52);
    uint16_t a = OBJ(0x52);
    c0a_lda(a); c0a_bitz(1);
    if (a & 1) { Ret_RTL(); return; }
    c0a_ldy(0x6E);
    a = OBJ(0x6E);
    c0a_lda(a); c0a_bitz(0x4000);
    if (!(a & 0x4000)) {
        c0a_ldy(0x0E);
        a = OBJ(0x0E);
        c0a_lda(a);
        a &= 0xFEFF; c0a_lda(a);
        OBJ_SET(0x0E, a);
        Ret_RTL();
        return;
    }
    c0a_ldy(0x0E);
    a = OBJ(0x0E);
    c0a_lda(a); c0a_bitz(0x100);
    if (a & 0x100) { Ret_RTL(); return; }
    a |= 0x100; c0a_lda(a);
    OBJ_SET(0x0E, a);
    c0a_ldy(0x6E);
    a = OBJ(0x6E); c0a_lda(a);
    c0a_ldy(0x9A);
    OBJ_SET(0x9A, a);
    CallLong(0xC068B6);
    CallLong(0xC06852);
    Ret_RTL();
}

/* C0:66F5  The pushing object's state machine: C0:5F45 / 67C3 pick the direction (+$C2),
 * then the handler of that direction runs on the other object ([$73], $75 = bank of $6A). */
static void C0A_Sub66F5(void)
{
    Cpu *c = g_cpu;
    c0a_ldy(2);
    uint16_t a = OBJ(2);
    c0a_lda(a); c0a_bitz(4);
    if (!(a & 4)) {
        CallLong(0xC05F45);
        a = ram16(0x40); c0a_lda(a);
        if (!a) { Ret_RTL(); return; }
        CallLong(0xC067C3);
    }
    c0a_ldy(0xC8);
    a = OBJ(0xC8); c0a_lda(a);
    ram16_set(0x73, a);
    SetM8(1);
    c0a_lda8(ram8(0x6C));
    ram8_set(0x75, c->a & 0xFF);
    SetM8(0);
    c0a_ldy(0xC2);
    a = OBJ(0xC2); c0a_lda(a);
    c0a_bitz(2);
    if (a & 2) { CallLong(0xC06743); Ret_RTL(); return; }
    c0a_bitz(4);
    if (a & 4) { CallLong(0xC06766); Ret_RTL(); return; }
    c0a_bitz(8);
    if (a & 8) { CallLong(0xC06789); Ret_RTL(); return; }
    CallLong(0xC067A6);
    Ret_RTL();
}

/* C0:6658  Entry for a pushable object: when +$00 bit 11 is clear and +$02 bit 0 set, run
 * C0:66F5; then (if +$02 bit 1 is clear and +$1C is 0 set it) test the push distance and finish. */
static void C0A_Sub6658(void)
{
    uint16_t a = ind16(0x6A, 0);
    c0a_lda(a); c0a_bitz(0x800);
    if (a & 0x800) { Ret_RTL(); return; }
    c0a_ldy(2);
    a = OBJ(2);
    c0a_lda(a); c0a_bitz(1);
    if (!(a & 1)) { Ret_RTL(); return; }
    CallLong(0xC066F5);
    c0a_ldy(2);
    a = OBJ(2);
    c0a_lda(a); c0a_bitz(2);
    if (!(a & 2)) {
        c0a_ldy(0x1C);
        a = OBJ(0x1C);
        c0a_lda(a);
        if (a) { Ret_RTL(); return; }
        c0a_ldy(2);
        a = OBJ(2);
        c0a_lda(a);
        a |= 2; c0a_lda(a);
        OBJ_SET(2, a);
    }
    CallLong(0xC06819);
    if (!GetFlag(FC)) { Ret_RTL(); return; }
    CallLong(0xC05B89);
    c0a_ldy(2);
    a = OBJ(2);
    c0a_lda(a);
    a &= 0xFFF8; c0a_lda(a);
    OBJ_SET(2, a);
    c0a_ldy(0xC0);
    a = OBJ(0xC0); c0a_lda(a);
    c0a_ldy(0x18);
    OBJ_SET(0x18, a);
    c0a_ldy(0x5E);
    a = OBJ(0x5E); c0a_lda(a);
    c0a_ldy(0x6A);
    OBJ_SET(0x6A, a);
    c0a_ldy(0x56);
    a = OBJ(0x56); c0a_lda(a);
    c0a_ldy(0x50);
    OBJ_SET(0x50, a);
    c0a_ldy(0x52);
    a = OBJ(0x52) & 0xC000; c0a_lda(a);
    OBJ_SET(0x52, a);
    c0a_obj0E_3000();
    CallLong(0xC08D3A);
    CallLong(0xC08D52);
    CallLong(0xC0BEA6);
    c0a_ldy(0xBE);
    a = OBJ(0xBE) & 0x3FFF; c0a_lda(a);
    OBJ_SET(0xBE, a);
    a = ram16(0x7E5D02); c0a_lda(a);
    if (a) CallLong(0xC0838C);
    Ret_RTL();
}

/* C0:D843  Bonus-phase trigger: with the game in mode bit 15 (not bit 14), either run
 * C0:D5BB or set $7E5D0E bit 0 when the timer shows 3:3 and the countdown digits are 0. */
static void C0A_SubD843(void)
{
    uint16_t a = ram16(0xB9);
    c0a_lda(a);
    if (!(a & 0x8000)) { Ret_RTL(); return; }
    c0a_bitz(0x4000);
    if (a & 0x4000) { Ret_RTL(); return; }
    a = ram16(0x7E5D0E);
    c0a_lda(a); c0a_bitz(1);
    if (a & 1) {
        c0a_bitz(2);
        if (a & 2) { Ret_RTL(); return; }
        CallLong(0xC0D5BB);
        Ret_RTL();
        return;
    }
    a = ram16(0x7E5C54); c0a_lda(a);
    c0a_cmpf(a, 4);
    if (a == 4) { Ret_RTL(); return; }
    a = ram16(0x7E5E04); c0a_lda(a);
    if (a) { Ret_RTL(); return; }
    a = ram16(0x7E5E06); c0a_lda(a);
    c0a_cmpf(a, 3);
    if (a != 3) { Ret_RTL(); return; }
    a = ram16(0x7E5E08); c0a_lda(a);
    c0a_cmpf(a, 3);
    if (a != 3) { Ret_RTL(); return; }
    a = ram16(0x7E5D0E); c0a_lda(a);
    a |= 1; c0a_lda(a);
    ram16_set(0x7E5D0E, a);
    Ret_RTL();
}

/* C0:F4A1  (Battle/bonus modes) lists the cells and graphics of a 13 x 11 block at
 * (cell row $30, col $20): $7F0B10 cells, $7F0D10 graphics indices. */
static void C0A_SubF4A1(void)
{
    Cpu *c = g_cpu;
    uint16_t a = ram16(0xB9);
    c0a_lda(a);
    if (!(a & 0x8000)) { Ret_RTL(); return; }
    c0a_lda(0x0B); ram16_set(0x5E, 0x0B);
    c0a_lda(0x0D); ram16_set(0x58, 0x0D);
    c0a_lda(0x30); ram16_set(0x5C, 0x30);
    c0a_lda(0x20); ram16_set(0x5A, 0x20);
    ram16_set(0x50, 0);
    for (;;) {
        a = ram16(0x5C); c0a_lda(a); ram16_set(0x4C, a);
        a = ram16(0x5A); c0a_lda(a); ram16_set(0x4A, a);
        CallLong(0xC0BFE2);
        ram16_set(0x48, c->x);
        a = ram16(0x48); c0a_lda(a);
        c0a_ldx(ram16(0x50));
        ram16_set(0x7F0B10 + c->x, a);
        a = ram16(0x5C); c0a_lda(a); ram16_set(0x4C, a);
        a = ram16(0x5A); c0a_lda(a); ram16_set(0x4A, a);
        CallLong(0xC0A515);
        a = ram16(0x46); c0a_lda(a);
        c0a_ldx(ram16(0x50));
        ram16_set(0x7F0D10 + c->x, a);
        a = ram16(0x50) + 1; SetNZ16(a);
        a++; SetNZ16(a);
        ram16_set(0x50, a);
        a = ram16(0x5A); c0a_lda(a);
        a = c0a_add(a, 0x10); c0a_lda(a);
        ram16_set(0x5A, a);
        a = ram16(0x58) - 1; SetNZ16(a);
        ram16_set(0x58, a);
        if (a) continue;
        c0a_lda(0x0D);
        ram16_set(0x58, 0x0D);
        a = ram16(0x5C); c0a_lda(a);
        a = c0a_add(a, 0x10); c0a_lda(a);
        ram16_set(0x5C, a);
        c0a_lda(0x20);
        ram16_set(0x5A, 0x20);
        a = ram16(0x5E) - 1; SetNZ16(a);
        ram16_set(0x5E, a);
        if (!a) break;
    }
    Ret_RTL();
}

/* C0:DD9B  Finds the object (list $7E2620) whose +$38 cell is $42 and has +$04 bit 14, and
 * makes it fly to the cell centre. */
static void C0A_SubDD9B(void)
{
    Cpu *c = g_cpu;
    uint16_t a;
    SetM8(1);
    c0a_lda8(0x7E);
    ram8_set(0x99, 0x7E);
    SetM8(0);
    ram16_set(0x22, 0);
    for (;;) {
        c0a_ldx(ram16(0x22));
        a = ram16(0x7E2620 + c->x); c0a_lda(a);
        c0a_cmpf(a, 0xFFFF);
        if (a == 0xFFFF) { Ret_RTL(); return; }
        ram16_set(0x97, a);
        c0a_ldy(0x38);
        a = ind16(0x97, 0x38); c0a_lda(a);
        c0a_cmpf(a, ram16(0x42));
        if (a == ram16(0x42)) {
            c0a_ldy(4);
            a = ind16(0x97, 4); c0a_lda(a); c0a_bitz(0x4000);
            if (a & 0x4000) {
                a &= 0x1FFF; c0a_lda(a);
                a |= 0x20; c0a_lda(a);
                ind16_set(0x97, 4, a);
                c0a_ldy(0xB9);
                SetM8(1);
                c0a_lda8(0x80);
                ind8_set(0x97, 0xB9, 0x80);
                SetM8(0);
                c0a_ldy(0x38);
                a = ind16(0x97, 0x38); c0a_lda(a);
                CallLong(0xC0EE1C);
                c0a_ldy(0x10);
                a = ram16(0x42); c0a_lda(a);
                ind16_set(0x97, 0x10, a);
                c0a_ldy(0x18);
                a = ram16(0x44); c0a_lda(a);
                ind16_set(0x97, 0x18, a);
                Ret_RTL();
                return;
            }
        }
        a = ram16(0x22) + 1; SetNZ16(a);
        a++; SetNZ16(a);
        ram16_set(0x22, a);
    }
}

/* C0:DDF7  Puts cell $42's items/tiles back: TileMap = CellItems, BlastMap = 0, and the
 * graphics from the second map ($44). */
static void C0A_SubDDF7(void)
{
    Cpu *c = g_cpu;
    c0a_ldx(ram16(0x42));
    uint16_t a = PeekLong16(CellItems + c->x); c0a_lda(a);
    ram16_set(TileMap + c->x, a);
    c0a_lda(0);
    ram16_set(BlastMap + c->x, 0);
    c0a_ldx(ram16(0x44));
    a = ram16(TileGfxMap2 + c->x); c0a_lda(a);
    ram16_set(TileGfxMap + c->x, a);
    Ret_RTL();
}

/* C0:F60E  (unless mode bit 11) DMAs $340 bytes from 7F:A0C0 to VRAM $4060. */
static void C0A_SubF60E(void)
{
    Cpu *c = g_cpu;
    const uint32_t bank = (uint32_t)c->db << 16;
    uint16_t a = ram16(0xB9);
    c0a_lda(a); c0a_bitz(0x800);
    if (a & 0x800) { Ret_RTL(); return; }
    SetM8(1);
    WriteLong8(bank | 0x2116, 0x60);
    WriteLong8(bank | 0x2117, 0x40);
    WriteLong8(bank | 0x4320, 0x01);
    WriteLong8(bank | 0x4321, 0x18);
    WriteLong8(bank | 0x4322, 0xC0);
    WriteLong8(bank | 0x4323, 0xA0);
    WriteLong8(bank | 0x4324, 0x7F);
    WriteLong8(bank | 0x4325, 0x40);
    WriteLong8(bank | 0x4326, 0x03);
    WriteLong8(bank | 0x420B, 0x04);
    c0a_lda8(0x04);
    SetM8(0);
    Ret_RTL();
}

/* C0:CBF2  Looks at the four neighbouring cells (+2, -2, -$80, +$80 words) for a wall type
 * ($55 / $49 / $50); the first hit stores the direction bit ($0100 .. $0800) at [$97],
 * a marker, flags the object and returns carry set; else carry clear. */
static void C0A_SubCBF2(void)
{
    Cpu *c = g_cpu;
    static const struct { uint16_t d, v; } st[4] = {
        { 0x0002, 0x0100 }, { 0xFFFE, 0x0200 }, { 0xFF80, 0x0800 }, { 0x0080, 0x0400 } };
    uint16_t a, t, v = 0;
    c0a_ldy(0xA8);
    a = OBJ(0xA8); c0a_lda(a);
    ram16_set(0x40, a);
    int i;
    for (i = 0; i < 4; i++) {
        if (i) { a = ram16(0x40); c0a_lda(a); }
        a = c0a_add(a, st[i].d); c0a_lda(a);
        c->x = a; SetNZ16(a);
        t = PeekLong16(TileMap + c->x); c0a_lda(t);
        c0a_cmpf(t, 0x55);
        if (t == 0x55) { v = 0x0100; break; }
        c0a_cmpf(t, 0x49);
        if (t == 0x49) { v = st[i].v; break; }
        c0a_cmpf(t, 0x50);
        if (t == 0x50) { v = st[i].v; break; }
    }
    if (i == 4) { SetFlag(FC, 0); Ret_RTL(); return; }
    c0a_lda(v);
    ind16_set(0x97, 0, v);
    c0a_lda(1);
    c0a_ldy(2);
    ind16_set(0x97, 2, 1);
    c0a_lda(0xFFFF);
    c0a_ldy(4);
    ind16_set(0x97, 4, 0xFFFF);
    c0a_ldy(0xBE);
    a = OBJ(0xBE); c0a_lda(a);
    a |= 0xC000; c0a_lda(a);
    OBJ_SET(0xBE, a);
    SetFlag(FC, 1);
    Ret_RTL();
}

/* C0:2631  Script op: jump to the handler picked by bits 8-11 of the step (table at C0:2659). */
static void C0A_Sub2631(void)
{
    Cpu *c = g_cpu;
    uint16_t a = ind16(0x73, 0);
    c0a_lda(a);
    a &= 0x0F00; c0a_lda(a);
    a >>= 6; c0a_lda(a);
    SetFlag(FC, 0);
    c->x = a; SetNZ16(a);
    SetM8(1);
    uint32_t t = 0xC02659 + c->x;
    c0a_lda8(PeekLong8(t));     ram8_set(0x7F, c->a & 0xFF); c->x++;
    c0a_lda8(PeekLong8(t + 1)); ram8_set(0x80, c->a & 0xFF); c->x++;
    c0a_lda8(PeekLong8(t + 2)); ram8_set(0x81, c->a & 0xFF);
    SetM8(0);
    JumpLong(0xC0FD80);
}

/* C0:2675  Script op: jump (the step's bytes 2-4 become the step pointer $73-$75). */
static void C0A_Sub2675(void)
{
    Cpu *c = g_cpu;
    SetM8(1);
    c->y = 2; c0a_lda8(ind8(0x73, 2)); ram8_set(0x40, c->a & 0xFF);
    c->y = 3; c0a_lda8(ind8(0x73, 3)); ram8_set(0x41, c->a & 0xFF);
    c->y = 4; c0a_lda8(ind8(0x73, 4)); ram8_set(0x42, c->a & 0xFF);
    c0a_lda8(ram8(0x40)); ram8_set(0x73, c->a & 0xFF);
    c0a_lda8(ram8(0x41)); ram8_set(0x74, c->a & 0xFF);
    c0a_lda8(ram8(0x42)); ram8_set(0x75, c->a & 0xFF);
    SetM8(0);
    JumpLong(0xC024B2);
}

/* C0:8302  Type $C1 objects: when armed (+$04 bit 5 and +$B9 = 1 or bit clear) either
 * leave through C0:A675 (count +$EF zero) or count it down, mark +$B9 = $C0 and flag +$04. */
static void C0A_Sub8302(void)
{
    Cpu *c = g_cpu;
    uint16_t a;
    SetM8(1);
    c->y = 0xB4; SetNZ16(0xB4);
    c0a_lda8(ind8(0x6A, 0xB4));
    SetM8(0);
    a = c->a & 0xFF; c0a_lda(a);
    c0a_cmpf(a, 0xC1);
    if (a != 0xC1) { Ret_RTL(); return; }
    c0a_ldy(4);
    a = OBJ(4); c0a_lda(a); c0a_bitz(0x20);
    if (a & 0x20) {
        c0a_ldy(0xB9);
        SetM8(1);
        c0a_lda8(ind8(0x6A, 0xB9));
        SetM8(0);
        a = c->a & 0xFF; c0a_lda(a);
        c0a_cmpf(a, 1);
        if (a != 1) { Ret_RTL(); return; }
    }
    c0a_ldy(0xEF);
    SetM8(1);
    c0a_lda8(ind8(0x6A, 0xEF));
    SetM8(0);
    a = c->a & 0xFF; c0a_lda(a);
    if (!a) { JumpLong(0xC0A675); return; }
    c0a_ldy(0xEF);
    SetM8(1);
    c0a_lda8(ind8(0x6A, 0xEF));
    uint8_t v = (uint8_t)((c->a & 0xFF) - 1);
    c0a_lda8(v);
    ind8_set(0x6A, 0xEF, v);
    c0a_ldy(0xB9);
    c0a_lda8(0xC0);
    ind8_set(0x6A, 0xB9, 0xC0);
    SetM8(0);
    c0a_ldy(4);
    a = OBJ(4); c0a_lda(a);
    a |= 0x20; c0a_lda(a);
    OBJ_SET(4, a);
    Ret_RTL();
}

/* ---- stage-effect tile changes (C0:3Axx - 3Exx) ---- */
static uint16_t c0a_asl(uint16_t a)
{
    SetFlag(FC, a >> 15);
    a = (uint16_t)(a << 1);
    c0a_lda(a);
    return a;
}

/* C0:3E78  Carry set when the item in the cell $7E5CEA is $C1. */
static void C0A_Sub3E78(void)
{
    Cpu *c = g_cpu;
    uint16_t a = ram16(0x7E5CEA);
    c0a_lda(a);
    c->x = a; SetNZ16(a);
    a = PeekLong16(CellItems + c->x); c0a_lda(a);
    c0a_cmpf(a, 0xC1);
    SetFlag(FC, a == 0xC1);
    Ret_RTL();
}

/* C0:3E8A  When the cell $7E5CEA shows tile $44 and the graphics cell $7E5CE8 is $020A:
 * C0:EE71. */
static void C0A_Sub3E8A(void)
{
    Cpu *c = g_cpu;
    uint16_t a = ram16(0x7E5CEA);
    c0a_lda(a);
    c->x = a; SetNZ16(a);
    ram16_set(0x7E5C0E, a);
    a = PeekLong16(TileMap + c->x); c0a_lda(a);
    c0a_cmpf(a, 0x44);
    if (a != 0x44) { Ret_RTL(); return; }
    a = ram16(0x7E5CE8); c0a_lda(a);
    c->x = a; SetNZ16(a);
    ram16_set(0x7E5C10, a);
    a = ram16(TileGfxMap + c->x); c0a_lda(a);
    a &= 0x03FF; c0a_lda(a);
    c0a_cmpf(a, 0x020A);
    if (a != 0x020A) { Ret_RTL(); return; }
    CallLong(0xC0EE71);
    Ret_RTL();
}

/* C0:804C  Runs PlayerApplyInput for the object unless its bit is set in $7E5C8C. */
static void C0A_Sub804C(void)
{
    Cpu *c = g_cpu;
    uint16_t a = ram16(0x6A);
    c0a_lda(a);
    SetM8(1);
    c->a = (uint16_t)(c->a << 8 | c->a >> 8);
    SetNZ8(c->a & 0xFF);
    SetM8(0);
    a = c->a & 0x0F; c0a_lda(a);
    a = c0a_asl(a);
    c->x = a; SetNZ16(a);
    a = PeekLong16(0xC5E8D9 + c->x); c0a_lda(a);
    a &= ram16(0x7E5C8C); c0a_lda(a);
    if (a) { Ret_RTL(); return; }
    CallLong(0xC0C2CE);
    Ret_RTL();
}

/* C0:3C38  One falling-block entry: the graphics word from the table at C3:12DC (+$5CF0)
 * to TileGfxMap, and the tile / blast marker to the cell (unless the item is $C1). */
static void C0A_Sub3C38(void)
{
    Cpu *c = g_cpu;
    uint16_t a = ind16(0x88, 0);
    c0a_lda(a);
    a = c0a_asl(a);
    c->x = a; SetNZ16(a);
    a = PeekLong16(0xC312DC + c->x); c0a_lda(a);
    a &= 0xE3FF; c0a_lda(a);
    a |= ram16(0x7E5CF0); c0a_lda(a);
    ram16_set(0x50, a);
    a = ram16(0x88) + 1; SetNZ16(a); ram16_set(0x88, a);
    a++; SetNZ16(a); ram16_set(0x88, a);
    CallLong(0xC03E78);
    if (GetFlag(FC)) { Ret_RTL(); return; }
    a = ram16(0x7E5CE8); c0a_lda(a);
    c->x = a; SetNZ16(a);
    a = ram16(0x50); c0a_lda(a);
    ram16_set(TileGfxMap + c->x, a);
    c0a_ldy(0xFFFF);
    ram16_set(0x5E, a);
    c0a_ldy(1);
    uint16_t m = ram16(0x7E5CE2); c0a_lda(m);
    c0a_cmpf(m, 0x0A);
    if (m == 0x0A) {
        c0a_ldy(0x0E);
        ram16_set(0x5E, 0);
    }
    a = ram16(0x7E5CEA); c0a_lda(a);
    c->x = a; SetNZ16(a);
    c->a = c->y; SetNZ16(c->a);
    ram16_set(TileMap + c->x, c->a);
    a = ram16(0x5E); c0a_lda(a);
    ram16_set(BlastMap + c->x, a);
    Ret_RTL();
}

/* C0:3AD0  Walks the cell list C5:E64E (4 bytes per entry: graphics cell, tile cell; a
 * negative first word ends it) with the entry table at C3:3029 (indexed by $7E5CE2). */
static void c0a_3AD0_core(uint32_t idx, uint32_t tab_a, uint32_t tab_b, uint32_t second)
{
    Cpu *c = g_cpu;
    uint16_t a = ram16(idx);
    c0a_lda(a);
    a = c0a_asl(a);
    a = c0a_asl(a);
    c->x = a; SetNZ16(a);
    SetM8(1);
    uint32_t t = tab_a + c->x;
    c0a_lda8(PeekLong8(t));     ram8_set(0x88, c->a & 0xFF); c->x++;
    c0a_lda8(PeekLong8(t + 1)); ram8_set(0x89, c->a & 0xFF); c->x++;
    c0a_lda8(PeekLong8(t + 2)); ram8_set(0x8A, c->a & 0xFF);
    SetM8(0);
    c0a_lda(0);
    ram16_set(0x7E5CE6, 0);
    for (;;) {
        a = ram16(0x7E5CE6); c0a_lda(a);
        c->x = a; SetNZ16(a);
        a = PeekLong16(tab_b + c->x); c0a_lda(a);
        ram16_set(0x7E5CE8, a);
        c->x += 2; SetNZ16(c->x);
        a = PeekLong16(tab_b + c->x); c0a_lda(a);
        ram16_set(0x7E5CEA, a);
        a = ram16(0x7E5CE6); c0a_lda(a);
        a = c0a_add(a, 4); c0a_lda(a);
        ram16_set(0x7E5CE6, a);
        a = ram16(0x7E5CE8); c0a_lda(a);
        if (a & 0x8000) { Ret_RTL(); return; }
        CallLong(0xC03E8A);
        CallLong(second);
    }
}
static void C0A_Sub3AD0(void) { c0a_3AD0_core(0x7E5CE2, 0xC33029, 0xC5E64E, 0xC03C38); }
static void C0A_Sub3B2A(void) { c0a_3AD0_core(0x7E5CE2, 0xC33055, 0xC5E674, 0xC03C38); }
static void C0A_Sub3B84(void) { c0a_3AD0_core(0x7E5CE2, 0xC33081, 0xC5E6B0, 0xC03C38); }
static void C0A_Sub3BDE(void) { c0a_3AD0_core(0x7E5CE2, 0xC330AD, 0xC5E69A, 0xC03C38); }

/* C0:3A92  Every third frame advances the stage effect ($7E5CE2: 0-9, then $FFFF = done)
 * through the four cell lists. */
static void C0A_Sub3A92(void)
{
    uint16_t a = ram16(0x7E5CE2);
    c0a_lda(a);
    if (a & 0x8000) { Ret_RTL(); return; }
    a = ram16(0x7E5CE4); c0a_lda(a);
    if (a) {
        a--; c0a_lda(a);
        if (a) { ram16_set(0x7E5CE4, a); Ret_RTL(); return; }
    }
    c0a_lda(3);
    ram16_set(0x7E5CE4, 3);
    CallLong(0xC03AD0);
    CallLong(0xC03B2A);
    CallLong(0xC03B84);
    CallLong(0xC03BDE);
    a = ram16(0x7E5CE2); c0a_lda(a);
    a++; c0a_lda(a);
    c0a_cmpf(a, 0x0B);
    if (a == 0x0B) { a = 0xFFFF; c0a_lda(a); }
    ram16_set(0x7E5CE2, a);
    Ret_RTL();
}

/* C0:CCE6  Starts a pushed object's bump: when +$52 bit 1 is clear and the cell is not
 * $0E, sets +$6E bit 7, clears +$0E bit 10 and zeroes +$D8 (if +$FE is 0). */
static void C0A_SubCCE6(void)
{
    Cpu *c = g_cpu;
    c0a_ldy(0x52);
    uint16_t a = OBJ(0x52);
    c0a_lda(a); c0a_bitz(2);
    if (a & 2) { Ret_RTL(); return; }
    c0a_ldy(0xA8);
    a = OBJ(0xA8); c0a_lda(a);
    c->x = a; SetNZ16(a);
    a = PeekLong16(TileMap + c->x); c0a_lda(a);
    c0a_cmpf(a, 0x0E);
    if (a == 0x0E) { Ret_RTL(); return; }
    c0a_ldy(0x6E);
    a = OBJ(0x6E); c0a_lda(a);
    a |= 0x80; c0a_lda(a);
    OBJ_SET(0x6E, a);
    c0a_ldy(0x0E);
    a = OBJ(0x0E); c0a_lda(a);
    a &= 0xFBFF; c0a_lda(a);
    OBJ_SET(0x0E, a);
    c0a_ldy(0xFE);
    SetM8(1);
    c0a_lda8(ind8(0x6A, 0xFE));
    SetM8(0);
    a = c->a & 0xFF; c0a_lda(a);
    if (a) { Ret_RTL(); return; }
    c0a_ldy(0xD8);
    c0a_lda(0);
    OBJ_SET(0xD8, 0);
    Ret_RTL();
}

/* C0:E318 / E355 / E394 / E3E7  Clear the blast-map cells of the first ($82)+7 + 1 entries
 * of the 6-byte list at $82 + off (to the $FFFF end marker); E355 and E394 also keep the
 * last cell in $5E, E3E7 also stops at a cell >= $2000. */
static void c0a_blast_clear(uint16_t off, int keep5e, int limit)
{
    Cpu *c = g_cpu;
    uint16_t a;
    c0a_ldy(7);
    ram16_set(0x4E, 0);
    SetM8(1);
    c0a_lda8(ind8(0x82, 7));
    uint8_t v = (uint8_t)((c->a & 0xFF) + 1);
    c0a_lda8(v);
    ram8_set(0x4E, v);
    c0a_lda8(ram8(0x84));
    ram8_set(0x72, c->a & 0xFF);
    SetM8(0);
    a = ram16(0x82); c0a_lda(a);
    a = c0a_add(a, off); c0a_lda(a);
    ram16_set(0x70, a);
    for (;;) {
        if (limit) {
            c0a_ldy(2);
            a = ind16(0x70, 2); c0a_lda(a);
            c0a_cmpf(a, 0x2000);
            if (a >= 0x2000) break;
        }
        a = ind16(0x70, 0); c0a_lda(a);
        c0a_cmpf(a, 0xFFFF);
        if (a == 0xFFFF) break;
        c0a_ldy(2);
        a = ind16(0x70, 2); c0a_lda(a);
        if (keep5e) ram16_set(0x5E, a);
        c->x = a; SetNZ16(a);
        c0a_lda(0);
        ram16_set(BlastMap + c->x, 0);
        uint16_t n = ram16(0x4E) - 1; SetNZ16(n);
        ram16_set(0x4E, n);
        if (!n) break;
        a = ram16(0x70); c0a_lda(a);
        a = c0a_add(a, 6); c0a_lda(a);
        ram16_set(0x70, a);
    }
    Ret_RTL();
}
static void C0A_SubE318(void) { c0a_blast_clear(0xC4, 0, 0); }
static void C0A_SubE355(void) { c0a_blast_clear(0x88, 1, 0); }
static void C0A_SubE394(void) { c0a_blast_clear(0x4C, 1, 0); }
static void C0A_SubE3E7(void) { c0a_blast_clear(0x10, 0, 1); }

/* C0:E3D3  Clears the blast-map cell at [$82]+$0A. */
static void C0A_SubE3D3(void)
{
    Cpu *c = g_cpu;
    c0a_ldy(2);
    uint16_t a = ind16(0x82, 2); c0a_lda(a);
    c->x = a; SetNZ16(a);
    c0a_ldy(0x0A);
    a = ind16(0x82, 0x0A); c0a_lda(a);
    c->x = a; SetNZ16(a);
    c0a_lda(0);
    ram16_set(BlastMap + c->x, 0);
    Ret_RTL();
}

/* ---- per-player setup (C0:80EC - 821B) ---- */
static void c0a_set_obj_ptr(int n)
{
    SetM8(1);
    c0a_lda8(0x00); ram8_set(0x6A, 0x00);
    c0a_lda8(0x80 + n); ram8_set(0x6B, 0x80 + n);
    c0a_lda8(0x7E); ram8_set(0x6C, 0x7E);
    SetM8(0);
}

/* C0:80EC / 8128 / 8164 / 81A0  Player n: object pointer, speed pick, zero the speeds. */
static void c0a_player_reset(int n)
{
    uint32_t o = 0x7E8000 + 0x100 * n;
    uint32_t g = 0x7E3FA8 + 0x20 * n;
    c0a_set_obj_ptr(n);
    CallLong(0xC0C290);
    c0a_lda(0);
    ram16_set(o + 0x14, 0); ram16_set(o + 0x16, 0);
    ram16_set(o + 0x1C, 0); ram16_set(o + 0x1E, 0);
    ram16_set(o + 0xCA, 0);
    for (int i = 0; i < 4; i++) ram16_set(g + 2 * i, 0);
    Ret_RTL();
}
static void C0A_Sub80EC(void) { c0a_player_reset(0); }
static void C0A_Sub8128(void) { c0a_player_reset(1); }
static void C0A_Sub8164(void) { c0a_player_reset(2); }
static void C0A_Sub81A0(void) { c0a_player_reset(3); }

/* C0:81DC / 81F1 / 8206 / 821B  Player n: object pointer, then C0:804C. */
static void c0a_player_input(int n)
{
    c0a_set_obj_ptr(n);
    CallLong(0xC0804C);
    Ret_RTL();
}
static void C0A_Sub81DC(void) { c0a_player_input(0); }
static void C0A_Sub81F1(void) { c0a_player_input(1); }
static void C0A_Sub8206(void) { c0a_player_input(2); }
static void C0A_Sub821B(void) { c0a_player_input(3); }

/* ---- direction scans of the moving object (C0:D0E7 - D441) ---- */

/* Walks the cells from the object's one by DELTA (words) until tile HIT (result:
 * distance | BIT) or a wall (tile $43 / bit 7; for -$80 also leaving the map): $FFFF. */
static void c0a_scan(uint16_t delta, uint16_t hit, uint32_t out, uint16_t bit, int limit)
{
    Cpu *c = g_cpu;
    uint16_t a;
    c0a_ldy(0xA8);
    a = OBJ(0xA8); c0a_lda(a);
    ram16_set(0x5E, a);
    c0a_lda(0);
    ram16_set(0x5C, 0);
    for (;;) {
        a = ram16(0x5E); c0a_lda(a);
        a = c0a_add(a, delta); c0a_lda(a);
        if (limit) {
            c0a_cmpf(a, 0x2000);
            if (a >= 0x2000) goto fail;
        }
        ram16_set(0x5E, a);
        c->x = a; SetNZ16(a);
        a = PeekLong16(TileMap + c->x); c0a_lda(a);
        c0a_cmpf(a, hit);
        if (a == hit) {
            a = ram16(0x5C); c0a_lda(a);
            a |= bit; c0a_lda(a);
            ram16_set(out, a);
            Ret_RTL();
            return;
        }
        c0a_cmpf(a, 0x43);
        if (a == 0x43) goto fail;
        c0a_bitz(0x80);
        if (a & 0x80) goto fail;
        a = ram16(0x5C) + 1; SetNZ16(a);
        ram16_set(0x5C, a);
    }
fail:
    c0a_lda(0xFFFF);
    ram16_set(out, 0xFFFF);
    Ret_RTL();
}
static void C0A_SubD344(void) { c0a_scan(0x0002, 0xC2, 0x7E5DD4, 0x0100, 0); }
static void C0A_SubD382(void) { c0a_scan(0xFFFE, 0xC2, 0x7E5DD2, 0x0200, 0); }
static void C0A_SubD3C0(void) { c0a_scan(0xFF80, 0xC2, 0x7E5DD0, 0x0800, 1); }
static void C0A_SubD403(void) { c0a_scan(0x0080, 0xC2, 0x7E5DCE, 0x0400, 0); }
static void C0A_SubD13D(void) { c0a_scan(0x0002, 0x44, 0x7E5DD4, 0x0100, 0); }
static void C0A_SubD17B(void) { c0a_scan(0xFFFE, 0x44, 0x7E5DD2, 0x0200, 0); }
static void C0A_SubD1B9(void) { c0a_scan(0xFF80, 0x44, 0x7E5DD0, 0x0800, 1); }
static void C0A_SubD1FC(void) { c0a_scan(0x0080, 0x44, 0x7E5DCE, 0x0400, 0); }

/* The result slots in the order the pickers test them. */
static const struct { uint32_t addr; uint16_t bit; } c0a_dirslot[4] = {
    { 0x7E5DCE, 0x0400 }, { 0x7E5DD0, 0x0800 }, { 0x7E5DD2, 0x0200 }, { 0x7E5DD4, 0x0100 } };

/* C0:D23A  The first scan result that is not $FFFF: [$97] = its direction, [$97]+2 = its
 * distance + 1; then the object is parked ($BE = $8000, +$DC = 0, [$97]+4 = $FFFF). */
static void C0A_SubD23A(void)
{
    uint16_t a;
    int i;
    for (i = 0; i < 4; i++) {
        a = ram16(c0a_dirslot[i].addr); c0a_lda(a);
        if (a & 0x8000) continue;
        c0a_lda(c0a_dirslot[i].bit);
        ind16_set(0x97, 0, c0a_dirslot[i].bit);
        c0a_ldy(2);
        a = ram16(c0a_dirslot[i].addr); c0a_lda(a);
        a &= 0xFF; c0a_lda(a);
        a++; c0a_lda(a);
        ind16_set(0x97, 2, a);
        break;
    }
    if (i == 4) { Ret_RTL(); return; }
    c0a_ldy(0xBE);
    c0a_lda(0x8000);
    OBJ_SET(0xBE, 0x8000);
    c0a_ldy(0xDC);
    c0a_lda(0);
    OBJ_SET(0xDC, 0);
    c0a_ldy(4);
    c0a_lda(0xFFFF);
    ind16_set(0x97, 4, 0xFFFF);
    Ret_RTL();
}

/* C0:D2BC  Like D23A but a zero distance is skipped (return) and the park step does not
 * write [$97]+4. */
static void C0A_SubD2BC(void)
{
    uint16_t a;
    int i;
    for (i = 0; i < 4; i++) {
        a = ram16(c0a_dirslot[i].addr); c0a_lda(a);
        if (a & 0x8000) continue;
        c0a_lda(c0a_dirslot[i].bit);
        ind16_set(0x97, 0, c0a_dirslot[i].bit);
        a = ram16(c0a_dirslot[i].addr); c0a_lda(a);
        a &= 0xFF; c0a_lda(a);
        if (!a) { Ret_RTL(); return; }
        a++; c0a_lda(a);
        c0a_ldy(2);
        ind16_set(0x97, 2, a);
        break;
    }
    if (i == 4) { Ret_RTL(); return; }
    c0a_ldy(0xBE);
    c0a_lda(0x8000);
    OBJ_SET(0xBE, 0x8000);
    c0a_ldy(0xDC);
    c0a_lda(0);
    OBJ_SET(0xDC, 0);
    c0a_ldy(4);
    c0a_lda(0xFFFF);
    Ret_RTL();
}

/* C0:D112 / D0E7  Every 4th frame (phase 3 / 2), when the object is not negative: refresh
 * the path pointer and run the scans (D112: to the $C2 cells, D0E7: to the $44 cells). */
static void c0a_scan_all(uint16_t phase, const uint32_t *calls, int n)
{
    uint16_t a = ram16(0x32);
    c0a_lda(a);
    a &= 3; c0a_lda(a);
    c0a_cmpf(a, phase);
    if (a != phase) { Ret_RTL(); return; }
    c0a_ldy(0xBE);
    a = OBJ(0xBE); c0a_lda(a);
    if (a & 0x8000) { Ret_RTL(); return; }
    CallLong(0xC0D504);
    for (int i = 0; i < n; i++) CallLong(calls[i]);
    Ret_RTL();
}
static void C0A_SubD112(void)
{
    static const uint32_t cl[5] = { 0xC0D344, 0xC0D382, 0xC0D3C0, 0xC0D403, 0xC0D2BC };
    c0a_scan_all(3, cl, 5);
}
static void C0A_SubD0E7(void)
{
    static const uint32_t cl[5] = { 0xC0D13D, 0xC0D17B, 0xC0D1B9, 0xC0D1FC, 0xC0D23A };
    c0a_scan_all(2, cl, 5);
}

/* C0:5A59  Clears +$02 bit 10 unless the object stands on tile $11. */
static void C0A_Sub5A59(void)
{
    Cpu *c = g_cpu;
    c0a_ldy(0xA8);
    uint16_t a = OBJ(0xA8); c0a_lda(a);
    c->x = a; SetNZ16(a);
    a = PeekLong16(TileMap + c->x); c0a_lda(a);
    c0a_cmpf(a, 0x11);
    if (a == 0x11) { Ret_RTL(); return; }
    c0a_ldy(2);
    a = OBJ(2); c0a_lda(a);
    a &= 0xFBFF; c0a_lda(a);
    OBJ_SET(2, a);
    Ret_RTL();
}

/* C0:AF7F / AF97 / AF76  Zero the object's speed words (+$14 +$16 +$24 +$26) / (+$1C +$1E
 * +$2C +$2E) / both. */
static void c0a_zero4(uint16_t o0, uint16_t o1, uint16_t o2, uint16_t o3)
{
    c0a_lda(0);
    c0a_ldy(o0); OBJ_SET(o0, 0);
    c0a_ldy(o1); OBJ_SET(o1, 0);
    c0a_ldy(o2); OBJ_SET(o2, 0);
    c0a_ldy(o3); OBJ_SET(o3, 0);
    Ret_RTL();
}
static void C0A_SubAF7F(void) { c0a_zero4(0x14, 0x16, 0x24, 0x26); }
static void C0A_SubAF97(void) { c0a_zero4(0x1C, 0x1E, 0x2C, 0x2E); }
static void C0A_SubAF76(void) { CallLong(0xC0AF7F); CallLong(0xC0AF97); Ret_RTL(); }

/* C0:C628  +$6E bit 14 set, +$0E bit 8 cleared. */
static void C0A_SubC628(void)
{
    c0a_ldy(0x6E);
    uint16_t a = OBJ(0x6E); c0a_lda(a);
    a |= 0x4000; c0a_lda(a);
    OBJ_SET(0x6E, a);
    c0a_ldy(0x0E);
    a = OBJ(0x0E); c0a_lda(a);
    a &= 0xFEFF; c0a_lda(a);
    OBJ_SET(0x0E, a);
    Ret_RTL();
}

/* C0:C66E  The four player-proximity checks of the pushed object. */
static void C0A_SubC66E(void)
{
    CallLong(0xC0C67F);
    CallLong(0xC0C6F0);
    CallLong(0xC0C761);
    CallLong(0xC0C7D2);
    Ret_RTL();
}

/* C0:C63D  Counts +$D6 up to the limit for +$D2 (table C1:CDF0); when reached: C0:C66E,
 * keep only the direction bits of +$6E and reset the counter. */
static void C0A_SubC63D(void)
{
    Cpu *c = g_cpu;
    c0a_ldy(0xD6);
    uint16_t a = OBJ(0xD6); c0a_lda(a);
    a++; c0a_lda(a);
    OBJ_SET(0xD6, a);
    c0a_ldy(0xD2);
    a = OBJ(0xD2); c0a_lda(a);
    a = c0a_asl(a);
    c->x = a; SetNZ16(a);
    a = PeekLong16(0xC1CDF0 + c->x); c0a_lda(a);
    c0a_ldy(0xD6);
    c0a_cmpf(a, OBJ(0xD6));
    if (a >= OBJ(0xD6)) { Ret_RTL(); return; }
    CallLong(0xC0C66E);
    c0a_ldy(0x6E);
    a = OBJ(0x6E); c0a_lda(a);
    a &= 0x0F00; c0a_lda(a);
    OBJ_SET(0x6E, a);
    c0a_ldy(0xD6);
    c0a_lda(0);
    OBJ_SET(0xD6, 0);
    Ret_RTL();
}

/* C0:D4BB  Picks one of eight neighbour cells at random ($7E0400): a wall (bit 7) there
 * stops the object (carry set, [$97] = 0 / $10 / $FFFF), else carry clear. */
static void C0A_SubD4BB(void)
{
    Cpu *c = g_cpu;
    uint16_t a = ram16(0x0400); c0a_lda(a);
    a &= 0x1E; c0a_lda(a);
    c->x = a; SetNZ16(a);
    a = PeekLong16(0xC1CE34 + c->x); c0a_lda(a);
    c0a_ldy(0xA8);
    a = c0a_add(a, OBJ(0xA8)); c0a_lda(a);
    c->x = a; SetNZ16(a);
    a = PeekLong16(TileMap + c->x); c0a_lda(a); c0a_bitz(0x80);
    if (!(a & 0x80)) { SetFlag(FC, 0); Ret_RTL(); return; }
    c0a_ldy(0x6E);
    a = OBJ(0x6E); c0a_lda(a);
    a &= 0xF0FF; c0a_lda(a);
    OBJ_SET(0x6E, a);
    c0a_ldy(0xBE);
    a = OBJ(0xBE); c0a_lda(a);
    a &= 0x3FFF; c0a_lda(a);
    OBJ_SET(0xBE, a);
    c0a_lda(0);
    ind16_set(0x97, 0, 0);
    c0a_ldy(2);
    c0a_lda(0x10);
    ind16_set(0x97, 2, 0x10);
    c0a_ldy(4);
    c0a_lda(0xFFFF);
    ind16_set(0x97, 4, 0xFFFF);
    SetFlag(FC, 1);
    Ret_RTL();
}

/* C0:3E2B  The second falling-block variant (graphics bits from $7E5CEE, marker word
 * $FFFF, state in $7E5CDE); like C0:3C38. */
static void C0A_Sub3E2B(void)
{
    Cpu *c = g_cpu;
    uint16_t a = ind16(0x88, 0);
    c0a_lda(a);
    a = c0a_asl(a);
    c->x = a; SetNZ16(a);
    a = PeekLong16(0xC312DC + c->x); c0a_lda(a);
    a &= 0xE3FF; c0a_lda(a);
    a |= ram16(0x7E5CEE); c0a_lda(a);
    ram16_set(0x50, a);
    a = ram16(0x88) + 1; SetNZ16(a); ram16_set(0x88, a);
    a++; SetNZ16(a); ram16_set(0x88, a);
    CallLong(0xC03E78);
    if (GetFlag(FC)) { Ret_RTL(); return; }
    a = ram16(0x7E5CE8); c0a_lda(a);
    c->x = a; SetNZ16(a);
    a = ram16(0x50); c0a_lda(a);
    ram16_set(TileGfxMap + c->x, a);
    c0a_ldy(0xFFFF);
    ram16_set(0x5E, 0xFFFF);
    c0a_ldy(1);
    uint16_t m = ram16(0x7E5CDE); c0a_lda(m);
    c0a_cmpf(m, 0x0A);
    if (m == 0x0A) {
        c0a_ldy(0x0E);
        ram16_set(0x5E, 0);
    }
    a = ram16(0x7E5CEA); c0a_lda(a);
    c->x = a; SetNZ16(a);
    c->a = c->y; SetNZ16(c->a);
    ram16_set(TileMap + c->x, c->a);
    a = ram16(0x5E); c0a_lda(a);
    ram16_set(BlastMap + c->x, a);
    Ret_RTL();
}

static void C0A_Sub3DD1(void) { c0a_3AD0_core(0x7E5CDE, 0xC32F79, 0xC5E596, 0xC03E2B); }
static void C0A_Sub3CC3(void) { c0a_3AD0_core(0x7E5CDE, 0xC32FA5, 0xC5E5CC, 0xC03E2B); }
static void C0A_Sub3D1D(void) { c0a_3AD0_core(0x7E5CDE, 0xC32FD1, 0xC5E628, 0xC03E2B); }
static void C0A_Sub3D77(void) { c0a_3AD0_core(0x7E5CDE, 0xC32FFD, 0xC5E602, 0xC03E2B); }

/* C0:3C85  The same stepper as C0:3A92 for the second effect ($7E5CDE / $7E5CE0). */
static void C0A_Sub3C85(void)
{
    uint16_t a = ram16(0x7E5CDE);
    c0a_lda(a);
    if (a & 0x8000) { Ret_RTL(); return; }
    a = ram16(0x7E5CE0); c0a_lda(a);
    if (a) {
        a--; c0a_lda(a);
        if (a) { ram16_set(0x7E5CE0, a); Ret_RTL(); return; }
    }
    c0a_lda(3);
    ram16_set(0x7E5CE0, 3);
    CallLong(0xC03DD1);
    CallLong(0xC03CC3);
    CallLong(0xC03D1D);
    CallLong(0xC03D77);
    a = ram16(0x7E5CDE); c0a_lda(a);
    a++; c0a_lda(a);
    c0a_cmpf(a, 0x0B);
    if (a == 0x0B) { a = 0xFFFF; c0a_lda(a); }
    ram16_set(0x7E5CDE, a);
    Ret_RTL();
}

/* C0:3A89  Both stage effects. */
static void C0A_Sub3A89(void)
{
    CallLong(0xC03C85);
    CallLong(0xC03A92);
    Ret_RTL();
}

/* C0:D441  Every 4th frame (not phase 0), when the object is not negative: picks random
 * neighbours until D4BB finds a wall; writes the direction words at [$97]. */
static void C0A_SubD441(void)
{
    Cpu *c = g_cpu;
    uint16_t a = ram16(0x32);
    c0a_lda(a);
    a &= 3; c0a_lda(a);
    if (!a) { Ret_RTL(); return; }
    c0a_ldy(0xBE);
    a = OBJ(0xBE); c0a_lda(a);
    if (a & 0x8000) { Ret_RTL(); return; }
    CallLong(0xC0D504);
    c0a_ldy(0);
    c0a_lda(1);
    ram16_set(0x5E, 1);
    for (;;) {
        CallLong(0xC00CAA);
        CallLong(0xC0D4BB);
        if (GetFlag(FC)) break;
        a = ram16(0x0400); c0a_lda(a);
        a &= 0x1E; c0a_lda(a);
        c->x = a; SetNZ16(a);
        a = PeekLong16(0xC1CE14 + c->x); c0a_lda(a);
        ind16_set(0x97, 0, a);
        a = ram16(0x97) + 1; SetNZ16(a); ram16_set(0x97, a);
        a++; SetNZ16(a); ram16_set(0x97, a);
        a = ram16(0x1A); c0a_lda(a);
        c0a_cmpf(a, 5);
        uint32_t tab = (a == 5) ? 0xC1CE74 : 0xC1CE54;
        a = ram16(0x0402); c0a_lda(a);
        a &= 0x1E; c0a_lda(a);
        c->x = a; SetNZ16(a);
        a = PeekLong16(tab + c->x); c0a_lda(a);
        ind16_set(0x97, 0, a);
        a = ram16(0x97) + 1; SetNZ16(a); ram16_set(0x97, a);
        a++; SetNZ16(a); ram16_set(0x97, a);
        c0a_lda(0xFFFF);
        ind16_set(0x97, 0, 0xFFFF);
        a = ram16(0x5E) - 1; SetNZ16(a);
        ram16_set(0x5E, a);
        if (!a) break;
    }
    c0a_ldy(0xBE);
    a = OBJ(0xBE); c0a_lda(a);
    a |= 0x8000; c0a_lda(a);
    OBJ_SET(0xBE, a);
    c0a_ldy(0xDC);
    c0a_lda(0);
    OBJ_SET(0xDC, 0);
    Ret_RTL();
}

/* C0:8974  Bomb-carrying / thrown object update (object $6A, bomb object $7C in bank $7F).
 * Written as a straight transcription with gotos so that every exit leaves the exact CPU
 * state. */
static void c0a_cmp8(uint8_t a, uint8_t b) { SetFlag(FC, a >= b); SetNZ8((uint8_t)(a - b)); }

static void C0A_Sub8974(void)
{
    Cpu *c = g_cpu;
    uint16_t a;
    c0a_ldy(0xA8); a = OBJ(0xA8); c0a_lda(a);
    c->x = a; SetNZ16(a);
    a = PeekLong16(TileMap + c->x); c0a_lda(a);
    ram16_set(0x7E5C7E, a);
    c0a_ldy(0x40); a = OBJ(0x40); c0a_lda(a);
    ram16_set(0x7C, a);
    SetM8(1);
    c0a_lda8(0x7F);
    ram8_set(0x7E, 0x7F);
    SetM8(0);
    c0a_ldy(2); a = OBJ(2); c0a_lda(a); c0a_bitz(0x2000);
    if (a & 0x2000) { CallLong(0xC13E86); Ret_RTL(); return; }
    a = ram16(0x32); c0a_lda(a); c0a_bitz(1);
    if (a & 1) {
        a = ram16(0xB9); c0a_lda(a); c0a_bitz(0x4000);
        if (!(a & 0x4000)) {
            SetM8(1);
            uint8_t v = ind8(0x7C, 0); c0a_lda8(v);
            SetFlag(FZ, !(v & 1));
            int skip = 0;
            if (v & 1) {
                c0a_ldy(4); v = ind8(0x7C, 4); c0a_lda8(v);
                c0a_cmp8(v, 4);
                if (v >= 4) skip = 1;
            }
            if (!skip) {
                c0a_ldy(4); v = ind8(0x7C, 4); c0a_lda8(v);
                c0a_cmp8(v, 1);
                if (v != 1) {
                    v = (uint8_t)(v - 1); c0a_lda8(v);
                    ind8_set(0x7C, 4, v);
                }
            }
        }
    }
    /* 89CB */
    SetM8(0);
    c0a_ldy(0x52); a = OBJ(0x52); c0a_lda(a); c0a_bitz(0x10);
    if (a & 0x10) goto L8AFB;
    c0a_bitz(0x20);
    if (a & 0x20) goto L8A01;
    c0a_ldy(2); a = OBJ(2); c0a_lda(a); c0a_bitz(0x200);
    if (!(a & 0x200)) { Ret_RTL(); return; }
    a = ram16(0xB9); c0a_lda(a);
    if (a & 0x8000) {
        CallLong(0xC087FC);
    } else {
        CallLong(0xC13288);
    }
    if (!GetFlag(FC)) { Ret_RTL(); return; }
    JumpLong(0xC08BDA); return;

L8A01:
    c0a_ldy(2); a = OBJ(2); c0a_lda(a); c0a_bitz(0x400);
    if (a & 0x400) { Ret_RTL(); return; }
    c0a_ldy(0xA8); a = OBJ(0xA8); c0a_lda(a);
    ram16_set(0x7E5C0E, a);
    c->x = a; SetNZ16(a);
    a = PeekLong16(TileMap + c->x); c0a_lda(a);
    a &= 0x3F; c0a_lda(a);
    c0a_cmpf(a, 1);
    if (a == 1) {
        SetM8(1);
        c0a_ldy(4); c0a_lda8(1);
        ind8_set(0x7C, 4, 1);
        SetM8(0);
        JumpLong(0xC08BDA); return;
    }
    c0a_cmpf(a, 4);
    if (a == 4) {
        c0a_ldy(0xAA); a = OBJ(0xAA); c0a_lda(a);
        ram16_set(0x7E5C10, a);
        c->x = a; SetNZ16(a);
        a = PeekLong16(TileGfxMap + c->x); c0a_lda(a);
        c0a_cmpf(a, 0x160A);
        if (a == 0x160A) {
            a = ram16(0x7C); c0a_lda(a);
            ram16_set(0x7E5C86, a);
            SetM8(1);
            c0a_lda8(ram8(0x7E));
            ram8_set(0x7E5C88, ram8(0x7E));
            SetM8(0);
            CallLong(0xC0EE71);
            a = ram16(0x7E5C86); c0a_lda(a);
            ram16_set(0x7C, a);
            SetM8(1);
            c0a_lda8(ram8(0x7E5C88));
            ram8_set(0x7E, ram8(0x7E5C88));
            SetM8(0);
        } else {
            c0a_ldy(0xA8); a = OBJ(0xA8); c0a_lda(a);
            ram16_set(0x42, a);
            c0a_ldy(0xAA); a = OBJ(0xAA); c0a_lda(a);
            ram16_set(0x44, a);
            CallLong(0xC0DDF7);
        }
    }
    /* 8A80 */
    a = ind16(0x7C, 0); c0a_lda(a); c0a_bitz(0x80);
    {
        int to8A8C = (a & 0x80) != 0;
        if (!to8A8C) { c0a_bitz(1); if (!(a & 1)) to8A8C = 1; }
        if (to8A8C) {
            SetM8(1);
            c0a_ldy(4); c0a_lda8(ind8(0x7C, 4));
            SetM8(0);
            a = c->a & 0xFF; c0a_lda(a);
            c0a_cmpf(a, 1);
            if (a == 1) { JumpLong(0xC08BDA); return; }
        }
    }
    CallLong(0xC08537);
    if (GetFlag(FC)) goto L8ABC;
L8AA6:
    c0a_ldy(0x42);
    SetM8(1); c0a_lda8(ind8(0x6A, 0x42)); SetM8(0);
    a = c->a; c0a_bitz(8);
    if (a & 8) goto L8AB4;
    JumpLong(0xC08BDA); return;
L8AB4:
    CallLong(0xC08613); Ret_RTL(); return;
L8ABC:
    CallLong(0xC0895F);
    if (GetFlag(FC)) goto L8AF6;
    a = ram16(0x54); c0a_lda(a);
    c->x = a; SetNZ16(a);
    a = PeekLong16(TileMap + c->x); c0a_lda(a);
    a &= 0xFF; c0a_lda(a);
    c0a_bitz(0x40);
    if (!(a & 0x40)) goto L8AF6;
    c0a_cmpf(a, 0x44); if (a == 0x44) goto L8AF6;
    c0a_cmpf(a, 0x50); if (a == 0x50) goto L8AF6;
    c0a_cmpf(a, 0xC0); if (a == 0xC0) goto L8AB4;
    c0a_ldy(0xA8); a = OBJ(0xA8); c0a_lda(a);
    c->x = a; SetNZ16(a);
    a = PeekLong16(TileMap + c->x); c0a_lda(a);
    c0a_cmpf(a, 0x43);
    if (a != 0x43) goto L8AA6;
    CallLong(0xC10000); Ret_RTL(); return;
L8AF6:
    CallLong(0xC10F81); Ret_RTL(); return;

L8AFB:
    SetM8(1);
    c0a_ldy(0x43); c0a_lda8(ind8(0x6A, 0x43)); ram8_set(0x73, (uint8_t)c->a);
    c->y++; SetNZ16(c->y); c0a_lda8(ind8(0x6A, 0x44)); ram8_set(0x74, (uint8_t)c->a);
    c->y++; SetNZ16(c->y); c0a_lda8(ind8(0x6A, 0x45)); ram8_set(0x75, (uint8_t)c->a);
    SetM8(0);
    c0a_ldy(4); a = OBJ(4); c0a_lda(a);
    a &= 0xFFBF; c0a_lda(a);
    OBJ_SET(4, a);
    a = ind16(0x73, 0); c0a_lda(a);
    c0a_cmpf(a, 0xFFFF);
    if (a == 0xFFFF) goto L8B65;
    c0a_cmpf(a, 0xF0);
    /* 8B2A (the nops are on the fall-through path only) */
    a = OBJ(0); c0a_lda(a);
    a &= 0xFFF0; c0a_lda(a);
    a |= ind16(0x73, 0); c0a_lda(a);
    OBJ_SET(0, a);
    c0a_ldy(2); a = ind16(0x73, 2); c0a_lda(a);
    c0a_ldy(0x14); OBJ_SET(0x14, a);
    c0a_ldy(4); a = ind16(0x73, 4); c0a_lda(a);
    c0a_ldy(0x1C); OBJ_SET(0x1C, a);
    a = ram16(0x73); c0a_lda(a);
    a = c0a_add(a, 6);
    c->a = a;
    ram16_set(0x73, a);
    c0a_ldy(0x43);
    SetM8(1);
    c0a_lda8(ram8(0x73)); ind8_set(0x6A, 0x43, (uint8_t)c->a);
    c->y++; SetNZ16(c->y);
    c0a_lda8(ram8(0x74)); ind8_set(0x6A, 0x44, (uint8_t)c->a);
    c->y++; SetNZ16(c->y);
    c0a_lda8(ram8(0x75)); ind8_set(0x6A, 0x45, (uint8_t)c->a);
    SetM8(0);
    Ret_RTL(); return;

L8B65:
    c0a_lda(0x45);
    ram16_set(0x40, 0x45);
    ram16_set(0x42, 0);
    CallLong(0xC3A4B5);
    c0a_ldy(4); a = OBJ(4); c0a_lda(a);
    a |= 0x40; c0a_lda(a);
    OBJ_SET(4, a);
    a = ram16(0x7E5C7E); c0a_lda(a);
    c0a_cmpf(a, 0x17);
    if (a >= 0x17) {
        c0a_cmpf(a, 0x1B);
        if (a < 0x1B) {
            CallLong(0xC08C6F);
            if (GetFlag(FC)) goto L8BA2;
        }
    }
    CallLong(0xC104A0);
    if (!GetFlag(FC)) goto L8BA2;
    a = ram16(0x7E5C7E); c0a_lda(a);
    c0a_cmpf(a, 0x11);
    if (a == 0x11) goto L8BA2;
    c0a_bitz(0x40);
    if (!(a & 0x40)) goto L8BA7;
L8BA2:
    CallLong(0xC093A2); Ret_RTL(); return;
L8BA7:
    a = ram16(0xB9); c0a_lda(a);
    if (!(a & 0x8000)) {
        CallLong(0xC11F95);
        if (!GetFlag(FC)) { Ret_RTL(); return; }
    }
    CallLong(0xC08D6A);
    if (!GetFlag(FC)) { Ret_RTL(); return; }
    c0a_ldy(0x42);
    SetM8(1); c0a_lda8(ind8(0x6A, 0x42)); SetM8(0);
    a = c->a; c0a_bitz(8);
    if (!(a & 8)) { JumpLong(0xC08BDA); return; }
    c0a_ldy(4);
    SetM8(1); c0a_lda8(ind8(0x7C, 4)); SetM8(0);
    a = c->a; c0a_cmpf(a, 1);
    if (a == 1) { JumpLong(0xC08BDA); return; }
    CallLong(0xC092FB);
    Ret_RTL();
}

/* C0:3761  FindPowerSpots: tile $14 list at $7E:2FF0. */
static void C0A_Sub3761(void)
{
    c0a_lda(0x14); ram16_set(0x94, 0x14);
    c0a_lda(0x2FF0); ram16_set(0x97, 0x2FF0);
    SetM8(1); c0a_lda8(0x7E); ram8_set(0x99, 0x7E); SetM8(0);
    CallLong(0xC03778);
    Ret_RTL();
}

/* C0:3748  Once per stage (bit 0 of $7E5D58): FindPowerSpots. */
static void C0A_Sub3748(void)
{
    uint16_t a = ram16(0x7E5D58); c0a_lda(a); c0a_bitz(1);
    if (a & 1) { Ret_RTL(); return; }
    CallLong(0xC03761);
    a = ram16(0x7E5D58); c0a_lda(a);
    a |= 1; c0a_lda(a);
    ram16_set(0x7E5D58, a);
    Ret_RTL();
}

/* C0:6321  A tile-$0F object: while on tile $0F with +$0E bit 3 set, count +$CE down and
 * then clear +$0E bit 3 and +$52 bit 0 (unless bit 7); off the tile, clear +$0E bits 2-3. */
static void C0A_Sub6321(void)
{
    Cpu *c = g_cpu;
    uint16_t a;
    c0a_ldy(0xA8); a = OBJ(0xA8); c0a_lda(a);
    c->x = a; SetNZ16(a);
    a = PeekLong16(TileMap + c->x); c0a_lda(a);
    c0a_cmpf(a, 0x0F);
    if (a != 0x0F) {
        c0a_ldy(0x0E); a = OBJ(0x0E); c0a_lda(a);
        a &= 0xFFF3; c0a_lda(a);
        OBJ_SET(0x0E, a);
        Ret_RTL(); return;
    }
    c0a_ldy(0x0E); a = OBJ(0x0E); c0a_lda(a); c0a_bitz(8);
    if (!(a & 8)) { Ret_RTL(); return; }
    c0a_ldy(0x52); a = OBJ(0x52); c0a_lda(a);
    a |= 1; c0a_lda(a);
    OBJ_SET(0x52, a);
    c0a_ldy(0xCE); a = OBJ(0xCE); c0a_lda(a);
    if (a) {
        a--; c0a_lda(a);
        if (a) { OBJ_SET(0xCE, a); Ret_RTL(); return; }
    }
    c0a_ldy(0x0E); a = OBJ(0x0E); c0a_lda(a);
    a &= 0xFFF7; c0a_lda(a);
    OBJ_SET(0x0E, a);
    c0a_ldy(0x52); a = OBJ(0x52); c0a_lda(a); c0a_bitz(0x80);
    if (!(a & 0x80)) {
        a &= 0xFFFE; c0a_lda(a);
        OBJ_SET(0x52, a);
    }
    Ret_RTL();
}

/* C0:1CEA  Stage 1 random placement: fills $7E:3C48 with 64 empty words, then for each
 * entry of the list at C5:F225 + 4 * stage picks random free slots. */
static void C0A_Sub1CEA(void)
{
    Cpu *c = g_cpu;
    uint16_t a;
    a = ram16(0xB9); c0a_lda(a);
    if (!(a & 0x8000)) { CallLong(0xC12166); Ret_RTL(); return; }
    a = ram16(0x1A); c0a_lda(a);
    a = c0a_asl(a); a = c0a_asl(a);
    c->x = a; SetNZ16(a);
    SetM8(1);
    for (int i = 0; i < 3; i++) {
        c0a_lda8(PeekLong8(0xC5F225 + c->x));
        ram8_set(0x6A + i, (uint8_t)c->a);
        if (i < 2) { c->x++; SetNZ16(c->x); }
    }
    SetM8(0);
    c0a_ldy(0x40);
    c0a_ldx(0);
    c0a_lda(0x8000);
    do {
        ram16_set(0x7E3C48 + c->x, 0x8000);
        c->x += 2; SetNZ16(c->x);
        c->y--; SetNZ16(c->y);
    } while (c->y);
    c0a_lda(0xFFFF);
    ram16_set(0x7E3C48 + c->x, 0xFFFF);
    ram16_set(0x4E, 0);
L1D2B:
    ram16_set(0x4A, 0);
L1D2D:
    CallLong(0xC00CAA);
    a = ram16(0x0400); c0a_lda(a);
    a &= 0x3F; c0a_lda(a);
    a = c0a_asl(a);
    c->x = a; SetNZ16(a);
    a = ram16(0x7E3C48 + c->x); c0a_lda(a);
    if (!(a & 0x8000)) goto L1D2D;
    ram16_set(0x4C, c->x);
    c->x = ram16(0x4E); SetNZ16(c->x);
    c->y = ram16(0x4E); SetNZ16(c->y);
    a = ind16(0x6A, c->y); c0a_lda(a);
    if (a & 0x8000) { Ret_RTL(); return; }
    c0a_cmpf(a, ram16(0x4A));
    if (a == ram16(0x4A)) {
        ram16_set(0x4E, ram16(0x4E) + 1);
        ram16_set(0x4E, ram16(0x4E) + 1);
        goto L1D2B;
    }
    ram16_set(0x4A, ram16(0x4A) + 1);
    a = PeekLong16(0xC5F205 + c->x); c0a_lda(a);
    c->x = ram16(0x4C); SetNZ16(c->x);
    ram16_set(0x7E3C48 + c->x, a);
    goto L1D2D;
}

/* C0:69D8  Stage 2 player setup and per-frame input: resets the four players, masks the
 * players that are dead, then runs the four input routines. */
static void C0A_Sub69D8(void)
{
    uint16_t a = ram16(0x1A);
    c0a_lda(a); c0a_cmpf(a, 2);
    if (a != 2) { Ret_RTL(); return; }
    CallLong(0xC080EC);
    CallLong(0xC08128);
    CallLong(0xC08164);
    CallLong(0xC081A0);
    c0a_lda(0);
    ram16_set(0x7E5C8C, 0);
    a = ram16(0x7E8000); c0a_lda(a); c0a_bitz(0x800);
    if (!(a & 0x800)) {
        CallLong(0xC07EAE);
        CallLong(0xC07EF3);
        CallLong(0xC07F38);
    }
    a = ram16(0x7E8100); c0a_lda(a); c0a_bitz(0x800);
    if (!(a & 0x800)) {
        CallLong(0xC07F7D);
        CallLong(0xC07FC2);
    }
    a = ram16(0x7E8200); c0a_lda(a); c0a_bitz(0x800);
    if (!(a & 0x800)) CallLong(0xC08007);
    a = ram16(0x7E5C8C); c0a_lda(a);
    if (a) CallLong(0xC06A45);
    CallLong(0xC081DC);
    CallLong(0xC081F1);
    CallLong(0xC08206);
    CallLong(0xC0821B);
    Ret_RTL();
}

/* C0:93F6  Like the start of C0:8974 for the thrown-bomb variant: step the object's
 * script ($73 from +$43), or at the end play sound $5F and turn the cell into tile $44. */
static void C0A_Sub93F6(void)
{
    Cpu *c = g_cpu;
    uint16_t a;
    c0a_ldy(2); a = OBJ(2); c0a_lda(a); c0a_bitz(0x2000);
    if (a & 0x2000) { CallLong(0xC13E86); Ret_RTL(); return; }
    SetM8(1);
    c0a_ldy(0x43); c0a_lda8(ind8(0x6A, 0x43)); ram8_set(0x73, (uint8_t)c->a);
    c->y++; SetNZ16(c->y); c0a_lda8(ind8(0x6A, 0x44)); ram8_set(0x74, (uint8_t)c->a);
    c->y++; SetNZ16(c->y); c0a_lda8(ind8(0x6A, 0x45)); ram8_set(0x75, (uint8_t)c->a);
    SetM8(0);
    a = ind16(0x73, 0); c0a_lda(a);
    c0a_cmpf(a, 0xFFFF);
    if (a != 0xFFFF) {
        a = OBJ(0); c0a_lda(a);
        a &= 0xFFF0; c0a_lda(a);
        a |= ind16(0x73, 0); c0a_lda(a);
        OBJ_SET(0, a);
        c0a_ldy(2); a = ind16(0x73, 2); c0a_lda(a);
        c0a_ldy(0x14); OBJ_SET(0x14, a);
        c0a_ldy(4); a = ind16(0x73, 4); c0a_lda(a);
        c0a_ldy(0x1C); OBJ_SET(0x1C, a);
        a = ram16(0x73); c0a_lda(a);
        a = c0a_add(a, 6);
        c->a = a;
        ram16_set(0x73, a);
        c0a_ldy(0x43);
        SetM8(1);
        c0a_lda8(ram8(0x73)); ind8_set(0x6A, 0x43, (uint8_t)c->a);
        c->y++; SetNZ16(c->y);
        c0a_lda8(ram8(0x74)); ind8_set(0x6A, 0x44, (uint8_t)c->a);
        c->y++; SetNZ16(c->y);
        c0a_lda8(ram8(0x75)); ind8_set(0x6A, 0x45, (uint8_t)c->a);
        SetM8(0);
        Ret_RTL(); return;
    }
    c0a_lda(0x5F);
    ram16_set(0x40, 0x5F);
    ram16_set(0x42, 0);
    CallLong(0xC3A4B5);
    c0a_ldy(0xA8); a = OBJ(0xA8); c0a_lda(a);
    c->x = a; SetNZ16(a);
    a = PeekLong16(TileMap + c->x); c0a_lda(a);
    ram16_set(0x7E5C0C, a);
    c0a_cmpf(a, 0x12); if (a == 0x12) goto L948E;
    c0a_cmpf(a, 0x13); if (a == 0x13) goto L948E;
    c0a_cmpf(a, 0x11); if (a == 0x11) goto L948E;
    c0a_bitz(0x40); if (a & 0x40) goto L948E;
    c0a_cmpf(a, 1);
    if (a != 1) {
        c0a_ldy(0xAA); a = OBJ(0xAA); c0a_lda(a);
        c->x = a; SetNZ16(a);
        c0a_ldy(0x4A); a = OBJ(0x4A); c0a_lda(a);
        ram16_set(TileGfxMap + c->x, a);
        c0a_ldy(0xA8); a = OBJ(0xA8); c0a_lda(a);
        c->x = a; SetNZ16(a);
        c0a_lda(0x44);
        ram16_set(TileMap + c->x, 0x44);
        CallLong(0xC08CA3);
        Ret_RTL(); return;
    }
L948E:
    CallLong(0xC0939E);
    Ret_RTL();
}

/* C0:7EAE .. C0:8007  Player-pair proximity: when neither player is dead (+$00 bit 11) and
 * they are closer than 13 x 15 pixels, set the pair's bit in $7E5C8C. */
static void c0a_pairprox(uint32_t pa, uint32_t pb, uint16_t mask)
{
    uint16_t a, d;
    a = ram16(pb); c0a_lda(a); c0a_bitz(0x800);
    if (a & 0x800) { Ret_RTL(); return; }
    a = ram16(pa + 0x10); c0a_lda(a); ram16_set(0x40, a);
    a = ram16(pa + 0x18); c0a_lda(a); ram16_set(0x42, a);
    a = ram16(pb + 0x10); c0a_lda(a);
    a = c0a_sub(a, ram16(0x40));
    if (a & 0x8000) { a ^= 0xFFFF; c0a_lda(a); a++; c0a_lda(a); }
    c0a_cmpf(a, 0x0D);
    if (a >= 0x0D) { Ret_RTL(); return; }
    a = ram16(pb + 0x18); c0a_lda(a);
    a = c0a_sub(a, ram16(0x42));
    if (a & 0x8000) { a ^= 0xFFFF; c0a_lda(a); a++; c0a_lda(a); }
    c0a_cmpf(a, 0x0F);
    if (a >= 0x0F) { Ret_RTL(); return; }
    d = ram16(0x7E5C8C); c0a_lda(d);
    d |= mask; c0a_lda(d);
    ram16_set(0x7E5C8C, d);
    Ret_RTL();
}
static void C0A_Sub7EAE(void) { c0a_pairprox(0x7E8000, 0x7E8100, 0x01); }
static void C0A_Sub7EF3(void) { c0a_pairprox(0x7E8000, 0x7E8200, 0x02); }
static void C0A_Sub7F38(void) { c0a_pairprox(0x7E8000, 0x7E8300, 0x04); }
static void C0A_Sub7F7D(void) { c0a_pairprox(0x7E8100, 0x7E8200, 0x08); }
static void C0A_Sub7FC2(void) { c0a_pairprox(0x7E8100, 0x7E8300, 0x10); }
static void C0A_Sub8007(void) { c0a_pairprox(0x7E8200, 0x7E8300, 0x20); }

/* C0:97A0  Builds the list at $7E:3B48 from the byte table at C5:FF7D: every table entry
 * whose object byte is non-zero is queued (byte-count times; counts below +$E4 minus 1). */
static void C0A_Sub97A0(void)
{
    Cpu *c = g_cpu;
    uint16_t a;
    CallLong(0xC09712);
    a = PeekLong16(0x7FE000); c0a_lda(a);
    if (a & 0x8000) { Ret_RTL(); return; }
    CallLong(0xC09787);
    ram16_set(0x50, 0);
    ram16_set(0x52, 0);
    for (;;) {
        SetM8(0); c0a_lda(0); c0a_ldx(0); SetM8(1);
        c->x = ram16(0x50); SetNZ16(c->x);
        uint8_t v = PeekLong8(0xC5FF7D + c->x); c0a_lda8(v);
        if (v) {
            c0a_cmp8(v, 0x80);
            if (v == 0x80) { SetM8(0); Ret_RTL(); return; }
            c->y = c->a; SetNZ16(c->y);
            v = ind8(0x6A, c->y); c0a_lda8(v);
            if (v) {
                ram8_set(0x52, v);
                c0a_cmpf(c->y, 0xE4);
                int skip = 0;
                if (c->y < 0xE4) {
                    uint8_t t = (uint8_t)(ram8(0x52) - 1);
                    ram8_set(0x52, t); SetNZ8(t);
                    if (!t) skip = 1;
                }
                if (!skip) {
                    SetM8(0);
                    c0a_ldx(0);
                    for (;;) {
                        a = ram16(0x7E3B48 + c->x); c0a_lda(a);
                        c0a_cmpf(a, 0xFFFF);
                        if (a == 0xFFFF) break;
                        c->x += 2; SetNZ16(c->x);
                    }
                    for (;;) {
                        a = ram16(0x50); c0a_lda(a);
                        ram16_set(0x7E3B48 + c->x, a);
                        uint16_t t = ram16(0x52) - 1;
                        ram16_set(0x52, t); SetNZ16(t);
                        if (!t) break;
                        c->x += 2; SetNZ16(c->x);
                    }
                    c->x += 2; SetNZ16(c->x);
                    c0a_lda(0xFFFF);
                    ram16_set(0x7E3B48 + c->x, 0xFFFF);
                }
            }
        }
        SetM8(1);
        uint8_t t = (uint8_t)(ram8(0x50) + 1);
        ram8_set(0x50, t); SetNZ8(t);
    }
}


/* C0:2F0A  $6A/$6C = the saved object pointer at $7E:5BFE. */
static void C0A_Sub2F0A(void)
{
    uint16_t a = ram16(0x7E5BFE); c0a_lda(a);
    ram16_set(0x6A, a);
    SetM8(1);
    c0a_lda8(ram8(0x7E5C00));
    ram8_set(0x6C, ram8(0x7E5C00));
    SetM8(0);
    Ret_RTL();
}

/* C0:2F1B  Saves $6A/$6C, then allocates the first free object slot of the 28 at
 * $7E:8400 (+$100 each): carry clear and $6A set to it, carry set when none. */
static void C0A_Sub2F1B(void)
{
    Cpu *c = g_cpu;
    uint16_t a = ram16(0x6A); c0a_lda(a);
    ram16_set(0x7E5BFE, a);
    SetM8(1);
    c0a_lda8(ram8(0x6C));
    ram8_set(0x7E5C00, ram8(0x6C));
    SetM8(0);
    SetM8(1);
    c0a_lda8(0); ram8_set(0x73, 0);
    c0a_lda8(0x84); ram8_set(0x74, 0x84);
    c0a_lda8(0x7E); ram8_set(0x75, 0x7E);
    SetM8(0);
    c0a_lda(0x1C);
    ram16_set(0x20, 0x1C);
    for (;;) {
        a = ind16(0x73, 0); c0a_lda(a);
        if (!(a & 0x8000)) break;
        a = ram16(0x73); c0a_lda(a);
        a = c0a_add(a, 0x100); c->a = a;
        ram16_set(0x73, a);
        uint16_t t = ram16(0x20) - 1;
        ram16_set(0x20, t); SetNZ16(t);
        if (!t) { SetFlag(FC, 1); Ret_RTL(); return; }
    }
    a = ram16(0x73); c0a_lda(a);
    ram16_set(0x6A, a);
    SetM8(1);
    c0a_lda8(ram8(0x75));
    ram8_set(0x6C, ram8(0x75));
    c0a_lda8(0);
    c0a_ldy(0xA8); ind8_set(0x73, 0xA8, 0);
    c0a_ldy(0xAA); ind8_set(0x73, 0xAA, 0);
    SetM8(0);
    SetFlag(FC, 0);
    Ret_RTL();
}

/* C0:2BB9 / 2C03 / 2C59  A = a script index: the 3-byte pointer at tab + 4 * A gives a
 * list; the entry for the object's +$5E (word index) is copied to the object's +$43..$45.
 * 2BB9 works on object $6A through $79 and $40..$42, 2C03 / 2C59 on object $73 through
 * $40 and the temporaries $7E:5C08 / 0A / 0C. */
static void c0a_script3(uint32_t tab, uint8_t objdp, uint8_t srcdp, int via_tmp)
{
    Cpu *c = g_cpu;
    uint16_t a = c->a;
    a = c0a_asl(a); a = c0a_asl(a);
    c->a = a; c->x = a; SetNZ16(a);
    SetM8(1);
    for (int i = 0; i < 3; i++) {
        c0a_lda8(PeekLong8(tab + c->x));
        ram8_set(srcdp + i, (uint8_t)c->a);
        if (i < 2) { c->x++; SetNZ16(c->x); }
    }
    SetM8(0);
    c0a_ldy(0x5E); a = ind16(objdp, 0x5E); c0a_lda(a);
    a = c0a_asl(a);
    c->a = a; c->y = a; SetNZ16(a);
    SetM8(1);
    for (int i = 0; i < 3; i++) {
        uint8_t v = ind8(srcdp, c->y);
        c0a_lda8(v);
        if (via_tmp) ram8_set(0x7E5C08 + 2 * i, v); else ram8_set(0x40 + i, v);
        if (i < 2) { c->y++; SetNZ16(c->y); }
    }
    for (int i = 0; i < 3; i++) {
        uint8_t v = via_tmp ? ram8(0x7E5C08 + 2 * i) : ram8(0x40 + i);
        c0a_lda8(v);
        c0a_ldy(0x43 + i);
        ind8_set(objdp, 0x43 + i, v);
    }
    SetM8(0);
    Ret_RTL();
}
static void C0A_Sub2BB9(void) { c0a_script3(0xC5CAA0, 0x6A, 0x79, 0); }
static void C0A_Sub2C03(void) { c0a_script3(0xC5CAA0, 0x73, 0x40, 1); }
static void C0A_Sub2C59(void) { c0a_script3(0xC5C0B6, 0x73, 0x40, 1); }

/* C0:83C2  X = enemy kind: picks the table row at C5:EB09 + 4 * X, which sets the
 * object's facing bits, +$14 / +$1C speeds and clears its counters. */
static void C0A_Sub83C2(void)
{
    Cpu *c = g_cpu;
    uint16_t a, t;
    a = c->x; c0a_lda(a);
    a = c0a_asl(a); a = c0a_asl(a);
    c->x = a; SetNZ16(a);
    a = PeekLong16(0xC5EB09 + c->x); c0a_lda(a);
    ram16_set(0x40, a);
    a &= 0x300; c0a_lda(a);
    SetM8(1);
    c->a = (uint16_t)((c->a << 8) | (c->a >> 8)); SetNZ8((uint8_t)c->a);
    SetM8(0);
    ram16_set(0x42, c->a);
    a = ind16(0x6A, 0); c0a_lda(a);
    a &= 0xFFFC; c0a_lda(a);
    a |= ram16(0x42); c0a_lda(a);
    ind16_set(0x6A, 0, a);
    a = ram16(0x40); c0a_lda(a);
    a &= 0xFF; c0a_lda(a);
    c0a_ldy(0x14); OBJ_SET(0x14, a);
    c->x++; SetNZ16(c->x); c->x++; SetNZ16(c->x);
    a = PeekLong16(0xC5EB09 + c->x); c0a_lda(a);
    a &= 0xFF; c0a_lda(a);
    c0a_ldy(0x1C); OBJ_SET(0x1C, a);
    c0a_ldy(0x50); c0a_lda(4); OBJ_SET(0x50, 4);
    c0a_lda(0); c0a_ldy(0x56); OBJ_SET(0x56, 0);
    c0a_ldy(4); a = OBJ(4); c0a_lda(a); c0a_bitz(0x100);
    if (a & 0x100) {
        c0a_lda(2); c0a_ldy(0x56); OBJ_SET(0x56, 2);
    }
    c0a_ldy(0x0E); a = OBJ(0x0E); c0a_lda(a);
    a |= 0x3000; c0a_lda(a);
    a &= 0x3FFF; c0a_lda(a);
    OBJ_SET(0x0E, a);
    c0a_ldy(0x0C); c0a_lda(0); OBJ_SET(0x0C, 0);
    c0a_ldy(0x6E); OBJ_SET(0x6E, 0);
    c0a_ldy(0xBE); a = OBJ(0xBE); c0a_lda(a);
    a &= 0x3FFF; c0a_lda(a);
    OBJ_SET(0xBE, a);
    t = 0; (void)t;
    Ret_RTL();
}

/* C0:843E  Picks the object's facing (+$5E) from the stage mode and its position, and
 * sets the matching speed table entry in +$6A. */
static void C0A_Sub843E(void)
{
    Cpu *c = g_cpu;
    uint16_t a;
    a = ram16(0xB9); c0a_lda(a);
    if (!(a & 0x8000)) { CallLong(0xC13322); Ret_RTL(); return; }
    c0a_ldy(0x5E); a = OBJ(0x5E); c0a_lda(a);
    ram16_set(0x40, a);
    if (!a) {
        c0a_lda(8);
        OBJ_SET(0x5E, 8);
        ram16_set(0x40, 8);
    }
    c0a_ldy(0xC2);
    SetM8(1); c0a_lda8(ind8(0x6A, 0xC2)); SetM8(0);
    a = c->a & 0xFF; c0a_lda(a);
    if (a) ram16_set(0x40, a);
    c0a_ldx(0x10);
    c0a_ldy(0x18); a = OBJ(0x18); c0a_lda(a);
    c0a_cmpf(a, 0xD7);
    if (a >= 0xD7) goto L8493;
    c0a_ldx(8);
    c0a_cmpf(a, 0x28);
    if (a < 0x28) goto L8493;
    c0a_ldx(2);
    c0a_ldy(0x10); a = OBJ(0x10); c0a_lda(a);
    c0a_cmpf(a, 0x19);
    if (a < 0x19) goto L849F;
    c0a_ldx(4);
    c0a_cmpf(a, 0xE7);
    if (a >= 0xE7) goto L849F;
    goto L84A9;
L8493:
    a = ram16(0x40); c0a_lda(a);
    a &= 0x18; c0a_lda(a);
    if (!a) { c->a = c->x; SetNZ16(c->a); }
    ram16_set(0x40, c->a);
    goto L84A9;
L849F:
    a = ram16(0x40); c0a_lda(a);
    a &= 6; c0a_lda(a);
    if (!a) { c->a = c->x; SetNZ16(c->a); }
    ram16_set(0x40, c->a);
L84A9:
    c0a_ldy(0x5E);
    a = ram16(0x40); c0a_lda(a);
    OBJ_SET(0x5E, a);
    c->x = a; SetNZ16(a);
    a = PeekLong16(0xC5EAE5 + c->x); c0a_lda(a);
    c0a_ldy(0x6A); OBJ_SET(0x6A, a);
    Ret_RTL();
}

/* ---- gx_*: the 65816 instruction effects used by the mechanically generated hooks
 * (G_xxxxxx below).  Each helper does what the instruction does to A/X/Y/P (binary
 * arithmetic; D = 0 and DB as in c->db), memory through the bus. ---- */
#define GXDP(v) ((uint32_t)(uint16_t)(v))
static inline uint8_t gx_r8(uint32_t a) { return ReadLong8(a & 0xFFFFFF); }
static inline uint16_t gx_r16(uint32_t a) { return gx_r8(a) | (uint16_t)gx_r8(a + 1) << 8; }
static inline uint32_t gx_r24(uint32_t a) { return gx_r16(a) | (uint32_t)gx_r8(a + 2) << 16; }
static inline void gx_w8(uint32_t a, uint8_t v) { WriteLong8(a & 0xFFFFFF, v); }
static inline void gx_w16(uint32_t a, uint16_t v) { gx_w8(a, (uint8_t)v); gx_w8(a + 1, (uint8_t)(v >> 8)); }
static inline void gx_nzx8(uint16_t v) { SetNZ8((uint8_t)v); }
static inline void gx_nzx16(uint16_t v) { SetNZ16(v); }

static inline void gx_lda8(uint8_t v) { g_cpu->a = (g_cpu->a & 0xFF00) | v; SetNZ8(v); }
static inline void gx_lda16(uint16_t v) { g_cpu->a = v; SetNZ16(v); }
static inline void gx_ldx8(uint8_t v) { g_cpu->x = v; SetNZ8(v); }
static inline void gx_ldx16(uint16_t v) { g_cpu->x = v; SetNZ16(v); }
static inline void gx_ldy8(uint8_t v) { g_cpu->y = v; SetNZ8(v); }
static inline void gx_ldy16(uint16_t v) { g_cpu->y = v; SetNZ16(v); }
static inline void gx_ora8(uint8_t v) { Cpu *c = g_cpu; uint8_t r = (uint8_t)c->a | v; c->a = (c->a & 0xFF00) | r; SetNZ8(r); }
static inline void gx_ora16(uint16_t v) { Cpu *c = g_cpu; c->a |= v; SetNZ16(c->a); }
static inline void gx_and8(uint8_t v) { Cpu *c = g_cpu; uint8_t r = (uint8_t)c->a & v; c->a = (c->a & 0xFF00) | r; SetNZ8(r); }
static inline void gx_and16(uint16_t v) { Cpu *c = g_cpu; c->a &= v; SetNZ16(c->a); }
static inline void gx_eor8(uint8_t v) { Cpu *c = g_cpu; uint8_t r = (uint8_t)c->a ^ v; c->a = (c->a & 0xFF00) | r; SetNZ8(r); }
static inline void gx_eor16(uint16_t v) { Cpu *c = g_cpu; c->a ^= v; SetNZ16(c->a); }
static inline void gx_cmpg(uint16_t r, uint16_t v, int b8)
{
    int t = b8 ? (r & 0xFF) - (v & 0xFF) : r - v;
    SetFlag(FC, t >= 0);
    if (b8) SetNZ8((uint8_t)t); else SetNZ16((uint16_t)t);
}
static inline void gx_cmp8(uint8_t v) { gx_cmpg(g_cpu->a, v, 1); }
static inline void gx_cmp16(uint16_t v) { gx_cmpg(g_cpu->a, v, 0); }
static inline void gx_cpx8(uint8_t v) { gx_cmpg(g_cpu->x, v, 1); }
static inline void gx_cpx16(uint16_t v) { gx_cmpg(g_cpu->x, v, 0); }
static inline void gx_cpy8(uint8_t v) { gx_cmpg(g_cpu->y, v, 1); }
static inline void gx_cpy16(uint16_t v) { gx_cmpg(g_cpu->y, v, 0); }
static inline void gx_bit8(uint8_t v)
{
    Cpu *c = g_cpu;
    c->p = (c->p & ~(FN | FV | FZ)) | (v & (FN | FV)) | (((uint8_t)c->a & v) ? 0 : FZ);
}
static inline void gx_bit16(uint16_t v)
{
    Cpu *c = g_cpu;
    c->p = (c->p & ~(FN | FV | FZ)) | (v >> 8 & (FN | FV)) | ((c->a & v) ? 0 : FZ);
}
static inline void gx_bitimm8(uint8_t v) { SetFlag(FZ, !((uint8_t)g_cpu->a & v)); }
static inline void gx_bitimm16(uint16_t v) { SetFlag(FZ, !(g_cpu->a & v)); }
static inline void gx_adc8(uint8_t v)
{
    Cpu *c = g_cpu;
    int a = c->a & 0xFF, r = a + v + (c->p & FC);
    SetFlag(FV, (~(a ^ v) & (a ^ r) & 0x80) != 0);
    SetFlag(FC, r > 0xFF);
    c->a = (c->a & 0xFF00) | (uint8_t)r;
    SetNZ8((uint8_t)r);
}
static inline void gx_adc16(uint16_t v)
{
    Cpu *c = g_cpu;
    int a = c->a, r = a + v + (c->p & FC);
    SetFlag(FV, (~(a ^ v) & (a ^ r) & 0x8000) != 0);
    SetFlag(FC, r > 0xFFFF);
    c->a = (uint16_t)r;
    SetNZ16((uint16_t)r);
}
static inline void gx_sbc8(uint8_t v) { gx_adc8((uint8_t)~v); }
static inline void gx_sbc16(uint16_t v) { gx_adc16((uint16_t)~v); }

/* read-modify-write value helpers: return the new value */
static inline uint16_t gx_asl_g(uint16_t v, int b8)
{
    SetFlag(FC, v & (b8 ? 0x80 : 0x8000));
    v = (uint16_t)(v << 1);
    if (b8) SetNZ8((uint8_t)v); else SetNZ16(v);
    return b8 ? (uint8_t)v : v;
}
static inline uint16_t gx_lsr_g(uint16_t v, int b8)
{
    if (b8) v &= 0xFF;
    SetFlag(FC, v & 1);
    v >>= 1;
    if (b8) SetNZ8((uint8_t)v); else SetNZ16(v);
    return v;
}
static inline uint16_t gx_rol_g(uint16_t v, int b8)
{
    uint16_t in = g_cpu->p & FC;
    SetFlag(FC, v & (b8 ? 0x80 : 0x8000));
    v = (uint16_t)(v << 1 | in);
    if (b8) SetNZ8((uint8_t)v); else SetNZ16(v);
    return b8 ? (uint8_t)v : v;
}
static inline uint16_t gx_ror_g(uint16_t v, int b8)
{
    uint16_t in = (g_cpu->p & FC) ? (b8 ? 0x80 : 0x8000) : 0;
    if (b8) v &= 0xFF;
    SetFlag(FC, v & 1);
    v = (uint16_t)(v >> 1 | in);
    if (b8) SetNZ8((uint8_t)v); else SetNZ16(v);
    return v;
}
static inline uint16_t gx_inc_g(uint16_t v, int b8) { v++; if (b8) { SetNZ8((uint8_t)v); return (uint8_t)v; } SetNZ16(v); return v; }
static inline uint16_t gx_dec_g(uint16_t v, int b8) { v--; if (b8) { SetNZ8((uint8_t)v); return (uint8_t)v; } SetNZ16(v); return v; }
static inline uint8_t gx_asl8(uint8_t v) { return gx_asl_g(v, 1); }
static inline uint16_t gx_asl16(uint16_t v) { return gx_asl_g(v, 0); }
static inline uint8_t gx_lsr8(uint8_t v) { return gx_lsr_g(v, 1); }
static inline uint16_t gx_lsr16(uint16_t v) { return gx_lsr_g(v, 0); }
static inline uint8_t gx_rol8(uint8_t v) { return gx_rol_g(v, 1); }
static inline uint16_t gx_rol16(uint16_t v) { return gx_rol_g(v, 0); }
static inline uint8_t gx_ror8(uint8_t v) { return gx_ror_g(v, 1); }
static inline uint16_t gx_ror16(uint16_t v) { return gx_ror_g(v, 0); }
static inline uint8_t gx_inc8(uint8_t v) { return gx_inc_g(v, 1); }
static inline uint16_t gx_inc16(uint16_t v) { return gx_inc_g(v, 0); }
static inline uint8_t gx_dec8(uint8_t v) { return gx_dec_g(v, 1); }
static inline uint16_t gx_dec16(uint16_t v) { return gx_dec_g(v, 0); }
static inline uint8_t gx_tsb8(uint8_t v) { SetFlag(FZ, !((uint8_t)g_cpu->a & v)); return v | (uint8_t)g_cpu->a; }
static inline uint16_t gx_tsb16(uint16_t v) { SetFlag(FZ, !(g_cpu->a & v)); return v | g_cpu->a; }
static inline uint8_t gx_trb8(uint8_t v) { SetFlag(FZ, !((uint8_t)g_cpu->a & v)); return v & ~(uint8_t)g_cpu->a; }
static inline uint16_t gx_trb16(uint16_t v) { SetFlag(FZ, !(g_cpu->a & v)); return v & ~g_cpu->a; }
/* accumulator forms */
static inline void gx_asla8(void) { g_cpu->a = (g_cpu->a & 0xFF00) | gx_asl_g(g_cpu->a, 1); }
static inline void gx_asla16(void) { g_cpu->a = gx_asl_g(g_cpu->a, 0); }
static inline void gx_lsra8(void) { g_cpu->a = (g_cpu->a & 0xFF00) | gx_lsr_g(g_cpu->a, 1); }
static inline void gx_lsra16(void) { g_cpu->a = gx_lsr_g(g_cpu->a, 0); }
static inline void gx_rola8(void) { g_cpu->a = (g_cpu->a & 0xFF00) | gx_rol_g(g_cpu->a, 1); }
static inline void gx_rola16(void) { g_cpu->a = gx_rol_g(g_cpu->a, 0); }
static inline void gx_rora8(void) { g_cpu->a = (g_cpu->a & 0xFF00) | gx_ror_g(g_cpu->a, 1); }
static inline void gx_rora16(void) { g_cpu->a = gx_ror_g(g_cpu->a, 0); }
static inline void gx_inca8(void) { g_cpu->a = (g_cpu->a & 0xFF00) | gx_inc_g(g_cpu->a, 1); }
static inline void gx_inca16(void) { g_cpu->a = gx_inc_g(g_cpu->a, 0); }
static inline void gx_deca8(void) { g_cpu->a = (g_cpu->a & 0xFF00) | gx_dec_g(g_cpu->a, 1); }
static inline void gx_deca16(void) { g_cpu->a = gx_dec_g(g_cpu->a, 0); }
/* transfers */
static inline void gx_tax8(void) { g_cpu->x = g_cpu->a & 0xFF; SetNZ8((uint8_t)g_cpu->x); }
static inline void gx_tax16(void) { g_cpu->x = g_cpu->a; SetNZ16(g_cpu->x); }
static inline void gx_tay8(void) { g_cpu->y = g_cpu->a & 0xFF; SetNZ8((uint8_t)g_cpu->y); }
static inline void gx_tay16(void) { g_cpu->y = g_cpu->a; SetNZ16(g_cpu->y); }
static inline void gx_txa8(void) { g_cpu->a = (g_cpu->a & 0xFF00) | (g_cpu->x & 0xFF); SetNZ8((uint8_t)g_cpu->a); }
static inline void gx_txa16(void) { g_cpu->a = g_cpu->x; SetNZ16(g_cpu->a); }
static inline void gx_tya8(void) { g_cpu->a = (g_cpu->a & 0xFF00) | (g_cpu->y & 0xFF); SetNZ8((uint8_t)g_cpu->a); }
static inline void gx_tya16(void) { g_cpu->a = g_cpu->y; SetNZ16(g_cpu->a); }
static inline void gx_xba(void) { Cpu *c = g_cpu; c->a = (uint16_t)(c->a << 8 | c->a >> 8); SetNZ8((uint8_t)c->a); }
/* stack */
static inline void gx_push8(uint16_t v) { Push8((uint8_t)v); }
static inline void gx_push16(uint16_t v) { Push8((uint8_t)(v >> 8)); Push8((uint8_t)v); }
static inline uint16_t gx_pull8(uint16_t a) { uint8_t v = Pull8(); SetNZ8(v); return (a & 0xFF00) | v; }
static inline uint16_t gx_pull16(uint16_t a) { (void)a; uint16_t v = Pull8(); v |= (uint16_t)Pull8() << 8; SetNZ16(v); return v; }
static inline uint16_t gx_pull8x(void) { return Pull8(); }
static inline uint16_t gx_pull16x(void) { uint16_t v = Pull8(); v |= (uint16_t)Pull8() << 8; return v; }
/* block moves: dest bank dst, source bank src; A+1 bytes */
static inline void gx_mvn(uint8_t src, uint8_t dst)
{
    Cpu *c = g_cpu;
    c->db = dst;
    for (;;) {
        WriteLong8((uint32_t)dst << 16 | c->y, ReadLong8((uint32_t)src << 16 | c->x));
        c->x++; c->y++; c->a--;
        if (c->a == 0xFFFF) break;
    }
}
static inline void gx_mvp(uint8_t src, uint8_t dst)
{
    Cpu *c = g_cpu;
    c->db = dst;
    for (;;) {
        WriteLong8((uint32_t)dst << 16 | c->y, ReadLong8((uint32_t)src << 16 | c->x));
        c->x--; c->y--; c->a--;
        if (c->a == 0xFFFF) break;
    }
}





/* The mechanically generated hooks G_xxxxxx (HOOKS_C0A_GEN), translated from the ROM at
 * build time by tools/sbm2/hookgen.py --c0a from tools/sbm2/hookgen_c0a_entries.txt; not
 * kept in git. */
#include "game_c0a_gen.inc"  /* generated (untracked): python3 tools/sbm2/hookgen.py --c0a */

/* 00:FD83  The IRQ / COP / BRK vector: rti. */
static void C0A_Rti(void)
{
    Cpu *c = g_cpu;
    uint8_t np = Pull8();
    uint8_t lo = Pull8();
    uint8_t hi = Pull8();
    uint8_t bk = Pull8();
    c->p = np;
    if (np & FX) { c->x &= 0xFF; c->y &= 0xFF; }
    JumpLong((uint32_t)bk << 16 | (uint32_t)hi << 8 | lo);
}

/* 00:FD84  The NMI handler: forced blank, HDMA off, then (unless $18 = NmiOff) with the
 * frame's logic done ($16): NmiFrames++, OAM and palette DMA, the VRAM upload routine of
 * the mode; else a palette DMA (when $C0) or HDMA on ($38); the screen brightness ($30)
 * back into $2100, the sound queue pump; NmiCount++ ($36). Ends like rti. */
static void C0A_Nmi(void)
{
    Cpu *c = g_cpu;
    uint16_t a0 = c->a, x0 = c->x, y0 = c->y;
    uint8_t db0 = c->db;
    uint16_t sp0 = c->sp;
    c->sp -= 7;                              /* phb pha phx phy */
    SetM8(0); SetX8(0);
    c->db = 0;
    ReadLong8(0x004210);
    WriteLong8(0x002100, 0x8F);
    WriteLong8(0x00420C, 0x00);
    c->a = a0 & 0xFF00;
    c->x = x0; c->y = y0;
    uint16_t v = ram16(0x18);
    c->a = v; SetNZ16(v);
    if (!v) {
        v = ram16(0x16);
        c->a = v; SetNZ16(v);
        if (v) {
            uint16_t n = ram16(0x32) + 1;
            ram16_set(0x32, n);
            if (!n) ram16_set(0x34, ram16(0x34) + 1);
            CallLong(0xC0209F);                  /* DmaOamCh4 */
            CallLong(0xC00F2C);                  /* DmaPalette */
            c->a = ram16(0xB9);
            SetNZ16(c->a);
            CallLong(c->a & 0x8000 ? 0xC0FDEF : 0xC0FE20);
        } else {
            v = ram16(0xC0);
            c->a = v; SetNZ16(v);
            if (v) {
                CallLong(0xC00F2C);
            } else {
                SetM8(1);
                c->a = (c->a & 0xFF00) | ram8(0x38);
                SetNZ8(c->a);
                WriteLong8(0x00420C, ram8(0x38));
            }
        }
        SetM8(1);
        c->a = (c->a & 0xFF00) | ram8(0x30);
        SetNZ8(c->a);
        WriteLong8(0x002100, ram8(0x30));
        CallLong(0xC3A436);                      /* SoundQueuePump */
    }
    SetM8(0); SetX8(0);
    ram16_set(0x36, ram16(0x36) + 1);
    c->a = a0; c->x = x0; c->y = y0; c->db = db0;
    c->sp = sp0;
    uint8_t p = Pull8();
    uint16_t lo = Pull8();
    c->pc = lo | Pull8() << 8;
    c->pb = Pull8();
    c->p = p;
    if (p & FX) { c->x &= 0xFF; c->y &= 0xFF; }
}

#define HOOKS_C0A \
    { 0xC02945, "C0A_Sub2945", C0A_Sub2945, FM | FX, 0, 0 }, \
    { 0xC02975, "C0A_Sub2975", C0A_Sub2975, FM | FX, 0, 0 }, \
    { 0xC02994, "C0A_Sub2994", C0A_Sub2994, FM | FX, 0, 0 }, \
    { 0xC029C0, "C0A_Sub29C0", C0A_Sub29C0, FM | FX, 0, 0 }, \
    { 0xC029FD, "C0A_Sub29FD", C0A_Sub29FD, FM | FX, 0, 0 }, \
    { 0xC02A7A, "C0A_Sub2A7A", C0A_Sub2A7A, FM | FX, 0, 0 }, \
    { 0xC02AB5, "C0A_Sub2AB5", C0A_Sub2AB5, FM | FX, 0, 0 }, \
    { 0xC02B25, "C0A_Sub2B25", C0A_Sub2B25, FM | FX, 0, 0 }, \
    { 0xC0362B, "C0A_Sub362B", C0A_Sub362B, FM | FX, 0, 0 }, \
    { 0xC03686, "C0A_Sub3686", C0A_Sub3686, FM | FX, 0, 0 }, \
    { 0xC00C36, "C0A_Sub0C36", C0A_Sub0C36, 0,       0, 0 }, \
    { 0xC00A27, "C0A_Sub0A27", C0A_Sub0A27, FM,      0, 0 }, \
    { 0xC014F4, "C0A_Sub14F4", C0A_Sub14F4, FM | FX, 0, 0 }, \
    { 0xC00617, "C0A_Sub0617", C0A_Sub0617, FM | FX, 0, 0 }, \
    { 0xC002AB, "C0A_Sub02AB", C0A_Sub02AB, FM | FX, 0, 0 }, \
    { 0xC00445, "C0A_Sub0445", C0A_Sub0445, FM | FX, 0, 0 }, \
    { 0xC0055A, "C0A_Sub055A", C0A_Sub055A, FM | FX, 0, 0 }, \
    { 0xC005EA, "C0A_Sub05EA", C0A_Sub05EA, FM | FX, 0, 0 }, \
    { 0xC08230, "C0A_Sub8230", C0A_Sub8230, FM | FX, 0, 0 }, \
    { 0xC05741, "C0A_Sub5741", C0A_Sub5741, FM | FX, 0, 0 }, \
    { 0xC04337, "C0A_BattleTile", C0A_BattleTile, FM | FX, 0, 0 }, \
    { 0xC0986A, "C0A_Sub986A", C0A_Sub986A, FM | FX, 0, 0 }, \
    { 0xC021B0, "C0A_Sub21B0", C0A_Sub21B0, FM | FX, 0, 0 }, \
    { 0xC021DC, "C0A_Sub21DC", C0A_Sub21DC, FM | FX, 0, 0 }, \
    { 0xC01EB1, "C0A_Sub1EB1", C0A_Sub1EB1, 0, 0, 0 }, \
    { 0xC028F6, "C0A_Sub28F6", C0A_Sub28F6, FM | FX, 0, 0 }, \
    { 0xC00E88, "C0A_Sub0E88", C0A_Sub0E88, FM | FX, 0, 0 }, \
    { 0xC01582, "C0A_Sub1582", C0A_Sub1582, FM | FX, 0, 0 }, \
    { 0xC01D63, "C0A_Sub1D63", C0A_Sub1D63, FM | FX, 0, 0 }, \
    { 0xC014DD, "C0A_Sub14DD", C0A_Sub14DD, FM | FX, 0, 0 }, \
    { 0xC01FB5, "C0A_Sub1FB5", C0A_Sub1FB5, FM | FX, 0, 0 }, \
    { 0xC01F79, "C0A_Sub1F79", C0A_Sub1F79, 0, 0, 0 }, \
    { 0xC01D7A, "C0A_Sub1D7A", C0A_Sub1D7A, FM | FX, 0, 0 }, \
    { 0xC02869, "C0A_Sub2869", C0A_Sub2869, FM | FX, 0, 0 }, \
    { 0xC02821, "C0A_Sub2821", C0A_Sub2821, FM | FX, 0, 0 }, \
    { 0xC0139E, "C0A_Sub139E", C0A_Sub139E, FM | FX, 0, 0 }, \
    { 0xC01DCB, "C0A_Sub1DCB", C0A_Sub1DCB, FM | FX, 0, 0 }, \
    { 0xC09712, "C0A_Sub9712", C0A_Sub9712, FM | FX, 0, 0 }, \
    { 0xC01E1D, "C0A_Sub1E1D", C0A_Sub1E1D, FM | FX, 0, 0 }, \
    { 0xC0167C, "C0A_Sub167C", C0A_Sub167C, FM | FX, 0, 0 }, \
    { 0xC016D3, "C0A_Sub16D3", C0A_Sub16D3, FM | FX, 0, 0 }, \
    { 0xC0172A, "C0A_Sub172A", C0A_Sub172A, FM | FX, 0, 0 }, \
    { 0xC065F1, "C0A_Sub65F1", C0A_Sub65F1, FM | FX, 0, 0 }, \
    { 0xC036E6, "C0A_Sub36E6", C0A_Sub36E6, FM | FX, 0, 0 }, \
    { 0xC09615, "C0A_Sub9615", C0A_Sub9615, FM | FX, 0, 0 }, \
    { 0xC0211A, "C0A_Sub211A", C0A_Sub211A, 0, 0, 0 }, \
    { 0xC00A38, "C0A_Sub0A38", C0A_Sub0A38, FM | FX, 0, 0 }, \
    { 0xC00AC8, "C0A_Sub0AC8", C0A_Sub0AC8, FM | FX, 0, 0 }, \
    { 0xC01514, "C0A_Sub1514", C0A_Sub1514, 0, 0, 0 }, \
    { 0xC0150B, "C0A_Sub150B", C0A_Sub150B, 0, 0, 0 }, \
    { 0xC0207C, "C0A_Sub207C", C0A_Sub207C, 0, 0, 0 }, \
    { 0xC02401, "C0A_Sub2401", C0A_Sub2401, FM | FX, 0, 0 }, \
    { 0xC02196, "C0A_Sub2196", C0A_Sub2196, FM | FX, 0, 0 }, \
    { 0xC02153, "C0A_Sub2153", C0A_Sub2153, FM | FX, 0, 0 }, \
    { 0xC05A73, "C0A_Sub5A73", C0A_Sub5A73, FM | FX, 0, 0 }, \
    { 0xC05B23, "C0A_Sub5B23", C0A_Sub5B23, FM | FX, 0, 0 }, \
    { 0xC05DA7, "C0A_Sub5DA7", C0A_Sub5DA7, FM | FX, 0, 0 }, \
    { 0xC05BAE, "C0A_Sub5BAE", C0A_Sub5BAE, FM | FX, 0, 0 }, \
    { 0xC05F45, "C0A_Sub5F45", C0A_Sub5F45, FM | FX, 0, 0 }, \
    { 0xC05B89, "C0A_Sub5B89", C0A_Sub5B89, FM | FX, 0, 0 }, \
    { 0xC02460, "C0A_Sub2460", C0A_Sub2460, FM | FX, 0, 0 }, \
    { 0xC01D91, "C0A_Sub1D91", C0A_Sub1D91, FM | FX, 0, 0 }, \
    { 0xC00BD6, "C0A_Sub0BD6", C0A_Sub0BD6, 0, 0, NO_SHADOW }, \
    { 0xC00BE5, "C0A_Sub0BD6@BE5", C0A_Sub0BD6, 0, 0, NO_SHADOW }, \
    { 0xC00C04, "C0A_Sub0BD6@C04", C0A_Sub0BD6, 0, 0, NO_SHADOW }, \
    { 0xC00C2A, "C0A_Sub0BD6@C2A", C0A_Sub0BD6, 0, 0, NO_SHADOW }, \
    { 0xC00BDD, "C0A_FadeWaitTop@0BDD", C0A_FadeWaitTop, FM, 0, NO_SHADOW }, \
    { 0xC00BFC, "C0A_FadeWaitTop@0BFC", C0A_FadeWaitTop, FM, 0, NO_SHADOW }, \
    { 0xC00C22, "C0A_FadeWaitTop@0C22", C0A_FadeWaitTop, FM, 0, NO_SHADOW }, \
    { 0xC3A5CE, "C0A_SubC3A5CE", C0A_SubC3A5CE, 0, 0, 0 }, \
    { 0xC3A602, "C0A_SubC3A5CE@602", C0A_SubC3A5CE, 0, 0, NO_SHADOW }, \
    { 0xC3A624, "C0A_SubC3A5CE@624", C0A_SubC3A5CE, 0, 0, NO_SHADOW }, \
    { 0xC0FD80, "C0A_ScriptJump", C0A_ScriptJump, 0, 0, 0 }, \
    { 0xC02526, "C0A_Sub2526", C0A_Sub2526, FM | FX, 0, 0 }, \
    { 0xC024FB, "C0A_Sub24FB", C0A_Sub24FB, FX, 0, 0 }, \
    { 0xC02532, "C0A_Sub2532", C0A_Sub2532, FM | FX, 0, 0 }, \
    { 0xC0F708, "C0A_SubF708", C0A_SubF708, FM | FX, 0, 0 }, \
    { 0xC0D504, "C0A_SubD504", C0A_SubD504, FM | FX, 0, 0 }, \
    { 0xC0CD2C, "C0A_SubCD2C", C0A_SubCD2C, FM | FX, 0, 0 }, \
    { 0xC0CDF1, "C0A_SubCDF1", C0A_SubCDF1, FM | FX, 0, 0 }, \
    { 0xC0CD53, "C0A_SubCD53", C0A_SubCD53, FM | FX, 0, 0 }, \
    { 0xC0C54B, "C0A_SubC54B", C0A_SubC54B, FM | FX, 0, 0 }, \
    { 0xC0C5DB, "C0A_SubC5DB", C0A_SubC5DB, FM | FX, 0, 0 }, \
    { 0xC0C843, "C0A_SubC843", C0A_SubC843, FM | FX, 0, 0 }, \
    { 0xC0CC97, "C0A_SubCC97", C0A_SubCC97, FM | FX, 0, 0 }, \
    { 0xC0CE32, "C0A_SubCE32", C0A_SubCE32, FM | FX, 0, 0 }, \
    { 0xC0C990, "C0A_SubC990", C0A_SubC990, FM | FX, 0, 0 }, \
    { 0xC0AE25, "C0A_SubAE25", C0A_SubAE25, FX, 0, 0 }, \
    { 0xC08282, "C0A_Sub8282", C0A_Sub8282, FM | FX, 0, 0 }, \
    { 0xC0F354, "C0A_SubF354", C0A_SubF354, FX, 0, 0 }, \
    { 0xC0F52B, "C0A_SubF52B", C0A_SubF52B, FM | FX, 0, 0 }, \
    { 0xC0A6FD, "C0A_SubA6FD", C0A_SubA6FD, FM | FX, 0, 0 }, \
    { 0xC0FDEF, "C0A_SubFDEF", C0A_SubFDEF, FM | FX, 0, 0 }, \
    { 0xC0C88B, "C0A_SubC88B", C0A_SubC88B, FM | FX, 0, 0 }, \
    { 0xC0C8C8, "C0A_SubC8C8", C0A_SubC8C8, FM | FX, 0, 0 }, \
    { 0xC0C905, "C0A_SubC905", C0A_SubC905, FM | FX, 0, 0 }, \
    { 0xC0C942, "C0A_SubC942", C0A_SubC942, FM | FX, 0, 0 }, \
    { 0xC0C86D, "C0A_SubC86D", C0A_SubC86D, FM | FX, 0, 0 }, \
    { 0xC0C97F, "C0A_SubC97F", C0A_SubC97F, FM | FX, 0, 0 }, \
    { 0xC0C9A8, "C0A_SubC9A8", C0A_SubC9A8, FM | FX, 0, 0 }, \
    { 0xC0AED4, "C0A_SubAED4", C0A_SubAED4, FM | FX, 0, 0 }, \
    { 0xC0B2DE, "C0A_SubB2DE", C0A_SubB2DE, FM | FX, 0, 0 }, \
    { 0xC0B854, "C0A_SubB854", C0A_SubB854, FM | FX, 0, 0 }, \
    { 0xC0B40C, "C0A_SubB40C", C0A_SubB40C, FM | FX, 0, 0 }, \
    { 0x00FA27, "C0A_SubFA27", C0A_SubFA27, FM | FX, 0, 0 }, \
    { 0x00FA39, "C0A_SubFA39", C0A_SubFA39, FM | FX, 0, 0 }, \
    { 0xC0F415, "C0A_SubF415", C0A_SubF415, FM | FX, 0, 0 }, \
    { 0xC04384, "C0A_Rtl4384", C0A_SubRtl, 0, 0, 0 }, \
    { 0xC05762, "C0A_Rtl5762", C0A_SubRtl, 0, 0, 0 }, \
    { 0xC06615, "C0A_Rtl6615", C0A_SubRtl, 0, 0, 0 }, \
    { 0xC03747, "C0A_Rtl3747", C0A_SubRtl, 0, 0, 0 }, \
    { 0xC08281, "C0A_Rtl8281", C0A_SubRtl, 0, 0, 0 }, \
    { 0xC0F428, "C0A_SubF428", C0A_SubF428, FM | FX, 0, 0 }, \
    { 0xC0E076, "C0A_SubE076", C0A_SubE076, FM | FX, 0, 0 }, \
    { 0xC06301, "C0A_Rtl6301", C0A_SubRtl, 0, 0, 0 }, \
    { 0xC06302, "C0A_Sub6302", C0A_Sub6302, 0, 0, 0 }, \
    { 0xC06743, "C0A_Sub6743", C0A_Sub6743, FM | FX, 0, 0 }, \
    { 0xC06766, "C0A_Sub6766", C0A_Sub6766, FM | FX, 0, 0 }, \
    { 0xC06789, "C0A_Sub6789", C0A_Sub6789, FM | FX, 0, 0 }, \
    { 0xC067A6, "C0A_Sub67A6", C0A_Sub67A6, FM | FX, 0, 0 }, \
    { 0xC067C3, "C0A_Sub67C3", C0A_Sub67C3, FM | FX, 0, 0 }, \
    { 0xC06819, "C0A_Sub6819", C0A_Sub6819, FM | FX, 0, 0 }, \
    { 0xC06852, "C0A_Sub6852", C0A_Sub6852, FM | FX, 0, 0 }, \
    { 0xC068B6, "C0A_Sub68B6", C0A_Sub68B6, FM | FX, 0, 0 }, \
    { 0xC06616, "C0A_Sub6616", C0A_Sub6616, FM | FX, 0, 0 }, \
    { 0xC066F5, "C0A_Sub66F5", C0A_Sub66F5, FM | FX, 0, 0 }, \
    { 0xC06658, "C0A_Sub6658", C0A_Sub6658, FM | FX, 0, 0 }, \
    { 0xC0D843, "C0A_SubD843", C0A_SubD843, FM | FX, 0, 0 }, \
    { 0xC0F4A1, "C0A_SubF4A1", C0A_SubF4A1, FM | FX, 0, 0 }, \
    { 0xC0DD9B, "C0A_SubDD9B", C0A_SubDD9B, FX, 0, 0 }, \
    { 0xC0DDF7, "C0A_SubDDF7", C0A_SubDDF7, FM | FX, 0, 0 }, \
    { 0xC0F60E, "C0A_SubF60E", C0A_SubF60E, FM | FX, 0, 0 }, \
    { 0xC0CBF2, "C0A_SubCBF2", C0A_SubCBF2, FM | FX, 0, 0 }, \
    { 0xC02631, "C0A_Sub2631", C0A_Sub2631, FM | FX, 0, 0 }, \
    { 0xC02675, "C0A_Sub2675", C0A_Sub2675, FX, 0, 0 }, \
    { 0xC08302, "C0A_Sub8302", C0A_Sub8302, FX, 0, 0 }, \
    { 0xC03E78, "C0A_Sub3E78", C0A_Sub3E78, FM | FX, 0, 0 }, \
    { 0xC03E8A, "C0A_Sub3E8A", C0A_Sub3E8A, FM | FX, 0, 0 }, \
    { 0xC0804C, "C0A_Sub804C", C0A_Sub804C, FM | FX, 0, 0 }, \
    { 0xC03C38, "C0A_Sub3C38", C0A_Sub3C38, FM | FX, 0, 0 }, \
    { 0xC03AD0, "C0A_Sub3AD0", C0A_Sub3AD0, FM | FX, 0, 0 }, \
    { 0xC03B2A, "C0A_Sub3B2A", C0A_Sub3B2A, FM | FX, 0, 0 }, \
    { 0xC03B84, "C0A_Sub3B84", C0A_Sub3B84, FM | FX, 0, 0 }, \
    { 0xC03BDE, "C0A_Sub3BDE", C0A_Sub3BDE, FM | FX, 0, 0 }, \
    { 0xC03A92, "C0A_Sub3A92", C0A_Sub3A92, FM | FX, 0, 0 }, \
    { 0xC0CCE6, "C0A_SubCCE6", C0A_SubCCE6, FM | FX, 0, 0 }, \
    { 0xC0E318, "C0A_SubE318", C0A_SubE318, FM | FX, 0, 0 }, \
    { 0xC0E355, "C0A_SubE355", C0A_SubE355, FM | FX, 0, 0 }, \
    { 0xC0E394, "C0A_SubE394", C0A_SubE394, FM | FX, 0, 0 }, \
    { 0xC0E3E7, "C0A_SubE3E7", C0A_SubE3E7, FM | FX, 0, 0 }, \
    { 0xC0E3D3, "C0A_SubE3D3", C0A_SubE3D3, FM | FX, 0, 0 }, \
    { 0xC080EC, "C0A_Sub80EC", C0A_Sub80EC, FX, 0, 0 }, \
    { 0xC08128, "C0A_Sub8128", C0A_Sub8128, FX, 0, 0 }, \
    { 0xC08164, "C0A_Sub8164", C0A_Sub8164, FX, 0, 0 }, \
    { 0xC081A0, "C0A_Sub81A0", C0A_Sub81A0, FX, 0, 0 }, \
    { 0xC081DC, "C0A_Sub81DC", C0A_Sub81DC, FX, 0, 0 }, \
    { 0xC081F1, "C0A_Sub81F1", C0A_Sub81F1, FX, 0, 0 }, \
    { 0xC08206, "C0A_Sub8206", C0A_Sub8206, FX, 0, 0 }, \
    { 0xC0821B, "C0A_Sub821B", C0A_Sub821B, FX, 0, 0 }, \
    { 0xC0D344, "C0A_SubD344", C0A_SubD344, FM | FX, 0, 0 }, \
    { 0xC0D382, "C0A_SubD382", C0A_SubD382, FM | FX, 0, 0 }, \
    { 0xC0D3C0, "C0A_SubD3C0", C0A_SubD3C0, FM | FX, 0, 0 }, \
    { 0xC0D403, "C0A_SubD403", C0A_SubD403, FM | FX, 0, 0 }, \
    { 0xC0D13D, "C0A_SubD13D", C0A_SubD13D, FM | FX, 0, 0 }, \
    { 0xC0D17B, "C0A_SubD17B", C0A_SubD17B, FM | FX, 0, 0 }, \
    { 0xC0D1B9, "C0A_SubD1B9", C0A_SubD1B9, FM | FX, 0, 0 }, \
    { 0xC0D1FC, "C0A_SubD1FC", C0A_SubD1FC, FM | FX, 0, 0 }, \
    { 0xC0D23A, "C0A_SubD23A", C0A_SubD23A, FM | FX, 0, 0 }, \
    { 0xC0D2BC, "C0A_SubD2BC", C0A_SubD2BC, FM | FX, 0, 0 }, \
    { 0xC0D112, "C0A_SubD112", C0A_SubD112, FM | FX, 0, 0 }, \
    { 0xC0D0E7, "C0A_SubD0E7", C0A_SubD0E7, FM | FX, 0, 0 }, \
    { 0xC05A59, "C0A_Sub5A59", C0A_Sub5A59, FM | FX, 0, 0 }, \
    { 0xC0AF7F, "C0A_SubAF7F", C0A_SubAF7F, FM | FX, 0, 0 }, \
    { 0xC0AF97, "C0A_SubAF97", C0A_SubAF97, FM | FX, 0, 0 }, \
    { 0xC0AF76, "C0A_SubAF76", C0A_SubAF76, 0, 0, 0 }, \
    { 0xC0C628, "C0A_SubC628", C0A_SubC628, FM | FX, 0, 0 }, \
    { 0xC0C66E, "C0A_SubC66E", C0A_SubC66E, 0, 0, 0 }, \
    { 0xC0C63D, "C0A_SubC63D", C0A_SubC63D, FM | FX, 0, 0 }, \
    { 0xC0D4BB, "C0A_SubD4BB", C0A_SubD4BB, FM | FX, 0, 0 }, \
    { 0xC03E2B, "C0A_Sub3E2B", C0A_Sub3E2B, FM | FX, 0, 0 }, \
    { 0xC03DD1, "C0A_Sub3DD1", C0A_Sub3DD1, FM | FX, 0, 0 }, \
    { 0xC03CC3, "C0A_Sub3CC3", C0A_Sub3CC3, FM | FX, 0, 0 }, \
    { 0xC03D1D, "C0A_Sub3D1D", C0A_Sub3D1D, FM | FX, 0, 0 }, \
    { 0xC03D77, "C0A_Sub3D77", C0A_Sub3D77, FM | FX, 0, 0 }, \
    { 0xC03C85, "C0A_Sub3C85", C0A_Sub3C85, FM | FX, 0, 0 }, \
    { 0xC03A89, "C0A_Sub3A89", C0A_Sub3A89, 0, 0, 0 }, \
    { 0xC0D441, "C0A_SubD441", C0A_SubD441, FM | FX, 0, 0 }, \
    { 0xC08974, "C0A_Sub8974", C0A_Sub8974, FM | FX, 0, 0 }, \
    { 0xC03761, "C0A_Sub3761", C0A_Sub3761, FM | FX, 0, 0 }, \
    { 0xC03748, "C0A_Sub3748", C0A_Sub3748, FM | FX, 0, 0 }, \
    { 0xC06321, "C0A_Sub6321", C0A_Sub6321, FM | FX, 0, 0 }, \
    { 0xC01CEA, "C0A_Sub1CEA", C0A_Sub1CEA, FM | FX, 0, 0 }, \
    { 0xC069D8, "C0A_Sub69D8", C0A_Sub69D8, FM | FX, 0, 0 }, \
    { 0xC093F6, "C0A_Sub93F6", C0A_Sub93F6, FM | FX, 0, 0 }, \
    { 0xC07EAE, "C0A_Sub7EAE", C0A_Sub7EAE, FM | FX, 0, 0 }, \
    { 0xC07EF3, "C0A_Sub7EF3", C0A_Sub7EF3, FM | FX, 0, 0 }, \
    { 0xC07F38, "C0A_Sub7F38", C0A_Sub7F38, FM | FX, 0, 0 }, \
    { 0xC07F7D, "C0A_Sub7F7D", C0A_Sub7F7D, FM | FX, 0, 0 }, \
    { 0xC07FC2, "C0A_Sub7FC2", C0A_Sub7FC2, FM | FX, 0, 0 }, \
    { 0xC08007, "C0A_Sub8007", C0A_Sub8007, FM | FX, 0, 0 }, \
    { 0xC097A0, "C0A_Sub97A0", C0A_Sub97A0, FM | FX, 0, 0 }, \
    { 0xC02F0A, "C0A_Sub2F0A", C0A_Sub2F0A, FM | FX, 0, 0 }, \
    { 0xC02F1B, "C0A_Sub2F1B", C0A_Sub2F1B, FM | FX, 0, 0 }, \
    { 0xC02BB9, "C0A_Sub2BB9", C0A_Sub2BB9, FM | FX, 0, 0 }, \
    { 0xC02C03, "C0A_Sub2C03", C0A_Sub2C03, FM | FX, 0, 0 }, \
    { 0xC02C59, "C0A_Sub2C59", C0A_Sub2C59, FM | FX, 0, 0 }, \
    { 0xC083C2, "C0A_Sub83C2", C0A_Sub83C2, FM | FX, 0, 0 }, \
    { 0xC0843E, "C0A_Sub843E", C0A_Sub843E, FM | FX, 0, 0 }, \
    { 0x00FD83, "C0A_Rti", C0A_Rti, 0, 0, 0 }, \
    HOOKS_C0A_GEN \
    { 0x00FD84, "C0A_Nmi", C0A_Nmi, 0, 0, 0 },
