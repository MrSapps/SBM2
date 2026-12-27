// The 5-8 final boss: see boss_final.hpp.
#include <algorithm>

#include "picture.hpp"
#include "palette.hpp"
#include "boss_final.hpp"

#include "boss.hpp"
#include "boss_blast.hpp"
#include "boss_engine.hpp"
#include "boss_shared.hpp"
#include "objects.hpp"
#include "palette_fades.hpp"
#include "player.hpp"
#include "scene_random.hpp"
#include "sound.hpp"
#include "stage_start.hpp"
#include "tiles.hpp"
#include "wram.hpp"
#include "data.hpp"

namespace {
using namespace boss_shared;

constexpr uint16_t kFinalFirstPosition[2] = {0x0180, 0x0050};
constexpr uint8_t kFinalFacingLeft = 0x80;
constexpr uint16_t kFinalHitPoints = 0x1C, kFinalAppearFrames = 0x100, kFinalSlamCooldown = 0x20;
// Form 1's picture: the map the setup draws (bank $CA) and the table of words every map of it uses.
constexpr data::Ref kFinalSceneMap = data::Name::BossFinalSceneMap, kFinalSceneWords = data::Name::BossFinalSceneWords;
constexpr uint16_t kFinalAnchor[2] = {0x48, 0x30};   // where its sprites are drawn from (C:E37F)
// The colour mixing of the fight (the screen layers and the colour maths, written to the video chip).
constexpr Colours kFinalSetupColours[] = {{data::Name::BossFinalColours1, 2}, {data::Name::BossFinalColours2, 3}, {data::Name::BossFinalColours3, 4}};
constexpr Colours kFinalSceneColours[] = {{data::Name::BossFinalColours4, 10}, {data::Name::BossFinalColours5, 11}, {data::Name::BossFinalColours6, 12},
                                          {data::Name::BossFinalColours7, 13}, {data::Name::BossBlastColours, 14}};
constexpr TileBlock kFinalTileUploads[FinalBoss::kTileBlocks] = {
    {data::Name::BossFinalTiles1, 0x7000}, {data::Name::BossFinalTiles2, 0x7200}, {data::Name::BossFinalTiles3, 0x7400}, {data::Name::BossBlastTilesUpper, 0x6C00},
    {data::Name::BossBlastTilesLower, 0x6E00}, {data::Name::BossFinalTiles4, 0x7A00}, {data::Name::BossFinalTiles5, 0x7C00}, {data::Name::BossFinalTiles6, 0x7E00}};
// Form 1's picture animations (bank $CC): from the start, below 21 and below 13 hit points, and at 0.
constexpr data::Ref kForm1Scenes[] = {data::Name::BossFinalForm1Scene1, data::Name::BossFinalForm1Scene2, data::Name::BossFinalForm1Scene3, data::Name::BossFinalForm1Scene4};
constexpr uint16_t kForm1HitPointSteps[] = {0x15, 0x0D};
constexpr data::Ref kForm1BrokenMap = data::Name::BossFinalForm1BrokenMap;   // the picture when it is beaten
constexpr data::Ref kForm1HurtFlashTable = data::Name::BossFinalForm1HurtFlashTable, kForm1HurtFlashRepeat = data::Name::BossFinalForm1HurtFlashRepeat;
constexpr data::Ref kForm1Box = data::Name::BossFinalForm1Box;           // contact with the player
constexpr data::Ref kForm1ThrownBombBox = data::Name::BossFinalForm1ThrownBombBox; // thrown bombs that hit it
constexpr data::Ref kForm1SenseList = data::Name::BossFinalForm1SenseList;     // the 5 x 5 sense points
constexpr data::Ref kForm1SlamBox = data::Name::BossFinalForm1SlamBox;       // the player below it: it slams
constexpr data::Ref kForm1ExplosionArea = data::Name::BossFinalForm1ExplosionArea;
constexpr uint16_t kForm1Speed = 0x100;          // 1 px/frame (8.8)
constexpr uint16_t kSweepFrames = 0xD8, kSweepMovesFrom = 0x50, kFirstSweepFrames = 0x94;
constexpr uint16_t kFirstVolleyWait = 0x40, kVolleyWait = 0x200, kVolleyFrames = 0xE0;
constexpr uint16_t kVolleyCellMask = 0x1F;       // a volley starts with the body on a 32 px column
constexpr uint16_t kVolleyHurtFrom = 0x11, kVolleyHurtTo = 0xD1;   // hits count only in this window
constexpr uint16_t kAppearFlickerFrom = 0xC0, kFlickerOffX = 0x100;
constexpr uint16_t kSlamFrames = 0xA0, kSlamRiseBelow = 0x49, kSlamDropFrom = 0x89;
constexpr uint16_t kSlamRiseSpeed = 0xFF00, kSlamDropSpeed = 0x300;
constexpr uint16_t kCollapseFrames = 0x180;
// The cut scene.
constexpr uint16_t kPadNone = 0x000F, kPadDown = 0x040F;   // what the player is made to press (BossForcedPad)
constexpr uint16_t kStageWaitRuns = 0xFF00;
constexpr uint16_t kFadeOutAt = 0xA0, kBombsBurnFrom = 0x30, kBombsBurnBelow = 0x60;
constexpr uint16_t kPoseFrames = 0xC0, kFadeInAt = 0x80, kHoldFrames = 0xF0, kDescendFrames = 0x100;
constexpr uint16_t kBurstFrames = 0x80, kVanishBlinkBelow = 0x40, kReformFrames = 0xE0;
constexpr uint16_t kBreakdownPosition[2] = {0x80, 0x48};      // where the body stands for the scene
constexpr uint16_t kPlayerScenePosition[2] = {0x80, 0xC5};    // and the player
ObjectRecord &player_one() { return g_state->objects.records[0]; }
constexpr data::Ref kBurstExplosionArea = data::Name::BossFinalBurstExplosionArea;
constexpr uint16_t kBurstBlastFrames = 0x80;
constexpr data::Ref kForm2MusicPack = data::Name::BossMusic;
constexpr int kForm2Tune = 0;
constexpr uint16_t kForm2HitPoints = 6;
constexpr Colours kForm2Colours = {data::Name::BossFinalForm2Colours, 3};
// The palette fades (C:E998 slots): the scene's colours are kept first; then each palette
// fades towards the dark set (C:CCBE) at speed 5, and later back to its own colours at speed 4.
constexpr uint8_t kSceneRow = 1;
constexpr data::Ref kDarkColours = data::Name::DarkColours;
constexpr uint8_t kFadeOutSpeed = 5, kFadeInSpeed = 4;
constexpr uint8_t kFadeOutPalettes[] = {1, 2, 3, 4, 6, 7, 0x0A, 0x0B, 0x0E, 8};
struct PaletteFade { uint8_t palette; data::Ref to; };
constexpr PaletteFade kFadeInPalettes[] = {
    {2, data::Name::BossFinalColours1}, {3, data::Name::BossFinalColours2}, {4, data::Name::BossFinalColours3}, {6, data::Name::BossFinalColours8},
    {7, data::Name::BossFinalColours9}, {0x0A, data::Name::BossFinalColours4}, {0x0B, data::Name::BossFinalColours5}, {0x0E, data::Name::BossBlastColours}, {8, data::Name::BossFinalColours10}};
// The map's bombs ($43) all turn to flames ($01) while the body breaks down.
// Form 2.
constexpr data::Ref kForm2Scene = data::Name::BossFinalForm2Scene;          // its picture animation (bank $CC)
constexpr uint16_t kForm2Anchor = 0x20;           // its sprites are drawn from (C:E390)
constexpr data::Ref kForm2SenseList = data::Name::BossFinalForm2SenseList;      // the sense points (flames do not hurt it: the hit is cleared)
constexpr data::Ref kForm2Box = data::Name::BossFinalForm2Box;            // contact with the player
constexpr data::Ref kForm2ThrownBombBox = data::Name::BossFinalForm2ThrownBombBox;
constexpr data::Ref kForm2HurtFlashTable = data::Name::BossFinalForm2HurtFlashTable, kForm2HurtFlashRepeat = data::Name::BossFinalForm2HurtFlashRepeat;
constexpr uint16_t kForm2AppearBlinkFrom = 0xA0;
constexpr data::Ref kWaypoints = data::Name::BossFinalWaypoints;           // 16 (x, y) words
constexpr data::Ref kWaypointBox = data::Name::BossFinalWaypointBox;         // this near the waypoint: a new one
constexpr uint16_t kAimEvery = 0x0F;              // it re-aims when the boss frame count & this is 0
constexpr data::Ref kForm2Speeds[] = {data::Name::BossFinalForm2Speed1, data::Name::BossFinalForm2Speed2, data::Name::BossFinalForm2Speed3};   // 16 (x, y) speeds: at 5+, 3-4, 0-2 hit points
constexpr uint16_t kForm2FastBelow = 5, kForm2FasterBelow = 3;
constexpr data::Ref kForm2ExplosionArea = data::Name::BossFinalForm2ExplosionArea;
constexpr uint16_t kForm2DeathFrames = 0x140, kForm2BlinkBelow = 0x40;
constexpr uint16_t kFinalDeathScore = 800;        // in hundreds, as C:96AF counts
constexpr uint16_t kSilenceFrames = 0x80, kEscapeFrames = 0x280, kEscapeFadeAt = 0x40;
constexpr data::Ref kRunDirections = data::Name::BossFinalRunDirections;       // 8 words of pad bits
constexpr uint16_t kRunFramesMin = 8, kRunFramesMask = 0x0F, kBlastsMin = 2, kBlastsMask = 7;
constexpr uint16_t kBlastsCrackle = 4;            // a crackle goes with the blasts when this bit is set
constexpr uint16_t kRunRight = 0x0100, kRunLeft = 0x0200, kRunDown = 0x0400, kRunUp = 0x0800;   // pad bits
constexpr uint16_t kArenaNear = 0x40, kArenaFar = 0xC0;   // the player near an edge does not run into it
constexpr uint8_t kEscapeSparkPriority = 0x40, kEscapeSparkLayer = 0x0C;
void stop_player_in_pose() { stage::face_the_boss(player::Player::numbered(0)); }
// C:CEC0
void set_off_bombs_on_map() {
    for (uint16_t &tile : cells::maps().tiles)
        if (tile == tile::BombTicking) tile = tile::Flame;
}
}  // namespace

