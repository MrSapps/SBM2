// The 5-8 final boss: see boss_final.hpp.
#include "boss_final.hpp"

#include "boss.hpp"
#include "boss_engine.hpp"
#include "boss_shared.hpp"
#include "objects.hpp"
#include "palette_fades.hpp"
#include "player.hpp"
#include "scene_random.hpp"
#include "sound.hpp"
#include "tiles.hpp"
#include "wram.hpp"

extern "C" {
#include "hook.h"
}

namespace {
using namespace boss_shared;

constexpr uint16_t kFinalState[] = {0xC884, 0xC8D6, 0xCAC4, 0xCB56, 0xCC4B, 0xCEEA, 0xCF14, 0xCF52, 0xCF82, 0xCFB6,
                                     0xD03A, 0xD0B8, 0xD139, 0xD2E7, 0xD382, 0xD3DD, 0xD416, 0xD59A};
constexpr uint16_t kFinalArmFirst = 0xD5A3, kFinalHeadFirst = 0xDCF6;   // the children's first states
constexpr uint16_t kFinalFirstPosition[2] = {0x0180, 0x0050};
constexpr uint8_t kFinalFacingLeft = 0x80;
constexpr uint16_t kFinalHitPoints = 0x1C, kFinalAppearFrames = 0x100, kFinalSlamCooldown = 0x20;
// Form 1's picture: the map the setup draws (bank $CA) and the table of words every map of it uses.
constexpr uint32_t kFinalSceneMap = 0xCAF6D2, kFinalSceneWords = 0xCAFE52;
constexpr uint16_t kFinalAnchor[2] = {0x48, 0x30};   // where its sprites are drawn from (C:E37F)
// The colour mixing of the fight (the screen layers and the colour maths, written to the video chip).
constexpr uint32_t kMainScreenReg = 0x212C, kSubScreenReg = 0x212D, kColourMathReg = 0x2131;
constexpr uint8_t kFinalMainScreen = 0x17, kFinalSubScreen = 0x10, kFinalColourMath = 0x42;
constexpr Colours kFinalSetupColours[] = {{0xC8F7A6, 0x2460}, {0xC8F7C6, 0x2480}, {0xC8F7E6, 0x24A0}};
constexpr Colours kFinalSceneColours[] = {{0xCAE3D4, 0x2560}, {0xCAE3F4, 0x2580}, {0xCAE414, 0x25A0},
                                          {0xCAE4B4, 0x25C0}, {0xCAE454, 0x25E0}};
constexpr TileBlock kFinalTileUploads[FinalBoss::kTileBlocks] = {
    {0xCABA2A, 0x7000}, {0xCABDF4, 0x7200}, {0xCABFAA, 0x7400}, {0xCAD2F3, 0x6C00},
    {0xCAD6F5, 0x6E00}, {0xCAC1EC, 0x7A00}, {0xCADB83, 0x7C00}, {0xCADF85, 0x7E00}};
constexpr uint32_t kFinalUploadReturn[FinalBoss::kTileBlocks] = {
    0xCCC77C, 0xCCC794, 0xCCC7AC, 0xCCC7C4, 0xCCC7DC, 0xCCC7F4, 0xCCC80C, 0xCCC824};
// Form 1's picture animations (bank $CC): from the start, below 21 and below 13 hit points, and at 0.
constexpr uint16_t kForm1Scenes[] = {0xCA28, 0xCA4F, 0xCA76, 0xCA9D};
constexpr uint16_t kForm1HitPointSteps[] = {0x15, 0x0D};
constexpr uint32_t kForm1BrokenMap = 0xCAFB52;   // the picture when it is beaten
constexpr uint16_t kForm1HurtFlashTable = 0xA861, kForm1HurtFlashRepeat = 0xA865;
constexpr uint16_t kForm1Box = 0xCA20;           // contact with the player
constexpr uint16_t kForm1ThrownBombBox = 0x97E0; // thrown bombs that hit it
constexpr uint16_t kForm1SenseList = 0xA384;     // the 5 x 5 sense points
constexpr uint16_t kForm1SlamBox = 0xD59B;       // the player below it: it slams
constexpr uint16_t kForm1ExplosionArea = 0xA8EB;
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
constexpr uint32_t kStageWaitTimer = 0x7E5E3E, kStageWaitTimerHigh = 0x7E5E40;   // held at 0 while the scene plays
constexpr uint16_t kStageWaitRuns = 0xFF00;
constexpr uint16_t kFadeOutAt = 0xA0, kBombsBurnFrom = 0x30, kBombsBurnBelow = 0x60;
constexpr uint16_t kPoseFrames = 0xC0, kFadeInAt = 0x80, kHoldFrames = 0xF0, kDescendFrames = 0x100;
constexpr uint16_t kBurstFrames = 0x80, kVanishBlinkBelow = 0x40, kReformFrames = 0xE0;
constexpr uint16_t kBreakdownPosition[2] = {0x80, 0x48};      // where the body stands for the scene
constexpr uint16_t kPlayerScenePosition[2] = {0x80, 0xC5};    // and the player
constexpr uint32_t kPlayerX = 0x7E8010, kPlayerY = 0x7E8018;
constexpr uint32_t kPlayerSceneFrame = 0x7E8006, kPlayerFrame = 0x7E802A;   // P1 +$06 follows +$2A
constexpr uint16_t kBurstBlastChild = 0xA92E, kBurstBlastFrames = 0x80, kBurstExplosionArea = 0xA903;
constexpr uint32_t kForm2MusicPack = 0xC3A2EB;
constexpr uint8_t kForm2MusicStart = 0x01;      // raw sound command
constexpr uint16_t kForm2HitPoints = 6;
constexpr Colours kForm2Colours = {0xC8F806, 0x2480};
// The palette fades (C:E998 slots): the scene's colours are kept at $1C40 first; then each palette
// fades towards the dark set (C:CCBE) at speed 5, and later back to its own colours at speed 4.
constexpr uint32_t kKeptColours = 0x001C40, kSceneColoursToKeep = 0x7E2440;
constexpr uint32_t kDarkColours = 0xCCCCBE;
constexpr uint8_t kFadeOutSpeed = 5, kFadeInSpeed = 4;
constexpr uint8_t kFadeOutPalettes[] = {1, 2, 3, 4, 6, 7, 0x0A, 0x0B, 0x0E, 8};
struct PaletteFade { uint8_t palette; uint32_t to; };
constexpr PaletteFade kFadeInPalettes[] = {
    {2, 0xC8F7A6}, {3, 0xC8F7C6}, {4, 0xC8F7E6}, {1, kKeptColours}, {6, 0xC1F23C},
    {7, 0xC1F25C}, {0x0A, 0xCAE3D4}, {0x0B, 0xCAE3F4}, {0x0E, 0xCAE454}, {8, 0xC1DB5E}};
// The map's bombs ($43) all turn to flames ($01) while the body breaks down.
constexpr uint32_t kTileMapStart = 0x7FC000;
constexpr uint16_t kTileMapCells = 0x1000;
// Form 2.
constexpr uint16_t kForm2Scene = 0xD2B2;          // its picture animation (bank $CC)
constexpr uint16_t kForm2Anchor = 0x20;           // its sprites are drawn from (C:E390)
constexpr uint16_t kForm2SenseList = 0xA3EA;      // the sense points (flames do not hurt it: the hit is cleared)
constexpr uint16_t kForm2Box = 0xD26A;            // contact with the player
constexpr uint16_t kForm2ThrownBombBox = 0x97E8;
constexpr uint16_t kForm2HurtFlashTable = 0xA89B, kForm2HurtFlashRepeat = 0xA8A7;
constexpr uint16_t kForm2AppearBlinkFrom = 0xA0;
constexpr uint16_t kWaypoints = 0xD272;           // 16 (x, y) words
constexpr uint16_t kWaypointBox = 0xD262;         // this near the waypoint: a new one
constexpr uint16_t kAimEvery = 0x0F;              // it re-aims when the boss frame count & this is 0
constexpr uint16_t kForm2Speeds[] = {0xE16F, 0xE1AF, 0xE1EF};   // 16 (x, y) speeds: at 5+, 3-4, 0-2 hit points
constexpr uint16_t kForm2FastBelow = 5, kForm2FasterBelow = 3;
constexpr uint16_t kForm2DeathFrames = 0x140, kForm2BlinkBelow = 0x40, kForm2ExplosionArea = 0xA903;
constexpr uint16_t kFinalDeathScore = 800;        // in hundreds, as C:96AF counts
constexpr uint16_t kSilenceFrames = 0x80, kEscapeFrames = 0x280, kEscapeFadeAt = 0x40;
constexpr uint16_t kRunDirections = 0xD406;       // 8 words of pad bits
constexpr uint16_t kRunFramesMin = 8, kRunFramesMask = 0x0F, kBlastsMin = 2, kBlastsMask = 7;
constexpr uint16_t kBlastsCrackle = 4;            // a crackle goes with the blasts when this bit is set
constexpr uint16_t kRunRight = 0x0100, kRunLeft = 0x0200, kRunDown = 0x0400, kRunUp = 0x0800;   // pad bits
constexpr uint16_t kArenaNear = 0x40, kArenaFar = 0xC0;   // the player near an edge does not run into it
constexpr uint16_t kEscapeSpark = 0xA9BE;         // the death blast's spark
constexpr uint8_t kEscapeSparkPriority = 0x40, kEscapeSparkLayer = 0x0C;
// C1:3ACC  On a world's last stages.
void stop_player_in_pose() {
    using namespace player;
    constexpr uint16_t kFirstLastStage = 6, kPoseSprite = 0x1C;
    constexpr uint16_t kStands = 0x3000, kWalksOrTurns = 0xC000;
    if ((wram::u16(wram::addr::CurrentStage) & 0x0F) < kFirstLastStage) return;
    const Player p1(uint16_t(wram::addr::Player1));
    p1.u16(off::Sprite) = kPoseSprite;
    p1.u16(off::Ctrl) = (p1.u16(off::Ctrl) | kStands) & uint16_t(~kWalksOrTurns);
    p1.u16(Object::Status) = 0;
    p1.u16(off::Pad) = 0;
    p1.u16(off::Flags) &= uint16_t(~flag::Flashing);
}
// C:CEC0
void set_off_bombs_on_map() {
    for (uint16_t i = 0; i < kTileMapCells; ++i) {
        uint32_t cell = kTileMapStart + 2 * i;
        if (wram::u16(cell) == tile::BombTicking) wram::u16(cell) = tile::Flame;
    }
}
}  // namespace

