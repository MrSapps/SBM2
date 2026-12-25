/* Routines translated by the objects work item (see docs/port-parallel.md).
 * Functions first, then a macro listing the hook table entries.
 * Included by game.c after the shared helpers, so obj_r/obj_w/ppu_w/adc16 ... are visible. */

/* --- sprite pieces (C0:9C7B and everything it calls) --- */

/* --- object scene-direction flags (C0:22E2, C0:2357, C0:23AD) --- */

/* --- PPU register writers --- */

/* --- scene setup (C0:0000) --- */

/* --- object control flags (C0:A8D3 ...) --- */

#define NormalGameFlag_dp 0xBC

/* --- stage map decoding (C0:F672, C0:F840, C0:F1F5) --- */

/* --- random numbers (C0:0CDF Random etc.) --- */

/* --- per-object tick routines --- */

/* --- neighbour bomb scans (C0:AA13, AA93, AB0F, AB8B) --- */

/* --- object script interpreter (C0:249D, loop head C0:24B2) --- */

#define HOOKS_OBJECTS