void FinalBoss::prepare() const {
    g_state->player.held = 0xFFFF;
    r_->x = kFinalFirstPosition[0];
    r_->y = kFinalFirstPosition[1];
    for (const Colours &c : kFinalSetupColours) core::Palette::set_row(c.row, c.from);
    expand_scene_map(kFinalSceneMap, kFinalSceneWords);
    anchor_sprites(kFinalAnchor[0], kFinalAnchor[1]);
    for (const Colours &c : kFinalSceneColours) core::Palette::set_row(c.row, c.from);
}

boss_shared::TileBlock FinalBoss::tile_block(unsigned i) { return kFinalTileUploads[i]; }

// The arm and the head are its children; the screen mixes the scene layer in.
void FinalBoss::begin() const {
    spawn_child(state<&FinalBossArm::appear>);
    spawn_child(state<&FinalBossHead::appear>);
    core::picture().mix = {video::kLayer1 | video::kLayer2 | video::kLayer3 | video::kAllSprites, video::kAllSprites,
                           video::kLayer2, video::Mix::Average};
    r_->facing = kFinalFacingLeft;
    r_->hit_points = kFinalHitPoints;
    r_->sweep_timer = 0;
    r_->slam_timer = 0;
    r_->slam_cooldown = kFinalSlamCooldown;
    r_->volley_timer = 0;
    r_->volley_wait = kFinalAppearFrames;
    enter(state<&FinalBoss::appear>);
}

