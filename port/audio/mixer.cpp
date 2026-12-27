// See mixer.hpp.
#include "mixer.hpp"

#include <algorithm>
#include <cmath>

namespace audio {
namespace {

constexpr int kWhole = 0x1000;                         // of between_ and pitch
constexpr int kLoudest = 0x7FF, kQuiet = 0x30;         // levels
constexpr int kFetched = 4;                            // samples at a time
constexpr int kStartDelay = 5;

int clamp16(int v) { return std::clamp(v, -32768, 32767); }

// The rates of envelopes and noise: a step every so many samples. The steps of rates that go together do not fall
// on the same sample.
constexpr uint32_t kClockTurns = 2048 * 5 * 3;         // (all of them divide it)
bool steps(uint32_t clock, int rate) {
    static constexpr uint16_t kEvery[32] = {0, 2048, 1536, 1280, 1024, 768, 640, 512, 384, 320, 256, 192, 160, 128, 96, 80,
                                            64, 48, 40, 32, 24, 20, 16, 12, 10, 8, 6, 5, 4, 3, 2, 1};
    static constexpr uint16_t kAt[3] = {536, 0, 1040};
    if (rate == 0) return false;
    const uint32_t every = kEvery[rate];
    return clock % every == (rate >= 30 ? 0 : kAt[rate % 3] % every);
}

// How much each of four neighbouring samples counts, by the place between the middle two (1/256): a windowed sinc,
// scaled so that the four come to 2048.
struct Interpolation {
    int16_t weight[512];

    Interpolation() {
        constexpr double kPi = 3.14159265358979323846;
        double t[512];
        for (int n = 0; n < 512; n++) {
            const double k = n + 0.5, turn = kPi * k / 1023;
            const double window = 1 + (std::cos(2 * turn) - 1) * 0.50 + (std::cos(4 * turn) - 1) * 0.08;
            t[511 - n] = std::sin(kPi * k * 1.28 / 1024) * window / k;
        }
        for (int n = 0; n < 128; n++) {
            const int four[4] = {n, n + 256, 511 - n, 255 - n};
            double sum = 0;
            for (int i : four) sum += t[i];
            for (int i : four) weight[i] = int16_t(t[i] * 2048 / sum + 0.5);
        }
    }
};
const Interpolation kInterpolation;

}  // namespace

void Voice::let_go(int rate) {
    if (waits_) begin();
    release_ = rate;
    stage_ = Stage::Released;
}

void Voice::begin() {
    waits_ = false;
    envelope_ = wanted_;
    playing_ = sample;
    stage_ = Stage::Rises;
    delay_ = kStartDelay;
    at_ = 0;
    level_ = between_ = 0;
    if (!playing_) return stop();
    for (int i = 0; i < 3; i++) fetch();
}

void Voice::fetch() {
    std::copy(window_ + kFetched, window_ + 12, window_);
    for (int i = 12 - kFetched; i < 12; i++) {
        if (playing_ && at_ >= playing_->pcm.size()) {
            const bool loops = sample && sample->loop_from >= 0;
            if (loops) playing_ = sample, at_ = size_t(sample->loop_from);
            else playing_ = nullptr, stage_ = Stage::Ends, level_ = 0;
        }
        window_[i] = playing_ && at_ < playing_->pcm.size() ? playing_->pcm[at_++] : int16_t(0);
    }
}

int Voice::interpolated() const {
    const int16_t *in = &window_[between_ / kWhole], *w = kInterpolation.weight;
    const int part = between_ >> 4 & 0xFF;
    int out = (w[255 - part] * in[0]) >> 11;
    out += (w[511 - part] * in[1]) >> 11;
    out += (w[256 + part] * in[2]) >> 11;
    out = int16_t(out) + ((w[part] * in[3]) >> 11);
    return clamp16(out) & ~1;
}

void Voice::follow_envelope(uint32_t clock) {
    if (stage_ == Stage::Ends) {
        level_ = std::max(level_ - 8, 0);
        return;
    }
    int level = level_, rate = 31;
    if (stage_ == Stage::Released) {
        level -= 0x20;
        rate = release_;
    } else if (stage_ == Stage::Rises) {
        rate = (envelope_.attack_decay & 0x0F) * 2 + 1;
        level += rate < 31 ? 0x20 : 0x400;
    } else {
        rate = stage_ == Stage::Falls ? 0x10 + (envelope_.attack_decay >> 3 & 0x0E) : envelope_.sustain & 0x1F;
        level -= 1 + ((level - 1) >> 8);
        if (stage_ == Stage::Falls && level >> 8 == envelope_.sustain >> 5) stage_ = Stage::Sustains;
    }
    if (level < 0 || level > kLoudest) {
        level = std::clamp(level, 0, kLoudest);
        if (stage_ == Stage::Rises) stage_ = Stage::Falls;
    }
    if (steps(clock, rate)) level_ = level;
}

int Voice::next(int noise_level, uint32_t clock) {
    if (waits_ && level_ < kQuiet) begin();
    if (delay_) {
        delay_--;
        return 0;
    }
    const int out = (((noise ? noise_level : interpolated()) * level_) >> 11) & ~1;
    follow_envelope(clock);
    if (between_ >= kFetched * kWhole) {
        fetch();
        between_ -= kFetched * kWhole;
    }
    between_ = std::min(between_ + pitch, 2 * kFetched * kWhole - 1);
    return out;
}

void Echo::set_length(int steps) {
    constexpr size_t kStep = kRate * 16 / 1000;
    buffer_.assign(2 * std::max<size_t>(steps * kStep, 1), 0);
    at_ = 0;
}

void Echo::mix_in(int &out_left, int &out_right, int in_left, int in_right) {
    newest_ = (newest_ + 1) & 7;
    const int in[2] = {in_left, in_right}, volume[2] = {left, right};
    int *const out[2] = {&out_left, &out_right};
    for (int side = 0; side < 2; side++) {
        int16_t &place = buffer_[at_ + size_t(side)];
        history_[newest_][side] = place >> 1;
        int sum = 0;
        for (int k = 0; k < 7; k++) sum += (history_[(newest_ + 1 + k) & 7][side] * filter[size_t(k)]) >> 6;
        const int heard = clamp16(int16_t(sum) + int16_t((history_[newest_][side] * filter[7]) >> 6)) & ~1;
        *out[side] = clamp16(*out[side] + ((heard * volume[side]) >> 7));
        if (records) place = int16_t(clamp16(in[side] + int16_t((heard * feedback) >> 7)) & ~1);
    }
    at_ = at_ + 2 < buffer_.size() ? at_ + 2 : 0;
}

void Mixer::render(int16_t *out, size_t count) {
    for (; count; count--) {
        clock_ = (clock_ + 1) % kClockTurns;
        if (steps(clock_, noise_rate)) noise_ = ((noise_ << 13 ^ noise_ << 14) & 0x4000) ^ (noise_ >> 1);
        int left = 0, right = 0, echo_left = 0, echo_right = 0;
        for (Voice &v : voices) {
            const int sample = v.next(int16_t(noise_ * 2), clock_);
            const int l = (sample * v.left) >> 7, r = (sample * v.right) >> 7;
            left = clamp16(left + l), right = clamp16(right + r);
            if (v.echoes) echo_left = clamp16(echo_left + l), echo_right = clamp16(echo_right + r);
        }
        left = (left * volume) >> 7, right = (right * volume) >> 7;
        echo.mix_in(left, right, echo_left, echo_right);
        *out++ = int16_t(left);
        *out++ = int16_t(right);
    }
}

}  // namespace audio
