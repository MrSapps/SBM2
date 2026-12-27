// Plays every tune and effect of the game and says what came out: audio_test ASSETS [seconds of a tune]
// A line each: the set, what, its number, a hash of the samples and how loud it is. bot/test/sounds.txt has the right ones.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

#include "engine.hpp"
#include "game_data.hpp"

namespace {

void hear(audio::Engine &engine, int set, const char *what, int number, int seconds) {
    std::vector<int16_t> samples(2 * size_t(seconds) * audio::kRate);
    engine.render(samples.data(), samples.size() / 2);
    uint64_t hash = 1469598103934665603ULL;
    double sum = 0;
    for (const int16_t s : samples) hash = (hash ^ uint16_t(s)) * 1099511628211ULL, sum += double(s) * s;
    std::printf("%d %s %d %016llx %.0f\n", set, what, number, static_cast<unsigned long long>(hash), std::sqrt(sum / double(samples.size())));
}

}  // namespace

int main(int argc, char **argv) {
    static Machine machine;
    static audio::Library library;
    if (argc < 2 || !game_data::load(machine, argv[1], &library)) return 2;
    const int tune_seconds = argc > 2 ? std::atoi(argv[2]) : 10, effect_seconds = 2;
    for (int set = 0; set < int(library.sets.size()); set++) {
        const audio::SoundSet &sounds = library.sets[size_t(set)];
        for (int n = 0; n < int(sounds.tunes.size()); n++) {
            audio::Engine engine(library);
            engine.use_set(set);
            engine.play_tune(n);
            hear(engine, set, "tune", n, tune_seconds);
        }
        // (the others have the first one's)
        if (set != 0 && set + 1 != int(library.sets.size())) continue;
        for (int n = 0; n < int(sounds.effects.list.size()); n++) {
            audio::Engine engine(library);
            engine.use_set(set);
            engine.play_effect(n);
            hear(engine, set, "effect", n, effect_seconds);
        }
    }
    return 0;
}
