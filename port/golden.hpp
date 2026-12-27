// The referee of docs/pc-plan.md: what a frame shows, sounds like and has decided, as hashes that do not depend on
// where the program keeps anything. tools/golden.sh compares them with the references.
#pragma once
#include <cstdint>

extern "C" {
#include "snes.h"
}
#include "audio/player.hpp"

namespace golden {

// Give it to game::use: collects what is to be heard, in the terms of the original's sound chip (as the references do):
// numbers written to its four ports, of which one that is repeated has bit 7 the other way round.
class Sounds : public audio::Player {
public:
    void silence() override;
    void use_set(int set) override;
    void play_tune(int tune) override;
    void play_effect(int effect) override;
    void fade_out_music(uint8_t speed) override;
    void stop_effects() override;

private:
    void play(int code);
    void command(uint8_t code, uint8_t argument);

    bool runs_ = false;
    uint8_t last_ = 0, last_command_ = 0;
};

// "<frame> <picture> <sounds> <state>"; a "-" where there is no picture. `pixels`: 256 x 224.
void print_frame(long frame, const Snes &machine, const uint32_t *pixels);

}  // namespace golden