// C:C9C2
void FinalBoss::animate_by_hit_points() const {
    data::Ref scene = kForm1Scenes[3];
    if (r_->hit_points) {
        scene = kForm1Scenes[2];
        if (r_->hit_points >= kForm1HitPointSteps[1]) scene = r_->hit_points >= kForm1HitPointSteps[0] ? kForm1Scenes[0] : kForm1Scenes[1];
    }
    animate_scene(scene, kFinalSceneWords);
}

void FinalBoss::anchor() const { anchor_sprites(kFinalAnchor[0], kFinalAnchor[1]); }

void FinalBoss::touch() const { touch_player(kForm1Box); }

void FinalBoss::sense_hits() const {
    sense_thrown_bombs(kForm1ThrownBombBox);
    sense_flames(kForm1SenseList);
}

// It flickers in (its x alternates between two places) while the player is frozen.
void FinalBoss::appear() const {
    animate_by_hit_points();
    anchor();
    if (r_->volley_wait >= kAppearFlickerFrom) r_->x ^= kFlickerOffX;
    if (--r_->volley_wait != 0) return;
    r_->volley_wait = kFirstVolleyWait;
    r_->sweep_timer = kFirstSweepFrames;
    g_state->player.held = 0;
    enter(state<&FinalBoss::patrol>);
}