void FinalBoss::enter(Phase p) const { set_state_address(kFinalState[uint8_t(p)]); }

void FinalBoss::prepare() const {
    wram::u16(wram::addr::PlayerCutsceneLock) = 0xFFFF;
    x() = kFinalFirstPosition[0];
    y() = kFinalFirstPosition[1];
    for (const Colours &c : kFinalSetupColours) copy_colours(0x7E0000 | c.to, c.from);
    expand_scene_map(kFinalSceneMap, kFinalSceneWords, kSceneBuffer);
    anchor_sprites(kFinalAnchor[0], kFinalAnchor[1]);
    for (const Colours &c : kFinalSceneColours) copy_colours(0x7E0000 | c.to, c.from);
}

uint32_t FinalBoss::upload_return(unsigned i) { return kFinalUploadReturn[i]; }

void FinalBoss::queue_tile_block(unsigned i) const {
    wram::u16(0x6D) = uint16_t(kFinalTileUploads[i].from);
    wram::u8(0x6F) = uint8_t(kFinalTileUploads[i].from >> 16);
    wram::u16(0x73) = kFinalTileUploads[i].video;
}

// The arm and the head are its children; the screen mixes the scene layer in.
Boss::Child FinalBoss::begin() const {
    spawn_child(rom(kFinalArmFirst));
    Child head = spawn_child(rom(kFinalHeadFirst));
    WriteLong8(kMainScreenReg, kFinalMainScreen);
    WriteLong8(kSubScreenReg, kFinalSubScreen);
    WriteLong8(kColourMathReg, kFinalColourMath);
    u8(0x0F) = kFinalFacingLeft;
    hit_points() = kFinalHitPoints;
    sweep_timer() = 0;
    slam_timer() = 0;
    slam_cooldown() = kFinalSlamCooldown;
    volley_timer() = 0;
    volley_wait() = kFinalAppearFrames;
    unused_32() = 0;
    enter(Phase::Appear);
    return head;
}

