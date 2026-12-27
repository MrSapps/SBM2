// Notes to the mixer's pitches.
#pragma once
#include <cstdint>

#include "bank.hpp"

namespace audio {

constexpr int kSemitones = 12;

// `note` counts semitones, `fine` is in 1/256 of one.
uint16_t pitch_of(const Sample &sample, int note, int fine);

struct Loudness { int8_t left, right; };
// `pan`: 0 is right, 30 left.
Loudness loudness_of(uint8_t volume, int pan, uint8_t master);

}  // namespace audio