// It moves along its facing while the sweep has $50 frames or more left, and stands for the rest;
// then it turns. While it moves the volley comes nearer; when it is due (and the body is on a
// column) the volley starts, else a slam once the cooldown is over and the player is below it.
void FinalBoss::patrol() const {
    hurt_tick_splitting({kForm1HurtFlashTable, kForm1HurtFlashRepeat});
    animate_by_hit_points();
    if (r_->sweep_timer >= kSweepMovesFrom) {
        move_along_facing(kForm1Speed);
        if (r_->volley_wait) --r_->volley_wait;
    }
    anchor();
    sense_hits();
    touch();
    keep_alive_while_player_dies();
    if (!r_->hit_points) {
        collapse();
        return;
    }
    if (!r_->sweep_timer) {
        turn_around();
        r_->sweep_timer = kSweepFrames;
        return;
    }
    --r_->sweep_timer;
    if (!r_->volley_wait) {
        if (r_->x & kVolleyCellMask) return;
        r_->volley_timer = kVolleyFrames;
        r_->volley_wait = kVolleyWait;
        enter(state<&FinalBoss::volley>);
        return;
    }
    if (r_->slam_cooldown) {
        if (r_->sweep_timer >= kSweepMovesFrom) --r_->slam_cooldown;
        return;
    }
    if (!box_has_player(kForm1SlamBox)) return;
    r_->slam_timer = kSlamFrames;
    enter(state<&FinalBoss::slam>);
}

// Holds, drops 3 px a frame, holds again and rises 1 px a frame.
void FinalBoss::slam() const {
    hurt_tick_splitting({kForm1HurtFlashTable, kForm1HurtFlashRepeat});
    animate_by_hit_points();
    if (r_->slam_timer < kSlamRiseBelow) move_vertically(kSlamRiseSpeed);
    else if (r_->slam_timer >= kSlamDropFrom) move_vertically(kSlamDropSpeed);
    anchor();
    sense_hits();
    touch();
    keep_alive_while_player_dies();
    if (!r_->hit_points) {
        collapse();
        return;
    }
    if (--r_->slam_timer != 0) return;
    r_->slam_cooldown = kFinalSlamCooldown;
    enter(state<&FinalBoss::patrol>);
}

