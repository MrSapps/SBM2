/* What is left of the machine (docs/pc-plan.md: goes with stages D and E): the game's memory, the image of the game's
 * data, and the sound chip's answers to the game. */
#ifndef SNES_H
#define SNES_H
#include <stdint.h>

typedef struct Snes {
    uint8_t *rom;
    uint32_t rom_size;
    uint8_t wram[0x20000];
    uint8_t mdr;                /* what was last on the data bus: what a read that nothing answers returns */
    uint64_t clock;             /* counts on with every access: where in a frame a sound command comes */

    /* the sound chip's side of the four ports, see snes.c */
    uint8_t apu_in[4], apu_out[4];
    uint8_t apu_mode, apu_count;
} Snes;

/* Loads the ROM (a copier header is skipped). Returns 0 on success. */
int snes_load(Snes *s, const char *path);
/* The same from memory (the image port/assets makes from the asset files); copied. */
int snes_load_image(Snes *s, const uint8_t *image, uint32_t size);
/* Power-on: the memory is zero, the sound chip waits for its program. */
void snes_power(Snes *s);
/* Called on each read (write = 0) or write of a sound port (0-3), when set. */
extern void (*snes_apu_tap)(Snes *s, int port, uint8_t v, int write);
/* Memory without side effects. */
uint8_t snes_peek(const Snes *s, uint32_t addr);
/* Memory and sound ports. */
uint8_t snes_read(Snes *s, uint32_t addr);
void snes_write(Snes *s, uint32_t addr, uint8_t v);

#endif
