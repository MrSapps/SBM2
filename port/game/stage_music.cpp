// The music of a stage's start: see stage_start.hpp.
#include "stage_start.hpp"

#include "dead_scratch.h"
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
enum class Tune : uint8_t { First = 1, Stage = 3 };   // of a pack

uint16_t current_stage() { return wram::u16(wram::addr::CurrentStage); }
uint16_t level() { return current_stage() & 0x0F; }
uint16_t world() { return (current_stage() & 0xF0) >> 4; }

void play(uint32_t pack, Tune tune) {
    sound::upload_music_pack(pack);
    sound::Command command{uint8_t(tune)};
    sound::Queue::push(command);
}

}  // namespace

void play_stage_music() {
    if (level() == kMiniBossLevel) play(rom::kMiniBossMusic, Tune::First);
    else if (level() == kBossLevel) play(rom::kBossMusic, Tune::First);
    else play(rom::music_pack(rom::world_music(world())), Tune::Stage);
}
void play_intro_music() { play(rom::music_pack(rom::world_music(world())), Tune::First); }
void play_battle_music() { play(rom::music_pack(rom::battle_music(level())), Tune::First); }

}  // namespace stage

static void music_started() { dead_scratch_poison(DEAD_SOUND); SetM8(0); Ret_RTL(); }
extern "C" void Stage_PlayMusic(void) { stage::play_stage_music(); music_started(); }            // C1:0319
extern "C" void Stage_PlayIntroMusic(void) { stage::play_intro_music(); music_started(); }       // C1:0E8D
extern "C" void Stage_PlayBattleMusic(void) { stage::play_battle_music(); music_started(); }     // C1:0399