// Stands while the arm drops the balls. Only in the middle of the volley do hits count (and a hit
// starts the picture over); at its ends they are forgotten.
void FinalBoss::volley() const {
    hurt_tick_splitting({kForm1HurtFlashTable, kForm1HurtFlashRepeat});
    animate_by_hit_points();
    anchor();
    sense_hits();
    keep_alive_while_player_dies();
    if (!r_->hit_points) {
        collapse();
        return;
    }
    touch();
    if (r_->volley_timer >= kVolleyHurtFrom && r_->volley_timer < kVolleyHurtTo) {
        if (r_->hit) {
            r_->scene_step = 0;
            r_->scene_delay = 0;
        }
    } else {
        r_->hit = 0;
    }
    if (--r_->volley_timer != 0) return;
    enter(state<&FinalBoss::patrol>);
}

void FinalBoss::collapse() const {
    defeated();
    r_->rest_x = r_->x;
    expand_scene_map(kForm1BrokenMap, kFinalSceneWords);
    BossRecord &blast = spawn_child(state<&Explosion::start>);
    blast.blast_area = kForm1ExplosionArea;
    r_->sweep_timer = kCollapseFrames;
    g_state->player.held = 0xFFFF;
    enter(state<&FinalBoss::collapse_scene>);
}

// C:CCDE  (The copy leaves the first colour where it was.)
void FinalBoss::fade_out_colours() const {
    GraphicsState &graphics = g_state->graphics;
    std::copy_n(graphics.colours + 16 * kSceneRow + 1, 15, graphics.kept_colours + 1);
    for (uint8_t palette : kFadeOutPalettes) palette_fades::start(palette, kDarkColours, kFadeOutSpeed);
}

// C:CDE3
void FinalBoss::fade_in_colours() const {
    for (const PaletteFade &f : kFadeInPalettes) palette_fades::start(f.palette, f.to, kFadeInSpeed);
    palette_fades::start(kSceneRow, g_state->graphics.kept_colours, kFadeInSpeed);
}

// Form 1 breaks down while the blast plays: the music ends, the colours fade out, the bombs on the
// map go off; then the body and the player are put in place for the scene.
void FinalBoss::collapse_scene() const {
    g_state->boss.forced_pad = kPadNone;
    animate_by_hit_points();
    anchor();
    if (r_->scene_timer == kFadeOutAt) {
        fade_out_colours();
        sound::fade_out_music();
    }
    if (r_->scene_timer < kBombsBurnBelow && r_->scene_timer >= kBombsBurnFrom) set_off_bombs_on_map();
    if (--r_->scene_timer != 0) return;
    r_->scene_timer = kPoseFrames;
    r_->x = kBreakdownPosition[0];
    r_->y = kBreakdownPosition[1];
    r_->rest_x = r_->x;
    player_one().x = kPlayerScenePosition[0];
    player_one().y = kPlayerScenePosition[1];
    g_state->boss.forced_pad = kPadDown;
    enter(state<&FinalBoss::pose>);
}

void FinalBoss::pose() const {
    stop_player_in_pose();
    g_state->stage.wait = 0;
    g_state->stage.progress = 0;
    g_state->boss.forced_pad = kPadNone;
    enter(state<&FinalBoss::brighten>);
}

void FinalBoss::brighten() const {
    player_one().palette = player_one().own_palette;
    g_state->stage.wait = 0;
    anchor();
    if (r_->scene_timer == kFadeInAt) fade_in_colours();
    if (--r_->scene_timer != 0) return;
    r_->scene_timer = kHoldFrames;
    enter(state<&FinalBoss::hold>);
}

void FinalBoss::hold() const {
    g_state->stage.wait = 0;
    anchor();
    if (--r_->scene_timer != 0) return;
    r_->scene_timer = kDescendFrames;
    g_state->stage.wait = kStageWaitRuns;
    enter(state<&FinalBoss::descend>);
}

void FinalBoss::descend() const {
    g_state->player.held = 0xFFFF;
    g_state->boss.forced_pad = kPadNone;
    anchor();
    if (--r_->scene_timer != 0) return;
    g_state->boss.forced_pad = kPadDown;
    enter(state<&FinalBoss::burst>);
}

