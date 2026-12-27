/* What the game code still asks of the emulated machine (docs/pc-plan.md: goes with stages C to E): memory, the
 * tables of the ROM image and the video, sound and pad registers. There is one machine at a time. */
#ifndef BUS_H
#define BUS_H
#include <stdint.h>
#include "snes.h"

extern Snes *g_snes;
extern uint8_t *g_ram;

/* The machine that the game runs on from now on. */
void bus_use(Snes *s);

static inline uint32_t ram_ofs(uint32_t a)
{
    return (a & 0xFF0000) >= 0x7E0000 ? a & 0x1FFFF : a & 0x1FFF;
}

uint8_t ReadLong8(uint32_t addr);
uint16_t ReadLong16(uint32_t addr);
void SetOpenBus(uint8_t v);
void WriteLong8(uint32_t addr, uint8_t v);
void WriteLong16(uint32_t addr, uint16_t v);
/* Without side effects. */
uint8_t PeekLong8(uint32_t addr);
uint16_t PeekLong16(uint32_t addr);
uint32_t PeekLong24(uint32_t addr);

#endif
