// The music of a stage's start: see stage_start.hpp.
#include "stage_start.hpp"

#include "sound.hpp"
#include "state.hpp"
#include "stage_tables.hpp"

namespace stage {
namespace {

constexpr uint16_t kMiniBossLevel = 6, kBossLevel = 7;
constexpr int kFirstTune = 0, kStageTune = 2;

uint16_t current_stage() { return g_state->stage.number; }
uint16_t level() { return current_stage() & 0x0F; }

// The tables count from the title's.
sound::Music music(uint16_t number) { return sound::Music(int(sound::Music::Title) + number); }
sound::Music world_music() { return music(stage_tables::world_of(current_stage()).music); }

void play(sound::Music music, int tune) {
    sound::load_music(music);
    sound::play_tune(tune);
}

}  // namespace

void play_stage_music() {
    if (level() == kMiniBossLevel) play(sound::Music::MiniBoss, kFirstTune);
    else if (level() == kBossLevel) play(sound::Music::Boss, kFirstTune);
    else play(world_music(), kStageTune);
}
void play_intro_music() { play(world_music(), kFirstTune); }
void play_battle_music() { play(music(stage_tables::arena(level()).music), kFirstTune); }

}  // namespace stage
