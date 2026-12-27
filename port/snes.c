/* See snes.h. */
#include "snes.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void (*snes_apu_tap)(Snes *s, int port, uint8_t v, int write);

static uint8_t rom_byte(const Snes *s, uint32_t addr)
{
    uint32_t o = addr & 0x3FFFFF;
    while (o >= s->rom_size) o -= s->rom_size > 0x200000 ? 0x200000 : s->rom_size;
    return s->rom[o];
}

/* --- the sound chip's answers: all at once, there is no time within a frame --- */
enum { WAITS, LOADS, PLAYS };

static void apu_restart(Snes *s)
{
    s->apu_mode = WAITS;
    s->apu_out[0] = 0xAA;
    s->apu_out[1] = 0xBB;
    s->apu_out[2] = s->apu_out[3] = 0;
}

static void apu_write(Snes *s, int port, uint8_t v)
{
    s->apu_in[port] = v;
    switch (s->apu_mode) {
    case WAITS:
        if (port != 0 || v != 0xCC) break;
        /* the kick is a block command */
        /* fall through */
    case LOADS:
        if (port != 0) break;
        s->apu_out[0] = v;
        if (s->apu_mode == LOADS && v == s->apu_count) {
            s->apu_count++;
            break;
        }
        s->apu_count = 0;
        s->apu_mode = LOADS;
        if (s->apu_in[1] == 0) {
            s->apu_mode = PLAYS;
            s->apu_out[2] = s->apu_out[3] = 0xAA;
        }
        break;
    case PLAYS:
        if ((port == 0 && v == 0xFF) || (port == 1 && v == 0x10)) apu_restart(s);
        else if (port < 2) s->apu_out[port] = v ^ 0x80;
        break;
    }
}

/* --- memory map --- */
static int is_port(uint32_t addr)
{
    return !(addr >> 16 & 0x40) && (addr & 0xFFFF) >= 0x2140 && (addr & 0xFFFF) < 0x2180;
}

uint8_t snes_read(Snes *s, uint32_t addr)
{
    uint8_t b = addr >> 16;
    uint16_t a = addr;
    s->clock += 8;
    if (is_port(addr)) {
        s->mdr = s->apu_out[a & 3];
        if (snes_apu_tap) snes_apu_tap(s, a & 3, s->mdr, 0);
    } else if ((b & 0x40) || (a & 0x8000) || a < 0x2000) {
        s->mdr = snes_peek(s, addr);
    }
    return s->mdr;
}

void snes_write(Snes *s, uint32_t addr, uint8_t v)
{
    uint8_t b = addr >> 16;
    uint16_t a = addr;
    s->clock += 8;
    s->mdr = v;
    if ((b & 0xFE) == 0x7E) s->wram[addr & 0x1FFFF] = v;
    else if ((b & 0x40) || (a & 0x8000)) return;
    else if (a < 0x2000) s->wram[a] = v;
    else if (is_port(addr)) {
        if (snes_apu_tap) snes_apu_tap(s, a & 3, v, 1);
        apu_write(s, a & 3, v);
    }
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

int snes_load(Snes *s, const char *path)
{
    memset(s, 0, sizeof *s);
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    long skip = size % 1024 == 512 ? 512 : 0;
    fseek(f, skip, SEEK_SET);
    size -= skip;
    if (size <= 0x10000) { fclose(f); return -1; }
    s->rom = malloc(size);
    s->rom_size = size;
    size_t got = fread(s->rom, 1, size, f);
    fclose(f);
    return got == (size_t)size ? 0 : -1;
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
    memset(s->apu_in, 0, sizeof s->apu_in);
    s->mdr = 0;
    s->clock = 0;
    s->apu_count = 0;
    apu_restart(s);
}