void FinalBoss::burst() const {
    stop_player_in_pose();
    g_state->stage.wait = 0;
    g_state->stage.progress = 0;
    anchor();
    for (int i = 0; i < 2; ++i) {
        BossRecord &blast = spawn_child(state<&Explosion::burst>);
        blast.countdown = kBurstBlastFrames;
        blast.blast_area = kBurstExplosionArea;
    }
    r_->scene_timer = kBurstFrames;
    enter(state<&FinalBoss::vanish_form1>);
}

// It blinks out; then form 2's music starts and its colours are set.
void FinalBoss::vanish_form1() const {
    g_state->stage.wait = 0;
    if (r_->scene_timer < kVanishBlinkBelow && !(r_->scene_timer & 1)) r_->x ^= kFlickerOffX;
    anchor();
    if (--r_->scene_timer != 0) return;
    sound::load_music(kForm2MusicPack);
    sound::play_tune(kForm2Tune);
    r_->scene_timer = kReformFrames;
    r_->hit_points = kForm2HitPoints;
    r_->scene_step = 0;
    r_->scene_delay = 0;
    core::Palette::set_row(kForm2Colours.row, kForm2Colours.from);
    enter(state<&FinalBoss::reform>);
}

void FinalBoss::anchor_form2() const { anchor_sprites(kForm2Anchor, kForm2Anchor); }

void FinalBoss::fight_resumes() const {
    g_state->objects.records[0].kit.hearts = g_state->boss.saved_hearts;
    g_state->boss.player_safe = 0;
}

// Form 2 flickers in while the player is still frozen; flames on it are sensed (a bomb on a sense
// point is eaten), the hit does not count.
void FinalBoss::reform() const {
    g_state->stage.wait = 0;
    animate_scene(kForm2Scene, kFinalSceneWords);
    if (r_->scene_timer >= kForm2AppearBlinkFrom && !(r_->scene_timer & 1)) r_->x ^= kFlickerOffX;
    anchor_form2();
    sense_flames(kForm2SenseList);
    if (--r_->scene_timer != 0) return;
    g_state->stage.wait = kStageWaitRuns;
    r_->scene_timer = 1;
    fight_resumes();
    g_state->player.held = 0;
    enter(state<&FinalBoss::fly>);
}

// Every 16 frames it aims at its waypoint (the player's position stands in for it while the angle
// and the box are worked out); within the box of the waypoint it picks another at random.
void FinalBoss::aim() const {
    uint32_t point = kWaypoints + uint16_t((r_->waypoint & 0xF) * 4);
    uint16_t player_x = player_one().x, player_y = player_one().y;
    player_one().x = wram::rom16(point);
    player_one().y = wram::rom16(point + 2);
    if (box_has_player(kWaypointBox)) r_->waypoint = scene_random::next() & 0xF;
    r_->heading = uint8_t(direction_to_player());
    player_one().y = player_y;
    player_one().x = player_x;
}

// It flies along its heading (faster as it loses hit points). Flames are sensed but forgotten:
// only a thrown bomb hurts it.
void FinalBoss::fly() const {
    if (!(g_state->boss.frames & kAimEvery)) aim();
    data::Ref speeds = r_->hit_points < kForm2FasterBelow ? kForm2Speeds[2]
                      : r_->hit_points < kForm2FastBelow ? kForm2Speeds[1] : kForm2Speeds[0];
    uint32_t speed = speeds + uint16_t((r_->heading & 0xF) * 4);
    move_horizontally(wram::rom16(speed));
    move_vertically(wram::rom16(speed + 2));
    animate_scene(kForm2Scene, kFinalSceneWords);
    anchor_form2();
    sense_flames(kForm2SenseList);
    touch_player(kForm2Box);
    r_->hit = 0;
    sense_thrown_bombs(kForm2ThrownBombBox);
    if (!r_->hit) return;
    save_state();
    enter(state<&FinalBoss::hurt>);
}

