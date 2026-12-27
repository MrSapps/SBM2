/* The game's way to the emulated machine: see bus.h. */
#include "bus.h"

Snes *g_snes;
uint8_t *g_ram;

void bus_use(Snes *s) { g_snes = s; g_ram = s->wram; }

uint8_t ReadLong8(uint32_t a) { return snes_read(g_snes, a & 0xFFFFFF); }
void SetOpenBus(uint8_t v) { g_snes->mdr = v; }
uint16_t ReadLong16(uint32_t a) { uint16_t lo = ReadLong8(a); return lo | ReadLong8(a + 1) << 8; }
void WriteLong8(uint32_t a, uint8_t v) { snes_write(g_snes, a & 0xFFFFFF, v); }
void WriteLong16(uint32_t a, uint16_t v) { WriteLong8(a, v); WriteLong8(a + 1, v >> 8); }
uint8_t PeekLong8(uint32_t a) { return snes_peek(g_snes, a & 0xFFFFFF); }
uint16_t PeekLong16(uint32_t a) { return PeekLong8(a) | PeekLong8(a + 1) << 8; }
uint32_t PeekLong24(uint32_t a) { return PeekLong16(a) | (uint32_t)PeekLong8(a + 2) << 16; }
