// The sun and its sparks: see boss_sun.hpp.
#include "boss_sun.hpp"

#include <utility>

#include "boss.hpp"
#include "boss_shared.hpp"
#include "scene_random.hpp"
#include "wram.hpp"

extern "C" {
#include "hook.h"
}

namespace {
using namespace boss_shared;

// Frames and speeds of the sun's beat.
constexpr uint16_t kWalkSpeed = 0x100;         // 1 px/frame (8.8 fixed)
constexpr uint16_t kFirstWalkFrames = 0x40;    // after the intro
constexpr uint16_t kWalkFrames = 0x80;         // between two turns
constexpr uint16_t kPauseFrames = 0x32;
constexpr uint16_t kStrikeFrames = 0xC0;
constexpr uint16_t kStrikeCooldownFrames = 0x80;
constexpr uint16_t kDeathFrames = 0x140;
constexpr uint16_t kDeathBlinkBelow = 0x40;    // blinks off screen on odd frames from here on
constexpr uint16_t kFadeFrames = 0x2C0;
constexpr uint16_t kSparkHitPoints = 5;        // below this many hit points it throws sparks
constexpr uint16_t kFastSparkHitPoints = 3;    // ... every 8 frames below this, else every 32
constexpr uint16_t kSparkPriority = 0x60;
constexpr uint16_t kSparkSpread = 0x40;        // a spark lands within +-$20 of the body
constexpr uint8_t kSparkAnimSet = 0x1A, kSparkAnimLayer = 0x08;
// Boxes and lists in the ROM, as the checks below take them (all relative to the body; box words
// are offsets + $1000: x1, x2, y1, y2).
constexpr uint16_t kBombBox = 0x97C0;          // thrown bombs that hit the body
constexpr uint16_t kBodyBox = 0x9B4C;          // contact with the player
constexpr uint16_t kHurtFlashTable = 0xA771;   // the hurt flash: palette scripts by hit points ...
constexpr uint16_t kHurtFlashRepeat = 0xA77D;  // ... and the one played on the frames between
constexpr uint16_t kSightBoxLeft = 0x9E9A, kSightBoxRight = 0x9EA2;   // where the player is "beside" it
constexpr uint16_t kExplosionCallback = 0xA8CB;   // ... and the code its +$30 pointer gets
constexpr uint16_t kFlashChild = 0x9DCE;       // the white-out child after the blast
constexpr uint16_t kSparkScript = 0xC79F;      // animation script (bank $CA)
// The state routine each phase is: the game keeps the address in the record, so this table is the
// only place the ROM addresses live (the hook rows in game.c name the same ones).
constexpr uint16_t kSunState[] = {0x9A85, 0x9ABA, 0x9B54, 0x9BDD, 0x9CA7, 0x9D44, 0x9DB4};
constexpr uint16_t kSparkState[] = {0x9EE4, 0x9F37};
constexpr Colours kSetupColours[] = {{0xC7886C, 0x2460}};
constexpr Colours kSceneColours[] = {{0xC9FB22, 0x2560}, {0xC9FAA2, 0x2580}, {0xC9FBA2, 0x25A0},
                                     {0xCAE454, 0x25E0}, {0xC1F61C, 0x25C0}};
constexpr TileBlock kTileUploads[SunBoss::kTileBlocks] = {
    {0xCA8910, 0x7000}, {0xCA865E, 0x7200}, {0xCA8A56, 0x7400}, {0xCAD2F3, 0x6C00}, {0xCAD6F5, 0x6E00},
    {0xCA8B80, 0x7A00}, {0xCA8F2E, 0x7C00}, {0xC39C0B, 0x7600}, {0xC39F2D, 0x7800}};
// Where C:E3E1 returns to after each upload (the setup goes on from there).
constexpr uint32_t kUploadReturn[SunBoss::kTileBlocks] = {0xCC98F3, 0xCC990B, 0xCC9923, 0xCC993B, 0xCC9953,
                                                          0xCC996B, 0xCC9983, 0xCC999B, 0xCC99B3};
// The parts, in the order the original makes them: flare, glow, right hand, right arm (outer
// segment first), left hand, left arm.
constexpr uint16_t kSunParts[] = {0x9FC0, 0x9F51, 0xA1A2, 0xA089, 0xA070, 0xA055, 0xA1C2, 0xA0D4, 0xA0BB, 0xA0A2};
constexpr uint8_t kSunFacingLeft = 0x80;
constexpr uint16_t kSunHitPoints = 0x0B, kSunIntroFrames = 0x0100;
}  // namespace

void SunBoss::enter(Phase p) const { set_state_address(kSunState[uint8_t(p)]); }

void SunBoss::intro() const {
    anchor_sprites();
    if (phase_timer() >= kIntroFlickerAbove) x() ^= kFlickerX;
    if (--phase_timer() != 0) return;
    walk_timer() = kFirstWalkFrames;
    wram::u16(wram::addr::PlayerCutsceneLock) = 0;
    enter(Phase::Walk);
}

void SunBoss::walk() const {
    if (walk_timer()) --walk_timer();
    move_along_facing(kWalkSpeed);
    if (checks()) return take_hit();
    if (!walk_timer()) {
        phase_timer() = kPauseFrames;
        enter(Phase::TurnPause);
        return;
    }
    watch_for_player();
}

void SunBoss::turn_pause() const {
    if (checks()) return take_hit();
    if (--phase_timer() == 0) {
        turn_around();
        walk_timer() = kWalkFrames;
        enter(Phase::Walk);
        return;
    }
    watch_for_player();
}