// C:C9C2
void FinalBoss::animate_by_hit_points() const {
    uint16_t scene = kForm1Scenes[3];
    if (hit_points()) {
        scene = kForm1Scenes[2];
        if (hit_points() >= kForm1HitPointSteps[1]) scene = hit_points() >= kForm1HitPointSteps[0] ? kForm1Scenes[0] : kForm1Scenes[1];
    }
    animate_scene(rom(scene), kFinalSceneWords);
}

void FinalBoss::anchor() const { anchor_sprites(kFinalAnchor[0], kFinalAnchor[1]); }

void FinalBoss::touch() const { touch_player(rom(kForm1Box)); }

void FinalBoss::sense_hits() const {
    sense_thrown_bombs(rom(kForm1ThrownBombBox));
    sense_flames(rom(kForm1SenseList));
}

// It flickers in (its x alternates between two places) while the player is frozen.
void FinalBoss::appear() const {
    animate_by_hit_points();
    anchor();
    if (volley_wait() >= kAppearFlickerFrom) x() ^= kFlickerOffX;
    if (--volley_wait() != 0) return;
    volley_wait() = kFirstVolleyWait;
    sweep_timer() = kFirstSweepFrames;
    wram::u16(wram::addr::PlayerCutsceneLock) = 0;
    enter(Phase::Patrol);
}

