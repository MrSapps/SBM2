/* Which bytes of the ROM the game reads, and what for: runs the native game over pad logs or input
 * scripts (as sbm2 --check does) and writes one record per ROM byte. With -p the picture is drawn too:
 * the PPU could read line tables from the ROM (this game's are all in WRAM), but it takes minutes.
 * This is how the asset files are checked for completeness (docs/assets.md).
 *
 * Usage: romuse <rom> <out> <run.inputs | script.txt> [-n frames] [-p]
 * <out>: per ROM byte 4 bytes: kinds (bits below), the B-bus register of the last DMA that read
 * it, and the number + 1 of the routine (g_hooks) that last read it, little-endian. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "hook.h"
#include "native.h"
#include "ppu.h"

enum { USE_CPU = 1, USE_TABLE = 2, USE_DMA = 4, USE_PPU = 8 };

int g_rom_reader;            /* 0 native code, 1 the interpreter, 2 the PPU, $1xx a DMA to $21xx */
static uint8_t *use;
static Snes m;
static Ppu ppu;

void rom_use_note(uint32_t o)
{
    uint8_t *u = use + 4 * (size_t)o;
    if (g_rom_reader & 0x100) { u[0] |= USE_DMA; u[1] = (uint8_t)g_rom_reader; }
    else u[0] |= g_rom_reader == 1 ? USE_CPU : g_rom_reader == 2 ? USE_PPU : USE_TABLE;
    if (g_rom_reader == 1) return;
    int h = g_last_hook + 1;
    u[2] = (uint8_t)h;
    u[3] = (uint8_t)(h >> 8);
}

int main(int argc, char **argv)
{
    if (argc < 4) { fprintf(stderr, "usage: romuse <rom> <out> <run.inputs | script.txt> [-n frames] [-p]\n"); return 2; }
    long frames = -1;
    int draw = 0;
    for (int i = 4; i < argc; i++) {
        if (!strcmp(argv[i], "-p")) draw = 1;
        else if (!strcmp(argv[i], "-n") && i + 1 < argc) frames = atol(argv[++i]);
    }
    use = calloc(4, 0x400000);
    if (!use || snes_load(&m, argv[1])) { fprintf(stderr, "can't load %s\n", argv[1]); return 2; }
    snes_power(&m);
    m.framestep = 1;
    size_t l = strlen(argv[3]);
    if (l > 7 && !strcmp(argv[3] + l - 7, ".inputs")) {
        FILE *f = fopen(argv[3], "rb");
        if (!f) { fprintf(stderr, "can't read %s\n", argv[3]); return 2; }
        fseek(f, 0, SEEK_END);
        long size = ftell(f);
        rewind(f);
        uint8_t *b = malloc(size);
        uint16_t *log = malloc(size);
        if (!b || !log || fread(b, 1, size, f) != (size_t)size) { fprintf(stderr, "can't read %s\n", argv[3]); return 2; }
        fclose(f);
        for (long i = 0; i < size / 2; i++) { log[i] = b[2 * i] | b[2 * i + 1] << 8; if (log[i] & 0xF) m.pad_markers = 1; }
        free(b);
        m.pads = log;
        m.npads = (uint32_t)(size / 2);
    } else {
        uint32_t n = 0;
        m.input = snes_load_input(argv[3], &n);
        if (!m.input) { fprintf(stderr, "can't read %s\n", argv[3]); return 2; }
        m.input_len = n;
        if (frames < 0) frames = n;
    }
    hook_install(&m, NULL);
    if (draw) m.ppu_state = &ppu;
    long done = 0;
    while (frames < 0 || done < frames) {
        if (native_run_frame(&m)) { fprintf(stderr, "stuck at frame %ld\n", done); break; }
        if (m.pads && m.pad_pos >= m.npads) break;
        done++;
        if (!draw) continue;
        g_rom_reader = 2;
        ppu_vblank(&m);
        for (int y = 1; y <= 224; y++) ppu_line(&m, y);
        g_rom_reader = 0;
    }
    FILE *f = fopen(argv[2], "wb");
    if (!f || fwrite(use, 4, m.rom_size, f) != m.rom_size || fclose(f)) { fprintf(stderr, "can't write %s\n", argv[2]); return 1; }
    long n[4] = {0};
    for (uint32_t i = 0; i < m.rom_size; i++) for (int k = 0; k < 4; k++) n[k] += use[4 * i] >> k & 1;
    printf("%ld frames; bytes read: %ld by the interpreter, %ld by the game, %ld by DMA, %ld by the PPU, of %u\n",
           done, n[0], n[1], n[2], n[3], m.rom_size);
    return 0;
}