void FinalBoss::hurt() const {
    anchor_form2();
    hurt_tick({kForm2HurtFlashTable, kForm2HurtFlashRepeat});
    touch_player(kForm2Box);
    keep_alive_while_player_dies();
    if (!r_->hit_points) {
        start_dying();
        return;
    }
    if (r_->hurt_timer | r_->hit) return;
    restore_state();
}

void FinalBoss::start_dying() const {
    begin_dying(kForm2ExplosionArea, kForm2DeathFrames);
    enter(state<&FinalBoss::dying>);
}

void FinalBoss::dying() const {
    dying_blink(kForm2BlinkBelow);
    anchor_form2();
    if (--r_->countdown != 0) return;
    add_score(kFinalDeathScore);
    BossEngine::clear_picture();
    sound::fade_out_music();
    r_->x = kOffScreenX;
    r_->countdown = kSilenceFrames;
    enter(state<&FinalBoss::silence>);
}

void FinalBoss::silence() const {
    if (--r_->countdown != 0) return;
    r_->countdown = kEscapeFrames;
    r_->blast_timer = (scene_random::next() & kBlastsMask) + kBlastsMin;
    enter(state<&FinalBoss::escape>);
}

// A direction at random, but not into the edge of the arena the player is near (the first edge
// found, in the order left, right, top, bottom); a refused pick takes the next one of the table.
void FinalBoss::pick_run_direction() const {
    uint16_t pick = scene_random::next();
    for (;;) {
        r_->run_direction = wram::rom16(kRunDirections + uint16_t((pick & 7) * 2));
        uint16_t px = player_one().x, py = player_one().y;
        uint16_t refused;
        if (px < kArenaNear) refused = kRunLeft;
        else if (px >= kArenaFar) refused = kRunRight;
        else if (py < kArenaNear) refused = kRunUp;
        else if (py >= kArenaFar) refused = kRunDown;
        else return;
        if (r_->run_direction != refused) return;
        ++pick;
    }
}

// Two sparks of the death blast at random spots of the arena (the random generator is run on a few
// times first); sometimes with a crackle.
void FinalBoss::scatter_blasts() const {
    for (uint16_t n = (g_state->boss.frames & 3) + 1; n; --n) scene_random::next();
    r_->blast_timer = (scene_random::next() & kBlastsMask) + kBlastsMin;
    if (r_->blast_timer & kBlastsCrackle) sound::play(sound::Effect::BlastCrackle);
    BossRecord &left = insert_child(state<&ExplosionSpark::appear>, kEscapeSparkPriority);
    left.x = uint16_t(((scene_random::next() & 0x3F) - 0x20) & 0xFF);
    left.y = scene_random::next() & 0xFF;
    left.layer = kEscapeSparkLayer;
    BossRecord &right = insert_child(state<&ExplosionSpark::appear>, kEscapeSparkPriority);
    right.x = scene_random::next() & 0xFF;
    uint16_t y = uint16_t(((scene_random::next() & 0x7F) - 0x40) & 0xFF);
    if (y >= 0x80) y -= 0x40;
    right.y = uint16_t(y + 0x30);
    right.layer = kEscapeSparkLayer;
}

// The player runs about (a new direction every 8-23 frames), blasts go off; at the end the colours
// fade and the stage is won.
void FinalBoss::escape() const {
    if (r_->run_timer) {
        --r_->run_timer;
    } else {
        r_->run_timer = (scene_random::next() & kRunFramesMask) + kRunFramesMin;
        pick_run_direction();
    }
    g_state->boss.forced_pad = r_->run_direction | kPadNone;
    if (--r_->blast_timer == 0) scatter_blasts();
    if (r_->countdown == kEscapeFadeAt) fade_out_colours();
    if (--r_->countdown != 0) return;
    end_stage();
    enter(state<&FinalBoss::over>);
}