// It moves along its facing while the sweep has $50 frames or more left, and stands for the rest;
// then it turns. While it moves the volley comes nearer; when it is due (and the body is on a
// column) the volley starts, else a slam once the cooldown is over and the player is below it.
void FinalBoss::patrol() const {
    hurt_tick_splitting({rom(kForm1HurtFlashTable), rom(kForm1HurtFlashRepeat)});
    animate_by_hit_points();
    if (sweep_timer() >= kSweepMovesFrom) {
        move_along_facing(kForm1Speed);
        if (volley_wait()) --volley_wait();
    }
    anchor();
    sense_hits();
    touch();
    keep_alive_while_player_dies();
    if (!hit_points()) {
        collapse();
        return;
    }
    if (!sweep_timer()) {
        turn_around();
        sweep_timer() = kSweepFrames;
        return;
    }
    --sweep_timer();
    if (!volley_wait()) {
        if (x() & kVolleyCellMask) return;
        volley_timer() = kVolleyFrames;
        volley_wait() = kVolleyWait;
        enter(Phase::Volley);
        return;
    }
    if (slam_cooldown()) {
        if (sweep_timer() >= kSweepMovesFrom) --slam_cooldown();
        return;
    }
    if (!box_has_player(kForm1SlamBox)) return;
    slam_timer() = kSlamFrames;
    enter(Phase::Slam);
}

// Holds, drops 3 px a frame, holds again and rises 1 px a frame.
void FinalBoss::slam() const {
    hurt_tick_splitting({rom(kForm1HurtFlashTable), rom(kForm1HurtFlashRepeat)});
    animate_by_hit_points();
    if (slam_timer() < kSlamRiseBelow) move_vertically(kSlamRiseSpeed);
    else if (slam_timer() >= kSlamDropFrom) move_vertically(kSlamDropSpeed);
    anchor();
    sense_hits();
    touch();
    keep_alive_while_player_dies();
    if (!hit_points()) {
        collapse();
        return;
    }
    if (--slam_timer() != 0) return;
    slam_cooldown() = kFinalSlamCooldown;
    enter(Phase::Patrol);
}

