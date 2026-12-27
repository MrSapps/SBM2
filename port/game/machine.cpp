#include "machine.hpp"

namespace {

constexpr uint32_t kEverywhere = 0xFFFFFF, kLowMemory = 0x2000;

bool in_memory(uint32_t address) { return (address >> 16 & 0xFE) == 0x7E; }
bool in_data(uint32_t address) { return !in_memory(address) && (address & 0x408000); }

}  // namespace

Machine *g_machine;
uint8_t *g_ram;
GameState *g_state;

void run_on(Machine &machine) {
    g_machine = &machine;
    g_ram = machine.wram;
    g_state = &machine.state;
}

uint8_t Machine::data_at(uint32_t address) const {
    constexpr uint32_t kTwoMegabytes = 0x200000;
    const uint32_t size = uint32_t(data->size());
    uint32_t at = address & 0x3FFFFF;
    while (at >= size) at -= size > kTwoMegabytes ? kTwoMegabytes : size;
    return (*data)[at];
}

uint8_t Machine::peek(uint32_t address) const {
    if (in_memory(address)) return wram[address & 0x1FFFF];
    if (in_data(address)) return data_at(address);
    const uint16_t low = uint16_t(address);
    return low < kLowMemory ? wram[low] : 0;
}

uint8_t Machine::read(uint32_t address) {
    if (in_memory(address) || in_data(address) || uint16_t(address) < kLowMemory) last = peek(address);
    return last;
}

void Machine::write(uint32_t address, uint8_t value) {
    last = value;
    if (in_memory(address)) wram[address & 0x1FFFF] = value;
    else if (!in_data(address) && uint16_t(address) < kLowMemory) wram[uint16_t(address)] = value;
}

uint8_t peek8(uint32_t a) { return g_machine->peek(a & kEverywhere); }
uint16_t peek16(uint32_t a) { return uint16_t(peek8(a) | peek8(a + 1) << 8); }
uint32_t peek24(uint32_t a) { return peek16(a) | uint32_t(peek8(a + 2)) << 16; }
uint8_t read8(uint32_t a) { return g_machine->read(a & kEverywhere); }
uint16_t read16(uint32_t a) {
    const uint8_t low = read8(a);
    return uint16_t(low | read8(a + 1) << 8);
}
void write8(uint32_t a, uint8_t v) { g_machine->write(a & kEverywhere, v); }
void write16(uint32_t a, uint16_t v) {
    write8(a, uint8_t(v));
    write8(a + 1, uint8_t(v >> 8));
}
