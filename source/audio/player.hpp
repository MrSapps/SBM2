// What the game asks of whoever plays its sound.
#pragma once
#include <cstdint>

namespace audio {

class Player {
public:
    virtual ~Player() = default;
    // Nothing is heard any more.
    virtual void silence() = 0;
    // The sounds and tunes that can be heard from now on; it is silent then.
    virtual void use_set(int set) = 0;
    virtual void play_tune(int tune) = 0;
    virtual void play_effect(int effect) = 0;
    virtual void fade_out_music(uint8_t speed) = 0;
    virtual void stop_effects() = 0;
};

}  // namespace audio