// Stands while the arm drops the balls. Only in the middle of the volley do hits count (and a hit
// starts the picture over); at its ends they are forgotten.
void FinalBoss::volley() const {
    hurt_tick_splitting({rom(kForm1HurtFlashTable), rom(kForm1HurtFlashRepeat)});
    animate_by_hit_points();
    anchor();
    sense_hits();
    keep_alive_while_player_dies();
    if (!hit_points()) {
        collapse();
        return;
    }
    touch();
    if (volley_timer() >= kVolleyHurtFrom && volley_timer() < kVolleyHurtTo) {
        if (hit()) {
            scene_step() = 0;
            scene_delay() = 0;
        }
    } else {
        hit() = 0;
    }
    if (--volley_timer() != 0) return;
    enter(Phase::Patrol);
}

void FinalBoss::collapse() const {
    defeated();
    rest_x() = x();
    expand_scene_map(kForm1BrokenMap, kFinalSceneWords, kSceneBuffer);
    Child blast = spawn_child(rom(kExplosionChild));
    wram::u16(blast.record + kExplosionCallbackField) = kForm1ExplosionArea;
    wram::u8(blast.record + kExplosionCallbackField + 2) = kBank;
    sweep_timer() = kCollapseFrames;
    wram::u16(wram::addr::PlayerCutsceneLock) = 0xFFFF;
    enter(Phase::Collapse);
}

bool FinalBoss::in_phase(Phase p) const { return state_address() == kFinalState[uint8_t(p)]; }

// C:CCDE  (The copy leaves the first colour where it was.)
void FinalBoss::fade_out_colours() const {
    for (uint16_t i = 2; i <= 0x20; i += 2) wram::u16(kKeptColours + i) = wram::u16(kSceneColoursToKeep + i);
    for (uint8_t palette : kFadeOutPalettes) palette_fades::start(palette, kDarkColours, kFadeOutSpeed);
}

// C:CDE3
void FinalBoss::fade_in_colours() const {
    for (const PaletteFade &f : kFadeInPalettes) palette_fades::start(f.palette, f.to, kFadeInSpeed);
}

// Form 1 breaks down while the blast plays: the music ends, the colours fade out, the bombs on the
// map go off; then the body and the player are put in place for the scene.
void FinalBoss::collapse_scene() const {
    wram::u16(wram::addr::BossForcedPad) = kPadNone;
    animate_by_hit_points();
    anchor();
    if (scene_timer() == kFadeOutAt) {
        fade_out_colours();
        sound::send_volume();
    }
    if (scene_timer() < kBombsBurnBelow && scene_timer() >= kBombsBurnFrom) set_off_bombs_on_map();
    if (--scene_timer() != 0) return;
    scene_timer() = kPoseFrames;
    x() = kBreakdownPosition[0];
    y() = kBreakdownPosition[1];
    rest_x() = x();
    wram::u16(kPlayerX) = kPlayerScenePosition[0];
    wram::u16(kPlayerY) = kPlayerScenePosition[1];
    wram::u16(wram::addr::BossForcedPad) = kPadDown;
    enter(Phase::Pose);
}

void FinalBoss::pose() const {
    stop_player_in_pose();
    wram::u16(kStageWaitTimer) = 0;
    wram::u16(kStageWaitTimerHigh) = 0;
    wram::u16(wram::addr::BossForcedPad) = kPadNone;
    enter(Phase::Brighten);
}

void FinalBoss::brighten() const {
    wram::u16(kPlayerSceneFrame) = wram::u16(kPlayerFrame);
    wram::u16(kStageWaitTimer) = 0;
    anchor();
    if (scene_timer() == kFadeInAt) fade_in_colours();
    if (--scene_timer() != 0) return;
    scene_timer() = kHoldFrames;
    enter(Phase::Hold);
}

void FinalBoss::hold() const {
    wram::u16(kStageWaitTimer) = 0;
    anchor();
    if (--scene_timer() != 0) return;
    scene_timer() = kDescendFrames;
    wram::u16(kStageWaitTimer) = kStageWaitRuns;
    enter(Phase::Descend);
}

void FinalBoss::descend() const {
    wram::u16(wram::addr::PlayerCutsceneLock) = 0xFFFF;
    wram::u16(wram::addr::BossForcedPad) = kPadNone;
    anchor();
    if (--scene_timer() != 0) return;
    wram::u16(wram::addr::BossForcedPad) = kPadDown;
    enter(Phase::Burst);
}

