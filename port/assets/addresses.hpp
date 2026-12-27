// Where in the ROM the tables are that the game knows by name.
#pragma once
#include <cstddef>
#include <cstdint>
#include <iterator>

#include "game/data.hpp"

namespace assets {

struct Address { data::Name name; uint32_t at; };
extern const Address kAddresses[];
extern const size_t kAddressCount;
const char *name_text(data::Name name);

}  // namespace assets
