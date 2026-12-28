// The game's tables: animations, pictures, colours, maps, tunes and lists of numbers. The code knows each by its
// name; loading the asset files says where it is.
#pragma once
#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace data {

enum class Name : uint16_t {
#define DATA(name) name,
#include "data_names.def"
#undef DATA
};
constexpr size_t kNames = 0
#define DATA(name) +1
#include "data_names.def"
#undef DATA
    ;

extern uint32_t places[kNames];            // filled in by the loader
inline uint32_t at(Name name) { return places[size_t(name)]; }

// All of them, one after another: `at` is where one of its bytes is, as the tables themselves say it. The first is
// far from 0, so that no place looks like a small number (lists of pictures tell a wait from a place by that).
constexpr uint32_t kFirst = 0xC00000;
extern const uint8_t *bytes;               // (set by the loader too)
extern uint32_t size;
inline bool holds(uint32_t place) { return place >= kFirst && place - kFirst < size; }
inline uint8_t byte(uint32_t at) { return at - kFirst < size ? bytes[at - kFirst] : uint8_t(0); }
inline uint16_t word(uint32_t at) { return uint16_t(byte(at) | byte(at + 1) << 8); }
inline uint32_t place(uint32_t at) { return word(at) | uint32_t(byte(at + 2)) << 16; }     // of something else
inline uint8_t byte(Name table, uint32_t offset = 0) { return byte(at(table) + offset); }
inline uint16_t word(Name table) { return word(at(table)); }
inline uint32_t place(Name table) { return place(at(table)); }

// Two words that belong together: a point, a speed across and down.
struct Pair {
    uint16_t x, y;
};
inline Pair pair(uint32_t at) { return {word(at), word(at + 2)}; }

// Tables by number: of words, of pairs, of places that take four bytes each, and of places that take three.
struct Words {
    uint32_t first;
    uint16_t operator[](uint32_t n) const { return word(first + 2 * n); }
};
struct Places {
    uint32_t first;
    uint32_t operator[](uint32_t n) const { return place(first + 4 * n); }
};
struct Pairs {
    uint32_t first;
    Pair operator[](uint32_t n) const { return pair(first + 4 * n); }
};
struct PackedPlaces {
    uint32_t first;
    uint32_t operator[](uint32_t n) const { return place(first + 3 * n); }
};
inline Words words(uint32_t table) { return {table}; }
inline Words words(Name table) { return {at(table)}; }
inline Places places_in(uint32_t table) { return {table}; }
inline Places places_in(Name table) { return {at(table)}; }
inline Pairs pairs(uint32_t table) { return {table}; }
inline Pairs pairs(Name table) { return {at(table)}; }
inline PackedPlaces packed_places(uint32_t table) { return {table}; }
inline PackedPlaces packed_places(Name table) { return {at(table)}; }

// Reads what is stored one after the other.
class Reader {
public:
    explicit Reader(uint32_t at) : at_(at) {}
    uint32_t at() const { return at_; }
    uint8_t byte() { return data::byte(at_++); }
    uint16_t word() { at_ += 2; return data::word(at_ - 2); }
    uint32_t place() { at_ += 3; return data::place(at_ - 3); }
    Pair pair() { at_ += 4; return data::pair(at_ - 4); }
    void skip(uint32_t bytes) { at_ += bytes; }

private:
    uint32_t at_;
};

// Some tables give places in 16 bits: they are in the same 64 KB as the table.
inline uint32_t beside(uint32_t table, uint16_t place) { return (table & 0xFF0000) | place; }

// A table, for constants and records that say which one they use.
class Ref {
public:
    constexpr Ref(Name name) : name_(name) {}
    operator uint32_t() const { return at(name_); }
    template <class T, class = std::enable_if_t<std::is_arithmetic_v<T> && !std::is_same_v<T, uint32_t>>>
    operator T() const = delete;           // (a narrower number would cut it off)

private:
    Name name_;
};

}  // namespace data
