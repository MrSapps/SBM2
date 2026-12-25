/* Routines translated by the objects work item (see docs/port-parallel.md).
 * Functions first, then a macro listing the hook table entries.
 * Included by game.c after the shared helpers, so obj_r/obj_w/ppu_w/adc16 ... are visible. */

/* --- sprite pieces (C0:9C7B and everything it calls) --- */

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

/* --- random numbers (C0:0CDF Random etc.) --- */

/* --- per-object tick routines --- */

/* --- neighbour bomb scans (C0:AA13, AA93, AB0F, AB8B) --- */

/* --- object script interpreter (C0:249D, loop head C0:24B2) --- */

#define HOOKS_OBJECTS \
    { 0xC0209F, "DmaOamCh4", DmaOamCh4, FM | FX, 0, 0 },
