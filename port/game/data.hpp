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
