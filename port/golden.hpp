// The referee of docs/pc-plan.md: what a frame shows, sounds like and has decided, as hashes that do not depend on
// where the program keeps anything. tools/golden.sh compares them with the references.
#pragma once
#include <cstdint>

extern "C" {
#include "snes.h"
}

namespace golden {

// Give it to snes_apu_tap: collects the sound commands (and, apart, what is uploaded to the sound chip).
void watch_sound(Snes *s, int port, uint8_t value, int write);

// "<frame> <picture> <sound commands> <uploads> <state>"; a "-" where there is no picture. `pixels`: 256 x 224.
void print_frame(long frame, const Snes &machine, const uint32_t *pixels);

}  // namespace golden
