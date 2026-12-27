// The blast and the white-out a boss dies in: see boss_blast.hpp.
#include "boss_blast.hpp"

#include "boss_shared.hpp"
#include "scene_random.hpp"
#include "sound.hpp"
#include "wram.hpp"
#include "data.hpp"

namespace {
using namespace boss_shared;

constexpr uint8_t kBlastSparkPriority = 0x40;
constexpr uint8_t kBlastSparkLayer = 0x0C, kBlastSparkSheet = 0x0C;
constexpr data::Ref kBlastSparkScript = data::Name::BossBlastSparkScript;
constexpr uint16_t kBlastSkipBits = 0x06;       // frames with both of these bits set make no spark
constexpr uint16_t kBlastSoundMask = 0x0F;      // a sound every 16 frames
constexpr uint16_t kBlastAreaOffsets[] = {0, 2, 4, 6};   // range x, offset x, range y, offset y
constexpr uint16_t kFlashBlinkFrames = 0x40;
constexpr data::Ref kBossMusicPack = data::Name::BossClearedMusic;
constexpr int kClearedTune = 1;
}  // namespace

void Explosion::start() const {
    r_->countdown = kBlastFrames;
    enter(state<&Explosion::burst>);
}

// Every other frame, but not on those with both of the bits 1 and 2 set, a spark appears at a
// random spot of the area; a sound on every 16th frame.
void Explosion::burst() const {
    if (--r_->countdown == 0) return remove();
    uint16_t left = r_->countdown;
    if (left & 1) return;
    if ((left & kBlastSkipBits) == kBlastSkipBits) return;
    if (!(left & kBlastSoundMask)) sound::play(sound::Effect::BlastCrackle);
    BossRecord &spark = insert_child(state<&ExplosionSpark::appear>, kBlastSparkPriority);
    const uint32_t area = r_->blast_area;
    uint16_t at_x = scene_random::below(wram::rom16(area + kBlastAreaOffsets[0]));
    spark.x = uint16_t(at_x - wram::rom16(area + kBlastAreaOffsets[1]) + r_->x);
    uint16_t at_y = scene_random::below(wram::rom16(area + kBlastAreaOffsets[2]));
    spark.y = uint16_t(at_y - wram::rom16(area + kBlastAreaOffsets[3]) + r_->y);
    spark.layer = kBlastSparkLayer;
}

void Explosion::follow() const {
    const Boss boss(kBossController);
    r_->x = boss->x;
    r_->y = boss->y;
    burst();
}

void ExplosionSpark::appear() const {
    r_->sheet = kBlastSparkSheet;
    start_animation(kBlastSparkScript);
    enter(state<&ExplosionSpark::burn>);
}

void ExplosionSpark::burn() const {
    if (draw()) remove();
}

void DeathFlash::appear() const {
    set_sprites(r_->look->layer, r_->look->sheet);
    start_animation(r_->look->first_script);
    if (r_->look->at_rest_position) r_->x = Boss(kBossController)->rest_x;
    enter(state<&DeathFlash::first>);
}

void DeathFlash::first() const {
    if (!draw_around_player()) return;
    start_animation(r_->look->second_script);
    r_->blink_timer = kFlashBlinkFrames;
    enter(state<&DeathFlash::second>);
}

// Blinks (drawn on every other frame) for a while, then the fight's music is replaced and the
// record is gone.
void DeathFlash::second() const {
    if (r_->blink_timer) {
        --r_->blink_timer;
        if (r_->blink_timer & 1) draw_around_player();
        return;
    }
    if (r_->look->ends_music) {
        sound::load_music(kBossMusicPack);
        sound::play_tune(kClearedTune);
    }
    remove();
}