void SunBoss::strike() const {
    if (checks()) return take_hit();
    if (--strike_timer() != 0) return;
    strike_cooldown() = kStrikeCooldownFrames;
    seen_side() = 0;
    enter(walk_timer() ? Phase::Walk : Phase::TurnPause);
}

void SunBoss::hurt() const {
    anchor_sprites();
    spawn_sparks();
    hurt_tick({rom(kHurtFlashTable), rom(kHurtFlashRepeat)});
    touch_player(rom(kBodyBox));
    keep_alive_while_player_dies();
    if (hit_points()) {
        if (!hurt_timer()) restore_state();
        return;
    }
    start_dying();
}

void SunBoss::dying() const {
    dying_blink(kDeathBlinkBelow);
    anchor_sprites();
    spawn_sparks();
    if (--phase_timer() != 0) return;
    vanish(kFlashChild, kFadeFrames);
    enter(Phase::Fading);
}

// Gone from the screen; the stage ends when the timer runs out.
void SunBoss::fading() const {
    if (--phase_timer() != 0) return;
    end_stage();
}

// The checks of the phases that walk, pause and strike, in the original's order: draw offsets,
// sparks, thrown bombs, flames, the player touching the body. True when the body was hit.
bool SunBoss::checks() const {
    anchor_sprites();
    spawn_sparks();
    sense_thrown_bombs(rom(kBombBox));
    sense_flames(rom(kFlameSenseList));
    touch_player(rom(kBodyBox));
    return hit() != 0;
}

// Remember the phase, show the hurt flash.
void SunBoss::take_hit() const {
    save_state();
    enter(Phase::Hurt);
}

// Hit points gone: the player is frozen, the body stays where it is and the blast child starts.
void SunBoss::start_dying() const {
    begin_dying(kExplosionCallback, kDeathFrames);
    enter(Phase::Dying);
}

// While walking or pausing: once the cooldown is over and the player stands beside it, strike.
void SunBoss::watch_for_player() const {
    if (strike_cooldown()) {
        --strike_cooldown();
        return;
    }
    if (!sees_player()) return;
    strike_timer() = kStrikeFrames;
    enter(Phase::Strike);
}

// Two boxes beside the body (right first); the side the player is on is noted.
bool SunBoss::sees_player() const {
    for (auto [box, side] : {std::pair{kSightBoxRight, uint16_t(2)}, std::pair{kSightBoxLeft, uint16_t(1)}}) {
        if (box_has_player(box)) {
            seen_side() |= side;
            return true;
        }
    }
    return false;
}

// Below 5 hit points it throws a spark every 32 frames, below 3 every 8.
void SunBoss::spawn_sparks() const {
    uint16_t hp = hit_points();
    if (hp >= kSparkHitPoints) return;
    uint16_t every = hp < kFastSparkHitPoints ? 8 : 32;
    if (wram::u16(wram::addr::NmiCount) & (every - 1)) return;
    insert_child(rom(kSparkState[uint8_t(SunSpark::Phase::Appear)]), kSparkPriority);
}

void SunSpark::enter(Phase p) const { set_state_address(kSparkState[uint8_t(p)]); }

// Somewhere within +-$20 of the boss controller's position (the sun's), a short animation.
void SunSpark::appear() const {
    uint16_t jitter_x = scene_random::next() & (kSparkSpread - 1);
    x() = wram::u16(kBossController + 0x11) + jitter_x - kSparkSpread / 2;
    uint16_t jitter_y = scene_random::next() & (kSparkSpread - 1);
    y() = wram::u16(kBossController + 0x14) + jitter_y - kSparkSpread / 2;
    u8(0x1E) = kSparkAnimLayer;
    u8(0x1D) = kSparkAnimSet;
    start_animation(kSparkScript);
    enter(Phase::Burn);
}

void SunSpark::burn() const {
    if (draw()) remove();
}

bool SunBoss::in_phase(Phase p) const { return state_address() == kSunState[uint8_t(p)]; }

void SunBoss::prepare() const {
    wram::u16(wram::addr::PlayerCutsceneLock) = 0xFFFF;
    x() = kSunFirstPosition[0];
    y() = kSunFirstPosition[1];
    for (const Colours &c : kSetupColours) copy_colours(0x7E0000 | c.to, c.from);
    expand_scene_map(kSceneMap, kSceneMapWords, kSceneBuffer);
    anchor_sprites();
    for (const Colours &c : kSceneColours) copy_colours(0x7E0000 | c.to, c.from);
}

uint32_t SunBoss::upload_return(unsigned i) { return kUploadReturn[i]; }

// What C:E3E1 takes: the compressed tiles at [$6D] and the video address in $73.
void SunBoss::queue_tile_block(unsigned i) const {
    wram::u16(0x6D) = uint16_t(kTileUploads[i].from);
    wram::u8(0x6F) = uint8_t(kTileUploads[i].from >> 16);
    wram::u16(0x73) = kTileUploads[i].video;
}

Boss::Child SunBoss::begin() const {
    Child last{kNoRecord, 0};
    for (uint16_t part : kSunParts) last = spawn_child(rom(part));
    u8(0x0F) = kSunFacingLeft;
    hit_points() = kSunHitPoints;
    walk_timer() = 0;
    strike_timer() = 0;
    seen_side() = 0;
    strike_cooldown() = 0;
    phase_timer() = kSunIntroFrames;
    enter(Phase::Intro);
    return last;
}
