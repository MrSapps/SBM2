// The sound effects: short scripts for up to four voices, as text.
#pragma once
#include <cstdint>
#include <string>

#include "files.hpp"

namespace assets {

constexpr uint32_t kEffectMemory = 0x2200, kEffectMemorySize = 0x2E00 - kEffectMemory;

// `block`: what the driver gets at kEffectMemory; `named`: say what the game plays each effect for. False if it has something the text has no words for.
bool effects_to_text(const Bytes &block, bool named, std::string &out);
bool effects_from_text(const Bytes &file, Bytes &out, std::string &why);

}  // namespace assets