void FinalBoss::burst() const {
    stop_player_in_pose();
    wram::u16(kStageWaitTimer) = 0;
    wram::u16(kStageWaitTimerHigh) = 0;
    anchor();
    for (int i = 0; i < 2; ++i) {
        Child blast = spawn_child(rom(kBurstBlastChild));
        wram::u16(blast.record + kSplitTimerField) = kBurstBlastFrames;
        wram::u16(blast.record + kExplosionCallbackField) = kBurstExplosionArea;
        wram::u8(blast.record + kExplosionCallbackField + 2) = kBank;
    }
    scene_timer() = kBurstFrames;
    enter(Phase::Vanish);
}

// It blinks out; then form 2's music starts and its colours are set.
void FinalBoss::vanish_form1() const {
    wram::u16(kStageWaitTimer) = 0;
    if (scene_timer() < kVanishBlinkBelow && !(scene_timer() & 1)) x() ^= kFlickerOffX;
    anchor();
    if (--scene_timer() != 0) return;
    sound::upload_music_pack(kForm2MusicPack);
    sound::send_raw(kForm2MusicStart);
    scene_timer() = kReformFrames;
    hit_points() = kForm2HitPoints;
    scene_step() = 0;
    scene_delay() = 0;
    copy_colours(0x7E0000 | kForm2Colours.to, kForm2Colours.from);
    enter(Phase::Reform);
}

void FinalBoss::anchor_form2() const { anchor_sprites(kForm2Anchor, kForm2Anchor); }

void FinalBoss::fight_resumes() const {
    wram::u8(wram::addr::Player1 + player::off::Hearts) = wram::u8(wram::addr::BossSavedHearts);
    wram::u16(wram::addr::BossP1Invuln) = 0;
}

// Form 2 flickers in while the player is still frozen; flames on it are sensed (a bomb on a sense
// point is eaten), the hit does not count.
void FinalBoss::reform() const {
    wram::u16(kStageWaitTimer) = 0;
    animate_scene(rom(kForm2Scene), kFinalSceneWords);
    if (scene_timer() >= kForm2AppearBlinkFrom && !(scene_timer() & 1)) x() ^= kFlickerOffX;
    anchor_form2();
    sense_flames(rom(kForm2SenseList));
    if (--scene_timer() != 0) return;
    wram::u16(kStageWaitTimer) = kStageWaitRuns;
    scene_timer() = 1;
    fight_resumes();
    wram::u16(wram::addr::PlayerCutsceneLock) = 0;
    enter(Phase::Fly);
}

// Every 16 frames it aims at its waypoint (the player's position stands in for it while the angle
// and the box are worked out); within the box of the waypoint it picks another at random.
void FinalBoss::aim() const {
    uint32_t point = rom(kWaypoints) + uint16_t((waypoint() & 0xF) * 4);
    uint16_t player_x = wram::u16(kPlayerX), player_y = wram::u16(kPlayerY);
    wram::u16(kPlayerX) = wram::rom16(point);
    wram::u16(kPlayerY) = wram::rom16(point + 2);
    if (box_has_player(kWaypointBox)) waypoint() = scene_random::next() & 0xF;
    heading() = uint8_t(direction_to_player());
    wram::u16(kPlayerY) = player_y;
    wram::u16(kPlayerX) = player_x;
}

// It flies along its heading (faster as it loses hit points). Flames are sensed but forgotten:
// only a thrown bomb hurts it.
void FinalBoss::fly() const {
    if (!(wram::u16(wram::addr::BossFrameCount) & kAimEvery)) aim();
    uint16_t speeds = hit_points() < kForm2FasterBelow ? kForm2Speeds[2]
                      : hit_points() < kForm2FastBelow ? kForm2Speeds[1] : kForm2Speeds[0];
    uint32_t speed = rom(speeds) + uint16_t((heading() & 0xF) * 4);
    move_horizontally(wram::rom16(speed));
    move_vertically(wram::rom16(speed + 2));
    animate_scene(rom(kForm2Scene), kFinalSceneWords);
    anchor_form2();
    sense_flames(rom(kForm2SenseList));
    touch_player(rom(kForm2Box));
    hit() = 0;
    sense_thrown_bombs(rom(kForm2ThrownBombBox));
    if (!hit()) return;
    save_state();
    enter(Phase::Hurt);
}

