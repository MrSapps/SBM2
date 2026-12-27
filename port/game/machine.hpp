// The game's memory and the image of its data. It empties into GameState, field by field (docs/pc-plan.md, stage E).
#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

#include "state.hpp"

struct Machine {
    static constexpr size_t kMemory = 0x20000;

    // The image port/assets makes from the asset files. It has to stay where it is.
    const std::vector<uint8_t> *data = nullptr;
    GameState state;
    alignas(8) uint8_t wram[kMemory] = {};
    uint8_t last = 0;                  // the byte that was last read or written: what a read that nothing answers returns

    // Without side effects.
    uint8_t peek(uint32_t address) const;
    uint8_t read(uint32_t address);
    void write(uint32_t address, uint8_t value);

private:
    uint8_t data_at(uint32_t address) const;
};

// The one that the game runs on, and its memory.
extern Machine *g_machine;
extern uint8_t *g_ram;
void run_on(Machine &machine);

inline uint32_t memory_offset(uint32_t address) { return (address & 0xFF0000) >= 0x7E0000 ? address & 0x1FFFF : address & 0x1FFF; }

uint8_t peek8(uint32_t address);
uint16_t peek16(uint32_t address);
uint32_t peek24(uint32_t address);
uint8_t read8(uint32_t address);
uint16_t read16(uint32_t address);
void write8(uint32_t address, uint8_t value);
void write16(uint32_t address, uint16_t value);
