// See engine.hpp.
#include "engine.hpp"

#include <algorithm>

namespace audio {
namespace {

constexpr size_t kBreath = kRate / 100;                // the silence between two notes of a tune

}  // namespace

void Engine::use_set(int set) {
    use(set >= 0 && size_t(set) < library_.sets.size() ? library_.sets[size_t(set)] : nothing_);
}

void Engine::use(const SoundSet &set) {
    music_.set(&set.tunes, &set.samples, &library_.echo_filters);
    effects_.set(&set.effects, &set.samples);
    steps_ = 0;
    until_notes_ = 0;
    bends_late_ = false;
}

void Engine::send_notes() {
    until_notes_ = 0;
    music_.send(effects_.taken());
    if (bends_late_) music_.bend_notes(effects_.taken());
    bends_late_ = false;
}

void Engine::step() {
    if (until_notes_) bends_late_ = true;
    else music_.bend_notes(effects_.taken());
    if (++steps_ % 4 == 0) {
        const uint8_t freed = effects_.step(music_.has_echo());
        for (int v = 0; v < kEffectVoices; v++) if (freed >> v & 1) music_.give_back(v);
        music_.slow_step(effects_.taken(), effects_.echoing());
    }
    if (!music_.count()) return;
    if (until_notes_) send_notes();
    if (music_.beat(effects_.taken())) until_notes_ = kBreath;
}

void Engine::render(int16_t *out, size_t count) {
    constexpr size_t kStep = kRate / 250;
    while (count) {
        if (!until_step_) {
            step();
            until_step_ = kStep;
        }
        size_t n = std::min(count, until_step_);
        if (until_notes_) n = std::min(n, until_notes_);
        mixer_.render(out, n);
        out += 2 * n;
        count -= n;
        until_step_ -= n;
        if (until_notes_ && !(until_notes_ -= n)) send_notes();
    }
}

}  // namespace audio
