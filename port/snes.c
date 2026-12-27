/* See snes.h. */
#include "snes.h"

#include <stdlib.h>
#include <string.h>

static uint8_t rom_byte(const Snes *s, uint32_t addr)
{
    uint32_t o = addr & 0x3FFFFF;
    while (o >= s->rom_size) o -= s->rom_size > 0x200000 ? 0x200000 : s->rom_size;
    return s->rom[o];
}

uint8_t snes_read(Snes *s, uint32_t addr)
{
    uint8_t b = addr >> 16;
    uint16_t a = addr;
    if ((b & 0x40) || (a & 0x8000) || a < 0x2000) s->mdr = snes_peek(s, addr);
    return s->mdr;
}

void snes_write(Snes *s, uint32_t addr, uint8_t v)
{
    uint8_t b = addr >> 16;
    uint16_t a = addr;
    s->mdr = v;
    if ((b & 0xFE) == 0x7E) s->wram[addr & 0x1FFFF] = v;
    else if ((b & 0x40) || (a & 0x8000)) return;
    else if (a < 0x2000) s->wram[a] = v;
}

uint8_t snes_peek(const Snes *s, uint32_t addr)
{
    uint8_t b = addr >> 16;
    uint16_t a = addr;
    if ((b & 0xFE) == 0x7E) return s->wram[addr & 0x1FFFF];
    if ((b & 0x40) || (a & 0x8000)) return rom_byte(s, addr);
    if (a < 0x2000) return s->wram[a];
    return 0;
}

int snes_load_image(Snes *s, const uint8_t *image, uint32_t size)
{
    memset(s, 0, sizeof *s);
    if (size <= 0x10000 || !(s->rom = malloc(size))) return -1;
    memcpy(s->rom, image, size);
    s->rom_size = size;
    return 0;
}

void snes_power(Snes *s)
{
    memset(s->wram, 0, sizeof s->wram);
    s->mdr = 0;
}
