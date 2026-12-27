// The sound effects: short scripts for up to four voices, as text.
#pragma once
#include <cstdint>
#include <string>

#include "audio/bank.hpp"
#include "files.hpp"

namespace assets {

// `named`: say what the game plays each effect for.
std::string effects_to_text(const audio::Effects &effects, bool named);
bool effects_from_text(const Bytes &file, audio::Effects &out, std::string &why);

// The original's, from the sound chip's memory.
constexpr uint32_t kEffectMemory = 0x2200;
void read_effects(const Bytes &memory, audio::Effects &out);

}  // namespace assets
