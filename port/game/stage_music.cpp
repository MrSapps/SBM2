// The music of a stage's start: see stage_start.hpp.
#include "stage_start.hpp"

#include "sound.hpp"
#include "wram.hpp"
#include "wram_names.hpp"

namespace rom {
namespace {
inline uint16_t battle_music(uint16_t arena) { return wram::rom16(0xC5D560u + 2u * arena); }
inline uint16_t world_music(uint16_t world) { return wram::rom16(0xC5D580u + 2u * world); }
inline uint32_t music_pack(uint16_t n) { return wram::rom24(0xC5D58Cu + 3u * n); }
constexpr uint32_t kMiniBossMusic = 0xC3A2DF, kBossMusic = 0xC3A2EB;
}  // namespace
}  // namespace rom

namespace stage {
namespace {

constexpr uint16_t kMiniBossLevel = 6, kBossLevel = 7;
constexpr int kFirstTune = 0, kStageTune = 2;

uint16_t current_stage() { return wram::u16(wram::addr::CurrentStage); }
uint16_t level() { return current_stage() & 0x0F; }
uint16_t world() { return (current_stage() & 0xF0) >> 4; }

void play(uint32_t pack, int tune) {
    sound::load_music(pack);
    sound::play_tune(tune);
}

}  // namespace

void play_stage_music() {
    if (level() == kMiniBossLevel) play(rom::kMiniBossMusic, kFirstTune);
    else if (level() == kBossLevel) play(rom::kBossMusic, kFirstTune);
    else play(rom::music_pack(rom::world_music(world())), kStageTune);
}
void play_intro_music() { play(rom::music_pack(rom::world_music(world())), kFirstTune); }
void play_battle_music() { play(rom::music_pack(rom::battle_music(level())), kFirstTune); }

}  // namespace stage
