// The sound of the game: tunes and sound effects, played to a stream of samples.
#pragma once
#include <cstddef>
#include <cstdint>

#include "effects.hpp"
#include "mixer.hpp"
#include "music.hpp"
#include "player.hpp"

namespace audio {

// What can be heard in one part of the game.
struct SoundSet {
    Samples samples;
    Effects effects;
    std::vector<Tune> tunes;
};

// All there is to hear.
struct Library {
    std::vector<SoundSet> sets;
    std::vector<EchoFilter> echo_filters;
};

class Engine : public Player {
public:
    // The library has to stay where it is.
    explicit Engine(const Library &library) : library_(library) {}

    void silence() override { use(nothing_); }
    void use_set(int set) override;
    void play_tune(int tune) override { music_.play(tune); }
    void play_effect(int effect) override { effects_.play(effect); }
    void fade_out_music(uint8_t speed) override { music_.fade_out(speed); }
    void stop_effects() override { effects_.stop(); }

    // `count` stereo samples, kRate a second.
    void render(int16_t *out, size_t count);

private:
    void use(const SoundSet &set);
    void step();
    void send_notes();

    const Library &library_;
    const SoundSet nothing_;
    Mixer mixer_;
    MusicPlayer music_{mixer_};
    EffectPlayer effects_{mixer_};
    size_t until_step_ = 0;            // samples
    unsigned steps_ = 0;
    // A beat ends its notes at once and starts the next ones after a breath; notes do not bend in between.
    size_t until_notes_ = 0;           // samples
    bool bends_late_ = false;
};

}  // namespace audio
