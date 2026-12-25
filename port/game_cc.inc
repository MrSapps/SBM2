/* Routines translated by the cc work item (see docs/port-parallel.md, round 2).
 * Included by game.c after the shared helpers. Banks CC and C3. */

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

/* CC:E90F  Colour channel step (8-bit A = target channel, $41 = source, $44 = target, $40 = step,
 * X = slot of the fade table at $7F:1002): returns the new channel in A. */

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

/* --- boss code (bank CC): X = the boss object in low WRAM ($001000...), D = 0 --- */
#define BX16(x, off) ram16((uint16_t)((x) + (off)))
#define BX16_SET(x, off, v) ram16_set((uint16_t)((x) + (off)), (v))

#define HOOKS_CC \
    { 0xCC2CB8, "CC2CB8", CC2CB8, FX, 0, 0 }, \
    { 0xCC7D2F, "CC7D2F", CC7D2F, FX, 0, 0 }, \
    { 0xCC1ABA, "DrawDigitRow", Scenes_DrawDigitRow, FX, 0, 0 }, \
    { 0xCC29DF, "CC29DF", CC29DF, FX, 0, 0 }, \
    { 0xCC28FC, "CC28FC", CC28FC, FX, 0, 0 }, \
    { 0xCC4471, "ListCursorStepHorizontal", Scenes_ListCursorStepHorizontal, 0, 0, MENU_IGN }, \
    { 0xCC6BAE, "ListCursorStepVertical", Scenes_ListCursorStepVertical, 0, 0, MENU_IGN }, \
    { 0xCC66E0, "OptionRowStepFloor", Scenes_OptionRowStepFloor, 0, 0, MENU_IGN }, \
    { 0xCC689B, "OptionRowStepFloorB", Scenes_OptionRowStepFloorB, 0, 0, MENU_IGN }, \
    { 0xCC6563, "OptionRowStep", Scenes_OptionRowStep, 0, 0, MENU_IGN }, \
    { 0xCC19E0, "PasswordDigitStep", Scenes_PasswordDigitStep, 0, 0, 0 }, \
    { 0xCC61AA, "RecordCountStep", Scenes_RecordCountStep, 0, 0, MENU_IGN }, \
    { 0xCC29C5, "CC29C5", CC29C5, 0, 0, 0 }, \
    { 0xCC2AB3, "CC2AB3", CC2AB3, 0, 0, 0 }, \
    { 0xCC292B, "CC292B", CC292B, 0, 0, 0 }, \
    { 0xCC2C91, "CC2C91", CC2C91, 0, 0, 0 }, \
    { 0xCC2BA8, "CC2BA8", CC2BA8, 0, 0, 0 }, \
    { 0xCC2B01, "CC2B01", CC2B01, FX, 0, 0 }, \
    { 0xCC2BC2, "CC2BC2", CC2BC2, FX, 0, 0 }, \
    { 0xCC2952, "CC2952", CC2952, FX, 0, 0 }, \
    { 0xCC1AA0, "DrawPasswordDigits", Scenes_DrawPasswordDigits, FX, 0, 0 }, \
    { 0xCC1A9C, "PasswordRedrawMove", Scenes_PasswordRedrawMove, FX, 0, 0 }, \
    { 0xCC7CFC, "CC7CFC", CC7CFC, FX, 0, 0 },
