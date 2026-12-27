// The sound effects: short scripts for up to four voices, as text.
#pragma once
#include <cstdint>
#include <string>

#include "audio/bank.hpp"
#include "files.hpp"

namespace assets {

constexpr uint32_t kEffectMemory = 0x2200, kEffectMemorySize = 0x2E00 - kEffectMemory;

// `block`: what the driver gets at kEffectMemory; `named`: say what the game plays each effect for. False if it has something the text has no words for.
// How many effects are in it.
size_t effect_count(const Bytes &block);
bool effects_to_text(const Bytes &block, bool named, std::string &out);
// The game stops at an effect that is not there: it needs `count` of them.
bool effects_from_text(const Bytes &file, size_t count, Bytes &out, std::string &why);

// The same from the driver's whole memory, for the sound engine.
void read_effects(const Bytes &memory, audio::Effects &out);

}  // namespace assets
