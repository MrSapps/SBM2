// Plays the sound effects, one at a time, on the mixer's first four voices.
#pragma once
#include <cstdint>

#include "bank.hpp"
#include "mixer.hpp"
#include "pitch.hpp"

namespace audio {

class EffectPlayer {
public:
    explicit EffectPlayer(Mixer &mixer) : mixer_(mixer) {}

    void set(const Effects *effects, const Samples *samples);
    // It begins with the next step, unless something more important plays.
    void play(int effect) { next_ = effect; }
    void stop() { stops_ = true; }

    // What there is to do every 16 ms. `echo`: there is one. Which voices have just become free, a bit each.
    uint8_t step(bool echo);
    // The voices it uses, and those that go to the echo.
    uint8_t taken() const { return taken_; }
    uint8_t echoing() const { return echoing_; }

private:
    enum class Note : uint8_t { Over, Begins, Holds, Tied };
    struct Repeat { size_t from; uint8_t times; };
    struct Channel {
        const std::vector<EffectOp> *ops = nullptr;    // none: it does not play
        size_t at = 0;
        static constexpr int kDeepest = 4;
        Repeat repeats[kDeepest];
        int depth = 0;
        Note state = Note::Over;
        bool fresh = false, tied = false, stops = false;
        uint8_t length_left = 1, name = 0;
        // (these stay as they are from one effect to the next)
        uint8_t unit = 0, octave = 0, volume = 0;
        int pan = 0;
        uint8_t transpose = 0, noise = 0;
        int8_t detune = 0, sweep = 0;
        int instrument = 0;
        Instrument sound;
        bool new_instrument = false;
        int pitch = 0, swept = 0;
        uint16_t sent = 0;                             // the last pitch the mixer got
    };

    void begin(const Effect &effect);
    void end(int voice);
    void read(Channel &c, int voice, bool echo);
    void command(Channel &c, int voice, const EffectOp &op, bool echo);
    void tune_note(Channel &c, int voice);
    const Sample *sample(const Channel &c) const;

    Mixer &mixer_;
    const Effects *effects_ = nullptr;
    const Samples *samples_ = nullptr;
    Channel channels_[kEffectVoices];
    int next_ = -1, current_ = 0;
    bool stops_ = false;
    uint8_t taken_ = 0, echoing_ = 0, freed_ = 0;
};

}  // namespace audio