void FinalBoss::hurt() const {
    anchor_form2();
    hurt_tick({rom(kForm2HurtFlashTable), rom(kForm2HurtFlashRepeat)});
    touch_player(rom(kForm2Box));
    keep_alive_while_player_dies();
    if (!hit_points()) {
        start_dying();
        return;
    }
    if (hurt_timer() | hit()) return;
    restore_state();
}

void FinalBoss::start_dying() const {
    begin_dying(kForm2ExplosionArea, kForm2DeathFrames);
    enter(Phase::Dying);
}

void FinalBoss::dying() const {
    dying_blink(kForm2BlinkBelow);
    anchor_form2();
    if (--countdown() != 0) return;
    add_score(kFinalDeathScore);
    BossEngine::clear_picture();
    sound::send_volume();
    x() = kOffScreenX;
    countdown() = kSilenceFrames;
    enter(Phase::Silence);
}

void FinalBoss::silence() const {
    if (--countdown() != 0) return;
    countdown() = kEscapeFrames;
    blast_timer() = (scene_random::next() & kBlastsMask) + kBlastsMin;
    enter(Phase::Escape);
}

// A direction at random, but not into the edge of the arena the player is near (the first edge
// found, in the order left, right, top, bottom); a refused pick takes the next one of the table.
void FinalBoss::pick_run_direction() const {
    uint16_t pick = scene_random::next();
    for (;;) {
        run_direction() = wram::rom16(rom(kRunDirections) + uint16_t((pick & 7) * 2));
        uint16_t px = wram::u16(kPlayerX), py = wram::u16(kPlayerY);
        uint16_t refused;
        if (px < kArenaNear) refused = kRunLeft;
        else if (px >= kArenaFar) refused = kRunRight;
        else if (py < kArenaNear) refused = kRunUp;
        else if (py >= kArenaFar) refused = kRunDown;
        else return;
        if (run_direction() != refused) return;
        ++pick;
    }
}

// Two sparks of the death blast at random spots of the arena (the random generator is run on a few
// times first); sometimes with a crackle.
void FinalBoss::scatter_blasts() const {
    for (uint16_t n = (wram::u16(wram::addr::BossFrameCount) & 3) + 1; n; --n) scene_random::next();
    blast_timer() = (scene_random::next() & kBlastsMask) + kBlastsMin;
    if (blast_timer() & kBlastsCrackle) sound::play(sound::Effect::BlastCrackle);
    Child left = insert_child(rom(kEscapeSpark), kEscapeSparkPriority);
    wram::u16(left.record + 0x11) = uint16_t(((scene_random::next() & 0x3F) - 0x20) & 0xFF);
    wram::u16(left.record + 0x14) = scene_random::next() & 0xFF;
    wram::u8(left.record + 0x1E) = kEscapeSparkLayer;
    Child right = insert_child(rom(kEscapeSpark), kEscapeSparkPriority);
    wram::u16(right.record + 0x11) = scene_random::next() & 0xFF;
    uint16_t y = uint16_t(((scene_random::next() & 0x7F) - 0x40) & 0xFF);
    if (y >= 0x80) y -= 0x40;
    wram::u16(right.record + 0x14) = uint16_t(y + 0x30);
    wram::u8(right.record + 0x1E) = kEscapeSparkLayer;
}

// The player runs about (a new direction every 8-23 frames), blasts go off; at the end the colours
// fade and the stage is won.
void FinalBoss::escape() const {
    if (run_timer()) {
        --run_timer();
    } else {
        run_timer() = (scene_random::next() & kRunFramesMask) + kRunFramesMin;
        pick_run_direction();
    }
    wram::u16(wram::addr::BossForcedPad) = run_direction() | kPadNone;
    if (--blast_timer() == 0) scatter_blasts();
    if (countdown() == kEscapeFadeAt) fade_out_colours();
    if (--countdown() != 0) return;
    end_stage();
    enter(Phase::Over);
}
