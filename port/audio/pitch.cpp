// See pitch.hpp.
#include "pitch.hpp"

#include <algorithm>
#include <cmath>

namespace audio {
namespace {

constexpr int kPanLeft = 30;

struct Tables {
    int note[kSemitones + 2];                          // from one below, in the highest octave
    int part[kPanLeft + 1];                            // of the whole, 127

    Tables() {
        constexpr double kConcertA = 440, kHalfPi = 1.57079632679489661923;
        constexpr double kPerHertz = 8.192;            // (so that samples of the usual tuning fit)
        for (int n = 0; n < kSemitones + 2; n++) note[n] = int(kConcertA * kPerHertz * std::exp2((n - 1 - 9) / 12.0));
        for (int n = 0; n <= kPanLeft; n++) part[n] = int(std::lround(127 * std::sin(kHalfPi * n / kPanLeft) + 1e-9));
    }
};
const Tables kTables;

}  // namespace

uint16_t pitch_of(const Sample &sample, int note, int fine) {
    constexpr int kHighest = 5;
    fine += sample.detune;
    // (counted from the nearer to zero of the two semitones it is between)
    const int whole = fine / 256, part = std::abs(fine) % 256;
    const int key = std::max(int(int8_t(note + sample.transpose + whole)), 0);
    const int *const at = &kTables.note[1 + key % kSemitones];
    int pitch = fine >= 0 ? at[0] + ((at[1] - at[0]) * part >> 8) : at[0] - ((at[0] - at[-1]) * part >> 8);
    pitch >>= std::max(kHighest - key / kSemitones, 0);
    return uint16_t(sample.rate ? pitch * sample.rate >> 8 : pitch);
}

Loudness loudness_of(uint8_t volume, int pan, uint8_t master) {
    const auto side = [&](int n) { return int8_t((kTables.part[std::clamp(n, 0, kPanLeft)] * volume >> 8) * master >> 8); };
    return {side(pan), side(kPanLeft - pan)};
}

}  // namespace audio
