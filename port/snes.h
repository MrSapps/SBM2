/* What is left of the machine (docs/pc-plan.md: goes with stage E): the game's memory and the image of its data. */
#ifndef SNES_H
#define SNES_H
#include <stdint.h>

typedef struct Snes {
    uint8_t *rom;
    uint32_t rom_size;
    uint8_t wram[0x20000];
    uint8_t mdr;                /* what was last on the data bus: what a read that nothing answers returns */
} Snes;

/* The image port/assets makes from the asset files; copied. Returns 0 on success. */
int snes_load_image(Snes *s, const uint8_t *image, uint32_t size);
/* Power-on: the memory is zero. */
void snes_power(Snes *s);
/* Memory without side effects. */
uint8_t snes_peek(const Snes *s, uint32_t addr);
uint8_t snes_read(Snes *s, uint32_t addr);
void snes_write(Snes *s, uint32_t addr, uint8_t v);

#endif
