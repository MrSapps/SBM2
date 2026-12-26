// The blast and the white-out a boss dies in: see boss_blast.hpp.
#include "boss_blast.hpp"

#include "boss_shared.hpp"
#include "scene_random.hpp"
#include "sound.hpp"
#include "wram.hpp"

extern "C" {
#include "hook.h"
}

namespace {
using namespace boss_shared;

constexpr uint16_t kBlastStates[] = {0xA90B, 0xA92E};
constexpr uint16_t kBlastSparkStates[] = {0xA9BE, 0xA9E3};
constexpr uint8_t kBlastSparkPriority = 0x40;
constexpr uint8_t kBlastSparkLayer = 0x0C, kBlastSparkSheet = 0x0C;
constexpr uint16_t kBlastSparkScript = 0xDADA;
constexpr uint16_t kBlastSkipBits = 0x06;       // frames with both of these bits set make no spark
constexpr uint16_t kBlastSoundMask = 0x0F;      // a sound every 16 frames
constexpr uint16_t kBlastAreaField = 0x30;      // +$30: the table of areas (24-bit pointer)
constexpr uint16_t kBlastAreaOffsets[] = {0, 2, 4, 6};   // range x, offset x, range y, offset y
constexpr uint8_t kFlashScriptBank = 0xC7;
constexpr uint16_t kFlashBlinkFrames = 0x40;
constexpr uint32_t kBossMusicPack = 0xC3A273;
constexpr uint8_t kBossMusicEnd = 0x02;         // raw sound command that ends the fight's sounds
}  // namespace

void Explosion::enter(Phase p) const { set_state_address(kBlastStates[uint8_t(p)]); }

void Explosion::start() const {
    countdown() = kBlastFrames;
    enter(Phase::Burst);
}

// Every other frame, but not on those with both of the bits 1 and 2 set, a spark appears at a
// random spot of the area; a sound on every 16th frame.
void Explosion::burst() const {
    if (--countdown() == 0) return remove();
    uint16_t left = countdown();
    if (left & 1) return;
    if ((left & kBlastSkipBits) == kBlastSkipBits) return;
    if (!(left & kBlastSoundMask)) sound::play(sound::Effect::BlastCrackle);
    Child spark = insert_child(rom(kBlastSparkStates[uint8_t(ExplosionSpark::Phase::Appear)]), kBlastSparkPriority);
    uint32_t area = wram::ptr24(uint32_t(record()) + kBlastAreaField);
    uint16_t at_x = scene_random::below(wram::rom16(area + kBlastAreaOffsets[0]));
    wram::u16(spark.record + 0x11) = uint16_t(at_x - wram::rom16(area + kBlastAreaOffsets[1]) + x());
    uint16_t at_y = scene_random::below(wram::rom16(area + kBlastAreaOffsets[2]));
    wram::u16(spark.record + 0x14) = uint16_t(at_y - wram::rom16(area + kBlastAreaOffsets[3]) + y());
    wram::u8(spark.record + 0x1E) = kBlastSparkLayer;
}

void Explosion::follow() const {
    const Boss boss(kBossController);
    x() = boss.x();
    y() = boss.y();
    burst();
}

void ExplosionSpark::enter(Phase p) const { set_state_address(kBlastSparkStates[uint8_t(p)]); }

void ExplosionSpark::appear() const {
    u8(0x1D) = kBlastSparkSheet;
    start_animation(kBlastSparkScript);
    enter(Phase::Burn);
}

void ExplosionSpark::burn() const {
    if (draw()) remove();
}

void DeathFlash::enter(Phase p) const { set_state_address(look_.states[uint8_t(p)]); }

void DeathFlash::appear() const {
    set_sprites(look_.layer, look_.sheet);
    start_animation(look_.first_script, kFlashScriptBank);
    if (look_.at_rest_position) x() = wram::u16(kBossController + 0x1A);
    enter(Phase::First);
}

void DeathFlash::first() const {
    if (!draw_around_player()) return;
    start_animation(look_.second_script, kFlashScriptBank);
    blink_timer() = kFlashBlinkFrames;
    enter(Phase::Second);
}

// Blinks (drawn on every other frame) for a while, then the fight's music is replaced and the
// record is gone.
void DeathFlash::second() const {
    if (blink_timer()) {
        --blink_timer();
        if (blink_timer() & 1) draw_around_player();
        return;
    }
    if (look_.ends_music) {
        sound::upload_music_pack(kBossMusicPack);
        sound::send_raw(kBossMusicEnd);
    }
    remove();
}
