// The console's registers, for the modules that draw: writes, and a DMA through one of its channels.
#pragma once
#include <cstdint>

extern "C" {
#include "hook.h"
}

namespace hw {

inline void write(uint16_t reg, uint8_t v) { WriteLong8(reg, v); }
// A register that takes two bytes, one after the other.
inline void write_twice(uint16_t reg, uint16_t v) { write(reg, uint8_t(v)); write(reg, uint8_t(v >> 8)); }
// Two registers in a row.
inline void write16(uint16_t reg, uint16_t v) { write(reg, uint8_t(v)); write(uint16_t(reg + 1), uint8_t(v >> 8)); }

struct Dma {
    uint8_t channel, mode;
    uint8_t port;             // the register at $2100 + port it goes to
    uint32_t source;
    uint16_t bytes;
};
void run(const Dma &dma);

}  // namespace hw
