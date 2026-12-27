// Eight voices that play samples or noise, mixed to stereo at 32 kHz, with an echo.
#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

#include "bank.hpp"

namespace audio {

constexpr int kRate = 32000;
constexpr int kVoices = 8;

constexpr int kCutOff = 31;             // a release: silent within 2 ms

class Voice {
public:
    // A note starts, and cuts off what the voice still plays.
    void start(const Envelope &envelope) { wanted_ = envelope; begin(); }
    // It starts when what the voice still plays has died away.
    void start_when_quiet(const Envelope &envelope) { wanted_ = envelope; waits_ = true; }
    // It fades out in even steps: `rate` 1 (4 s) to 31 (2 ms).
    void let_go(int rate);
    // It fades out in 8 ms.
    void stop() { stage_ = Stage::Ends; waits_ = false; }

    const Sample *sample = nullptr;    // (what is playing goes on to its end)
    uint16_t pitch = 0;                // 0x1000: a sample a sample
    int8_t left = 0, right = 0;
    bool echoes = false, noise = false;

    // The next sample, before the volumes. `noise_level`: this moment's noise. `clock`: counts samples.
    int next(int noise_level, uint32_t clock);

private:
    enum class Stage : uint8_t { Rises, Falls, Sustains, Released, Ends };

    void begin();
    void follow_envelope(uint32_t clock);
    void fetch();
    int interpolated() const;

    const Sample *playing_ = nullptr;
    Envelope envelope_, wanted_;
    int release_ = 0;
    Stage stage_ = Stage::Ends;
    bool waits_ = false;
    int delay_ = 0;                    // samples until a started note sounds
    int level_ = 0;                    // 0-0x7FF
    size_t at_ = 0;                    // the next sample to fetch
    int between_ = 0;                  // the place in window_, in 1/0x1000 sample
    int16_t window_[12] = {};          // what was fetched last
};

struct Echo {
    void set_length(int steps);        // of 16 ms
    void mix_in(int &left, int &right, int in_left, int in_right);

    bool records = false;
    int8_t left = 0, right = 0, feedback = 0;
    EchoFilter filter{};

private:
    std::vector<int16_t> buffer_ = std::vector<int16_t>(2);
    size_t at_ = 0;
    int16_t history_[8][2] = {};
    int newest_ = 0;
};

class Mixer {
public:
    Voice voices[kVoices];
    Echo echo;
    int8_t volume = 0x60;
    uint8_t noise_rate = 0;            // 0-31

    // `count` stereo samples.
    void render(int16_t *out, size_t count);

private:
    uint32_t clock_ = 0;
    int noise_ = 0x4000;
};

}  // namespace audio
