// The sun and its sparks: see boss_sun.hpp.
#include "boss_sun.hpp"
#include "palette.hpp"

#include <utility>

#include "boss.hpp"
#include "boss_blast.hpp"
#include "boss_shared.hpp"
#include "scene_random.hpp"
#include "wram.hpp"
#include "data.hpp"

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
constexpr data::Ref kBombBox = data::Name::BossSunBombBox;          // thrown bombs that hit the body
constexpr data::Ref kBodyBox = data::Name::BossSunBodyBox;          // contact with the player
constexpr data::Ref kHurtFlashTable = data::Name::BossSunHurtFlashTable;   // the hurt flash: palette scripts by hit points ...
constexpr data::Ref kHurtFlashRepeat = data::Name::BossSunHurtFlashRepeat;  // ... and the one played on the frames between
constexpr data::Ref kSightBoxLeft = data::Name::BossSunSightBoxLeft, kSightBoxRight = data::Name::BossSunSightBoxRight;   // where the player is "beside" it
constexpr data::Ref kSunExplosionArea = data::Name::BossSunExplosionArea;
constexpr data::Ref kSparkScript = data::Name::BossSunSparkScript;      // animation script (bank $CA)
constexpr DeathFlashLook kSunFlashLook = {0x0A, 0x16, data::Name::BossSunFlashScript1, data::Name::BossSunFlashScript2, true};
constexpr Colours kSetupColours[] = {{data::Name::BossSunSetupColours, 2}};
constexpr Colours kSceneColours[] = {{data::Name::BossSunColours1, 10}, {data::Name::BossSunColours2, 11}, {data::Name::BossSunColours3, 12},
                                     {data::Name::BossBlastColours, 14}, {data::Name::BossSunColours4, 13}};
constexpr TileBlock kTileUploads[SunBoss::kTileBlocks] = {
    {data::Name::BossSunTiles1, 0x7000}, {data::Name::BossSunTiles2, 0x7200}, {data::Name::BossSunTiles3, 0x7400}, {data::Name::BossBlastTilesUpper, 0x6C00}, {data::Name::BossBlastTilesLower, 0x6E00},
    {data::Name::BossSunTiles4, 0x7A00}, {data::Name::BossSunTiles5, 0x7C00}, {data::Name::BossSunTiles6, 0x7600}, {data::Name::BossSunTiles7, 0x7800}};
// The parts, in the order the original makes them: flare, glow, right hand, right arm (outer
// segment first), left hand, left arm.
struct SunPartStart { BossRecord::State state; SunSide side; uint16_t segment; };
constexpr SunPartStart kSunParts[] = {
    {Boss::state<&SunFlare::appear>, {}, 0}, {Boss::state<&SunGlow::appear>, {}, 0},
    {Boss::state<&SunHand::appear>, SunSide::Right, 0}, {Boss::state<&SunArm::appear>, SunSide::Right, 2},
    {Boss::state<&SunArm::appear>, SunSide::Right, 1}, {Boss::state<&SunArm::appear>, SunSide::Right, 0},
    {Boss::state<&SunHand::appear>, SunSide::Left, 0}, {Boss::state<&SunArm::appear>, SunSide::Left, 2},
    {Boss::state<&SunArm::appear>, SunSide::Left, 1}, {Boss::state<&SunArm::appear>, SunSide::Left, 0}};
constexpr uint8_t kSunFacingLeft = 0x80;
constexpr uint16_t kSunHitPoints = 0x0B, kSunIntroFrames = 0x0100;
}  // namespace

void SunBoss::intro() const {
    anchor_sprites();
    if (r_->phase_timer >= kIntroFlickerAbove) r_->x ^= kFlickerX;
    if (--r_->phase_timer != 0) return;
    r_->walk_timer = kFirstWalkFrames;
    g_state->player.held = 0;
    enter(state<&SunBoss::walk>);
}

void SunBoss::walk() const {
    if (r_->walk_timer) --r_->walk_timer;
    move_along_facing(kWalkSpeed);
    if (checks()) return take_hit();
    if (!r_->walk_timer) {
        r_->phase_timer = kPauseFrames;
        enter(state<&SunBoss::turn_pause>);
        return;
    }
    watch_for_player();
}

void SunBoss::turn_pause() const {
    if (checks()) return take_hit();
    if (--r_->phase_timer == 0) {
        turn_around();
        r_->walk_timer = kWalkFrames;
        enter(state<&SunBoss::walk>);
        return;
    }
    watch_for_player();
}

void SunBoss::strike() const {
    if (checks()) return take_hit();
    if (--r_->strike_timer != 0) return;
    r_->strike_cooldown = kStrikeCooldownFrames;
    r_->seen_side = 0;
    enter(r_->walk_timer ? state<&SunBoss::walk> : state<&SunBoss::turn_pause>);
}

