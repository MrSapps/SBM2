// Typed, named access to the game's WRAM (docs/restructure-plan.md).
//
// WRAM stays the single game state: the 128 KiB image in Machine.wram (g_ram). Nothing here owns memory; these are views over it, so oracle copies and
// savestates stay a memcpy. Addresses come from tools/sbm2/symbols.txt (wram_names.hpp,
// generated); what a module needs beyond that (field offsets of an object, direct page
// variables it uses) is named in the module's own header.
#pragma once
#include <cstdint>
#include <cstring>

#include "machine.hpp"
#include "wram_names.hpp"

namespace wram {

// A little-endian integer in WRAM (reads and writes through memcpy: no alignment assumptions).
template <class T>
class Ref {
public:
    explicit Ref(uint8_t *p) : p_(p) {}
    T &word() const { return *reinterpret_cast<T *>(p_); }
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
inline uint8_t *ptr(uint32_t a) { return g_ram + memory_offset(a); }
inline Ref<uint8_t> u8(uint32_t a) { return Ref<uint8_t>(ptr(a)); }
inline Ref<uint16_t> u16(uint32_t a) { return Ref<uint16_t>(ptr(a)); }
// A 24-bit pointer stored in WRAM (low, high, bank).
inline uint32_t ptr24(uint32_t a) { return uint32_t(u16(a)) | uint32_t(u8(a + 2)) << 16; }

// ROM data, read at run time (never copied into the source).
inline uint8_t rom8(uint32_t a) { return peek8(a); }
inline uint16_t rom16(uint32_t a) { return peek16(a); }
inline uint32_t rom24(uint32_t a) { return peek24(a); }

}  // namespace wram

// What is on a cell, what lies under it, whether a blast reaches it; and the picture with a number, now and as it was
// when the stage began.
namespace cells {
inline CellMaps &maps() { return g_state->field.maps; }
inline uint16_t &tile(uint16_t cell) { return maps().at(maps().tiles, cell); }
inline uint16_t &under(uint16_t cell) { return maps().at(maps().tiles + CellMaps::kCells, cell); }
inline uint16_t &blast(uint16_t cell) { return maps().at(maps().blasts, cell); }
inline uint16_t &picture(uint16_t number) { return maps().at(maps().pictures, number); }
inline uint16_t &first_picture(uint16_t number) { return maps().at(maps().pictures + CellMaps::kCells, number); }
}  // namespace cells
