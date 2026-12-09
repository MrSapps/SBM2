// Typed, named access to the game's WRAM (docs/restructure-plan.md).
//
// WRAM stays the single game state: the 128 KiB image in Snes.wram (g_ram while a hook or
// module runs). Nothing here owns memory; these are views over it, so oracle copies and
// savestates stay a memcpy. Addresses come from tools/sbm2/symbols.txt (wram_names.hpp,
// generated); what a module needs beyond that (field offsets of an object, direct page
// variables it uses) is named in the module's own header.
#pragma once
#include <cstdint>
#include <cstring>

extern "C" {
#include "hook.h"
}
#include "wram_names.hpp"

namespace wram {

// A little-endian integer in WRAM (reads and writes through memcpy: no alignment assumptions).
template <class T>
class Ref {
public:
    explicit Ref(uint8_t *p) : p_(p) {}
    operator T() const { T v; std::memcpy(&v, p_, sizeof v); return v; }
    Ref &operator=(T v) { std::memcpy(p_, &v, sizeof v); return *this; }
    Ref &operator=(const Ref &o) { return *this = static_cast<T>(o); }
    Ref &operator|=(T v) { return *this = static_cast<T>(*this | v); }
    Ref &operator&=(T v) { return *this = static_cast<T>(*this & v); }
    Ref &operator^=(T v) { return *this = static_cast<T>(*this ^ v); }
    Ref &operator+=(T v) { return *this = static_cast<T>(*this + v); }
    Ref &operator-=(T v) { return *this = static_cast<T>(*this - v); }
    Ref &operator++() { return *this += 1; }
    Ref &operator--() { return *this -= 1; }

private:
    uint8_t *p_;
};

// 24-bit address ($7E/$7F, or $00-$3F:0000-1FFF) -> WRAM byte.
inline uint8_t *ptr(uint32_t a) { return g_ram + ram_ofs(a); }
inline Ref<uint8_t> u8(uint32_t a) { return Ref<uint8_t>(ptr(a)); }
inline Ref<uint16_t> u16(uint32_t a) { return Ref<uint16_t>(ptr(a)); }
// A 24-bit pointer stored in WRAM (low, high, bank).
inline uint32_t ptr24(uint32_t a) { return uint32_t(u16(a)) | uint32_t(u8(a + 2)) << 16; }

// ROM data, read at run time (never copied into the source).
inline uint8_t rom8(uint32_t a) { return PeekLong8(a); }
inline uint16_t rom16(uint32_t a) { return PeekLong16(a); }
inline uint32_t rom24(uint32_t a) { return PeekLong24(a); }

// A 16-bit value reached through the bus (ReadLong16/WriteLong16): the cell maps are indexed by
// cell offsets that can run off the map (a flame past the border), and the original's access
// then lands wherever the bus puts it (ROM mirror, ignored write), not inside WRAM. A read of an
// address nothing answers returns what was last on the data bus: with `lda.l base,x` that is the
// last byte of the instruction, the bank of the base.
class BusRef16 {
public:
    BusRef16(uint32_t base, uint16_t offset) : a_(base + offset), bank_(uint8_t(base >> 16)) {}
    operator uint16_t() const { SetOpenBus(bank_); return ReadLong16(a_); }
    BusRef16 &operator=(uint16_t v) { WriteLong16(a_, v); return *this; }
    BusRef16 &operator=(const BusRef16 &o) { return *this = static_cast<uint16_t>(o); }

private:
    uint32_t a_;
    uint8_t bank_;
};

// The 32 x 32 cell maps (2 bytes per cell, rows $80 apart; the cell offset is a byte offset).
inline BusRef16 tile(uint16_t cell) { return BusRef16(addr::TileMap, cell); }
inline BusRef16 tile_gfx(uint16_t cell) { return BusRef16(0x7FA000u, cell); }
inline BusRef16 tile_gfx_saved(uint16_t cell) { return BusRef16(0x7FB000u, cell); }
inline BusRef16 cell_item(uint16_t cell) { return BusRef16(addr::CellItems, cell); }
inline BusRef16 blast_map(uint16_t cell) { return BusRef16(addr::BlastMap, cell); }

}  // namespace wram
