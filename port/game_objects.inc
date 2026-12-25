/* Routines translated by the objects work item (see docs/port-parallel.md).
 * Functions first, then a macro listing the hook table entries.
 * Included by game.c after the shared helpers, so obj_r/obj_w/ppu_w/adc16 ... are visible. */

/* --- sprite pieces (C0:9C7B and everything it calls) --- */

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

/* --- object scene-direction flags (C0:22E2, C0:2357, C0:23AD) --- */

/* --- PPU register writers --- */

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

/* --- object control flags (C0:A8D3 ...) --- */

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

/* --- per-object tick routines --- */

/* --- neighbour bomb scans (C0:AA13, AA93, AB0F, AB8B) --- */

/* --- object script interpreter (C0:249D, loop head C0:24B2) --- */

#define HOOKS_OBJECTS_B \
    { 0xC0F672, "DecodeMapRuns76", DecodeMapRuns76, FM | FX, 0, 0 }, \
    { 0xC0F840, "DecodeMapRuns70", DecodeMapRuns70, FM | FX, 0, 0 }, \
    { 0xC0F1F5, "CopyCellMaps", CopyCellMaps, FM | FX, 0, 0 },
#define HOOKS_OBJECTS \
    { 0xC0F085, "CellMapsA", Stage_CellBitmapsA, FM | FX, 0, 0 }, \
    { 0xC0F14E, "CellMapsB", Stage_CellBitmapsB, FM | FX, 0, 0 }, \
    { 0xC0209F, "DmaOamCh4", DmaOamCh4, FM | FX, 0, 0 }, \
    HOOKS_OBJECTS_B