void SunBoss::hurt() const {
    anchor_sprites();
    spawn_sparks();
    hurt_tick({kHurtFlashTable, kHurtFlashRepeat});
    touch_player(kBodyBox);
    keep_alive_while_player_dies();
    if (r_->hit_points) {
        if (!r_->hurt_timer) restore_state();
        return;
    }
    start_dying();
}

void SunBoss::dying() const {
    dying_blink(kDeathBlinkBelow);
    anchor_sprites();
    spawn_sparks();
    if (--r_->phase_timer != 0) return;
    vanish(kSunFlashLook, kFadeFrames);
    enter(state<&SunBoss::fading>);
}

// Gone from the screen; the stage ends when the timer runs out.
void SunBoss::fading() const {
    if (--r_->phase_timer != 0) return;
    end_stage();
}

// The checks of the phases that walk, pause and strike, in the original's order: draw offsets,
// sparks, thrown bombs, flames, the player touching the body. True when the body was hit.
bool SunBoss::checks() const {
    anchor_sprites();
    spawn_sparks();
    sense_thrown_bombs(kBombBox);
    sense_flames(kFlameSenseList);
    touch_player(kBodyBox);
    return r_->hit != 0;
}

// Remember the phase, show the hurt flash.
void SunBoss::take_hit() const {
    save_state();
    enter(state<&SunBoss::hurt>);
}

// Hit points gone: the player is frozen, the body stays where it is and the blast child starts.
void SunBoss::start_dying() const {
    begin_dying(kSunExplosionArea, kDeathFrames);
    enter(state<&SunBoss::dying>);
}

// While walking or pausing: once the cooldown is over and the player stands beside it, strike.
void SunBoss::watch_for_player() const {
    if (r_->strike_cooldown) {
        --r_->strike_cooldown;
        return;
    }
    if (!sees_player()) return;
    r_->strike_timer = kStrikeFrames;
    enter(state<&SunBoss::strike>);
}

// Two boxes beside the body (right first); the side the player is on is noted.
bool SunBoss::sees_player() const {
    for (auto [box, side] : {std::pair{kSightBoxRight, uint16_t(2)}, std::pair{kSightBoxLeft, uint16_t(1)}}) {
        if (box_has_player(box)) {
            r_->seen_side |= side;
            return true;
        }
    }
    return false;
}

// Below 5 hit points it throws a spark every 32 frames, below 3 every 8.
void SunBoss::spawn_sparks() const {
    uint16_t hp = r_->hit_points;
    if (hp >= kSparkHitPoints) return;
    uint16_t every = hp < kFastSparkHitPoints ? 8 : 32;
    if (g_state->frame.count & (every - 1)) return;
    insert_child(state<&SunSpark::appear>, kSparkPriority);
}

// Somewhere within +-$20 of the boss controller's position (the sun's), a short animation.
void SunSpark::appear() const {
    uint16_t jitter_x = scene_random::next() & (kSparkSpread - 1);
    r_->x = Boss(kBossController)->x + jitter_x - kSparkSpread / 2;
    uint16_t jitter_y = scene_random::next() & (kSparkSpread - 1);
    r_->y = Boss(kBossController)->y + jitter_y - kSparkSpread / 2;
    r_->layer = kSparkAnimLayer;
    r_->sheet = kSparkAnimSet;
    start_animation(kSparkScript);
    enter(state<&SunSpark::burn>);
}

void SunSpark::burn() const {
    if (draw()) remove();
}

void SunBoss::prepare() const {
    g_state->player.held = 0xFFFF;
    r_->x = kSunFirstPosition[0];
    r_->y = kSunFirstPosition[1];
    for (const Colours &c : kSetupColours) core::Palette::set_row(c.row, c.from);
    expand_scene_map(kSceneMap, kSceneMapWords);
    anchor_sprites();
    for (const Colours &c : kSceneColours) core::Palette::set_row(c.row, c.from);
}

boss_shared::TileBlock SunBoss::tile_block(unsigned i) { return kTileUploads[i]; }

void SunBoss::begin() const {
    for (const SunPartStart &part : kSunParts) {
        BossRecord &r = spawn_child(part.state);
        r.side = uint16_t(part.side);
        r.segment = part.segment;
    }
    r_->facing = kSunFacingLeft;
    r_->hit_points = kSunHitPoints;
    r_->walk_timer = 0;
    r_->strike_timer = 0;
    r_->seen_side = 0;
    r_->strike_cooldown = 0;
    r_->phase_timer = kSunIntroFrames;
    enter(state<&SunBoss::intro>);
}
