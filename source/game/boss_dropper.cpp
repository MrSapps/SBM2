// The 2-8 boss and what it throws: see boss_dropper.hpp.
#include "boss_dropper.hpp"
#include "palette.hpp"

#include "bombs.hpp"
#include "boss.hpp"
#include "boss_blast.hpp"
#include "boss_shared.hpp"
#include "player.hpp"
#include "scene_random.hpp"
#include "sound.hpp"
#include "stage.hpp"
#include "tiles.hpp"
#include "cells.hpp"
#include "data.hpp"

namespace {
using namespace boss_shared;

constexpr data::Ref kDropperBox = data::Name::BossDropperBox;        // contact with the player
constexpr data::Ref kDropperBombBox = data::Name::BossDropperBombBox;    // thrown bombs that hit the head
constexpr data::Ref kDropperExplosionArea = data::Name::BossDropperExplosionArea;
constexpr data::Ref kDropperHurtFlashTable = data::Name::BossDropperHurtFlashTable, kDropperHurtFlashRepeat = data::Name::BossDropperHurtFlashRepeat;
constexpr DeathFlashLook kDropperFlashLook = {0x0A, 0x1E, data::Name::BossDropperFlashScript1, data::Name::BossDropperFlashScript2, true};
constexpr uint16_t kDropperHitPoints = 0x0A, kDropperIntroFrames = 0x0100;
constexpr uint16_t kDropperDeathBlinkBelow = 0x80, kDropperFadeFrames = 0x220;
constexpr uint16_t kDropperTravelFrames = 0x80;
// Where the head may settle: 16 pairs of x, y (the original picks one with a random number & 0x3C).
constexpr data::Ref kDropperSpots = data::Name::BossDropperSpots;
constexpr uint16_t kDropperSpotMask = 0x3C;
// The picture animation of its mouth: records of 6 bytes (a map in a 24-bit pointer, the frames
// it stays, a pad byte); the table the map's bytes are looked up in.
constexpr data::Ref kMouthScript = data::Name::BossDropperMouthScript;
constexpr data::Ref kMouthMapWords = data::Name::BossDropperMouthMapWords;
constexpr uint16_t kMouthThrowDelay = 6;        // records with this delay throw a bomb (steps 1, 5, 9 and 13)
constexpr uint16_t kMouthDone = 0x8000;         // a delay from this on: the animation is over
// The four bombs: at the mouth's step, the offset of the bomb from the head, a flag the bomb
// takes along (which of the cells round the player it picks).
struct BombThrow { uint16_t step; int16_t dx, dy; uint16_t pick; };
constexpr BombThrow kBombThrows[] = {{1, -0x20, -0x20, 0}, {5, 0x20, 0, 0x10}, {9, 0x20, -0x20, 0}, {13, -0x20, 0, 0}};
constexpr uint8_t kDroppedBombPriority = 0x60;
constexpr uint16_t kDroppedBombWaitBase = 0x80;
// The bomb that was thrown.
constexpr data::Ref kBombScripts[] = {data::Name::BossDropperBombScript1, data::Name::BossDropperBombScript2, data::Name::BossDropperBombScript3};   // rising, climbing out of sight, falling
constexpr uint8_t kBombLayer = 0x08, kBombSheet = 0x10;
constexpr uint16_t kRiseSpeed = 0xFF00, kClimbSpeed = 0xFC00, kFallSpeed = 0x0200;   // 8.8 fixed
// The cells it may come down on: offsets from the player (x, y), 4 pairs of words; the choice is
// random or the one the head says.
constexpr data::Ref kLandingOffsets = data::Name::BossDropperLandingOffsets;
constexpr uint16_t kLandingRandomMask = 0x000C;
constexpr uint16_t kLandingCellMask = 0xFFF0;
constexpr uint16_t kMarkerDrop = 8;             // the marker sits a little below the cell's top
// The things round it.
constexpr uint8_t kPuffLayer = 0x04, kPuffSheet = 0x12, kFaceLayer = 0x06, kFaceSheet = 0x14;
constexpr data::Ref kPuffScript = data::Name::BossDropperPuffScript, kMarkerScript = data::Name::BossDropperMarkerScript, kFaceScript = data::Name::BossDropperFaceScript;
// The tile blocks of the head's setup, where each upload returns to, the colours and the map.
constexpr Colours kDropperSetupColours[] = {{data::Name::BossDropperSetupColours, 2}};
constexpr Colours kDropperSceneColours[] = {{data::Name::BossDropperColours1, 10}, {data::Name::BossDropperColours2, 11}, {data::Name::BossDropperColours3, 12},
                                            {data::Name::BossBlastColours, 14}, {data::Name::BossDropperColours2, 13}};
constexpr data::Ref kDropperSceneMap = data::Name::BossDropperSceneMap;
constexpr TileBlock kDropperTileUploads[BombDropper::kTileBlocks] = {
    {data::Name::BossDropperTiles1, 0x7000}, {data::Name::BossDropperTiles2, 0x7200}, {data::Name::BossDropperTiles3, 0x7400},
    {data::Name::BossDropperTiles4, 0x7E00}, {data::Name::BossBlastTilesUpper, 0x6C00}, {data::Name::BossBlastTilesLower, 0x6E00}};
}  // namespace

void BombDropper::prepare() const {
    g_state->player.held = 0xFFFF;
    r_->x = kSunFirstPosition[0];
    r_->y = kSunFirstPosition[1];
    for (const Colours &c : kDropperSetupColours) core::Palette::set_row(c.row, c.from);
    expand_scene_map(kDropperSceneMap, kMouthMapWords);
    anchor_sprites();
    for (const Colours &c : kDropperSceneColours) core::Palette::set_row(c.row, c.from);
}

boss_shared::TileBlock BombDropper::tile_block(unsigned i) { return kDropperTileUploads[i]; }

void BombDropper::begin() const {
    spawn_child(state<&DropperFace::appear>);
    r_->hit_points = kDropperHitPoints;
    r_->travel_timer = kDropperIntroFrames;
    r_->speed_x = 0;
    r_->speed_y = 0;
    enter(state<&BombDropper::intro>);
}

void BombDropper::intro() const {
    anchor_sprites();
    if (r_->travel_timer >= kIntroFlickerAbove) r_->x ^= kFlickerX;
    if (--r_->travel_timer != 0) return;
    g_state->player.held = 0;
    pick_spot();
}

// Picks one of the spots at random (not the one it is at) and sets off for it: the speed is
// worked out so that it arrives after `kDropperTravelFrames`.
void BombDropper::pick_spot() const {
    for (;;) {
        const data::Pair spot = data::pairs(kDropperSpots)[(scene_random::next() & kDropperSpotMask) / 4];
        r_->speed_x = uint16_t((spot.x - r_->x) * 2);
        r_->speed_y = uint16_t((spot.y - r_->y) * 2);
        if (r_->speed_x | r_->speed_y) break;
    }
    r_->travel_timer = kDropperTravelFrames;
    enter(state<&BombDropper::travel>);
}

// What the head does every frame it is not hurt: draw offsets, thrown bombs, flames, the player
// touching it. True when it was hit.
bool BombDropper::checks() const {
    sense_thrown_bombs(kDropperBombBox);
    sense_flames(kFlameSenseList);
    touch_player(kDropperBox);
    return r_->hit != 0;
}

void BombDropper::travel() const {
    if (r_->travel_timer) {
        --r_->travel_timer;
        move_horizontally(r_->speed_x);
        move_vertically(r_->speed_y);
    }
    anchor_sprites();
    if (checks()) {
        save_state();
        enter(state<&BombDropper::hurt>);
        return;
    }
    if (r_->travel_timer) return;
    r_->scene_step = 0;
    r_->scene_delay = 0;
    enter(state<&BombDropper::drop>);
}

void BombDropper::animate_mouth() const { animate_scene(kMouthScript, kMouthMapWords); }

void BombDropper::drop() const {
    animate_mouth();
    anchor_sprites();
    if (checks()) {
        save_state();
        enter(state<&BombDropper::hurt>);
        return;
    }
    if (r_->scene_delay == kMouthThrowDelay) throw_bomb();
    if (r_->scene_delay >= kMouthDone) pick_spot();
}

// A bomb leaves the head at four of the frames of the mouth animation, to the corner or side
// the step stands for; it takes along how long it waits (by the step) and which cell it picks.
void BombDropper::throw_bomb() const {
    for (const BombThrow &t : kBombThrows) {
        if (r_->scene_step != t.step) continue;
        BossRecord &bomb = insert_child(state<&DroppedBomb::launch>, kDroppedBombPriority);
        bomb.x = uint16_t(t.dx + Boss(kBossController)->x);
        bomb.y = uint16_t(t.dy + Boss(kBossController)->y);
        bomb.offset_pick = t.pick;
        bomb.wait_extra = uint16_t(r_->scene_step << 4);
        return;
    }
}

void BombDropper::hurt() const {
    anchor_sprites();
    hurt_tick({kDropperHurtFlashTable, kDropperHurtFlashRepeat});
    touch_player(kDropperBox);
    keep_alive_while_player_dies();
    if (r_->hit_points) {
        if (!r_->hurt_timer) restore_state();
        return;
    }
    begin_dying(kDropperExplosionArea, kBlastFrames);
    enter(state<&BombDropper::dying>);
}

void BombDropper::dying() const {
    dying_blink(kDropperDeathBlinkBelow);
    anchor_sprites();
    if (--r_->countdown != 0) return;
    vanish(kDropperFlashLook, kDropperFadeFrames);
    enter(state<&BombDropper::fading>);
}

void BombDropper::fading() const {
    if (--r_->countdown != 0) return;
    end_stage();
}

void DroppedBomb::launch() const {
    sound::play(sound::Effect::BossBombLaunch);
    spawn_child(state<&LaunchPuff::appear>);
    set_sprites(kBombLayer, kBombSheet);
    start_animation(kBombScripts[0]);
    enter(state<&DroppedBomb::rise>);
}

void DroppedBomb::rise() const {
    move_vertically(kRiseSpeed);
    if (!draw()) return;
    start_animation(kBombScripts[1]);
    enter(state<&DroppedBomb::climb>);
}

// Out of sight above the screen it waits (the head says how long beyond a minimum).
void DroppedBomb::climb() const {
    move_vertically(kClimbSpeed);
    draw();
    if (int16_t(r_->y) >= 0) return;
    r_->fall_timer = uint16_t(kDroppedBombWaitBase + r_->wait_extra);
    enter(state<&DroppedBomb::wait>);
}

void DroppedBomb::wait() const {
    if (--r_->fall_timer != 0) return;
    pick_cell();
}

// Picks a cell round the player (the one the head said, or a random one of the four) and goes
// down there from the top of the screen; if the cell is not free the next offset is tried.
void DroppedBomb::pick_cell() const {
    r_->tries = 0;
    uint16_t pick = r_->offset_pick ? r_->offset_pick : uint16_t(scene_random::next() & kLandingRandomMask);
    for (;;) {
        // (`pick` counts bytes, and the next tries go on by one: as in the original, they read across the pairs.)
        const data::Pair offset = data::pair(kLandingOffsets + pick);
        r_->x = uint16_t(offset.x + g_state->objects.records[0].x) & kLandingCellMask;
        r_->y = uint16_t(offset.y + g_state->objects.records[0].y) & kLandingCellMask;
        uint16_t tile = cells::tile(stage::Map::cell_at(r_->x, r_->y));
        if (tile == tile::Flame || tile == 0) break;
        pick = r_->tries;
        ++r_->tries;
    }
    BossRecord &marker = spawn_child(state<&DropMarker::appear>);
    r_->fall_timer = uint16_t(r_->y >> 1);
    r_->y = 0;
    start_animation(kBombScripts[2]);
    marker.timer = r_->fall_timer;
    enter(state<&DroppedBomb::fall>);
}

void DroppedBomb::fall() const {
    move_vertically(kFallSpeed);
    draw();
    if (int16_t(--r_->fall_timer) >= 0) return;
    land();
}

// It lands: a bomb is put on the cell, about to go off.
void DroppedBomb::land() const {
    uint16_t cell = stage::Map::cell_at(r_->x, r_->y);
    uint16_t gfx = stage::Map::gfx_index_at(r_->x, r_->y);
    set_off_put_down_bomb(put_down_bomb(cell, gfx));
    remove();
}

void DropMarker::appear() const {
    r_->y += kMarkerDrop;
    set_sprites(kPuffLayer, kPuffSheet);
    start_animation(kMarkerScript);
    enter(state<&DropMarker::blink>);
}

// Drawn on every other frame; it is gone when the bomb has landed (the countdown the bomb gave).
void DropMarker::blink() const {
    if (!(g_state->boss.frames & 1)) draw();
    if (int16_t(--r_->timer) < 0) remove();
}

void LaunchPuff::appear() const {
    set_sprites(kPuffLayer, kPuffSheet);
    start_animation(kPuffScript);
    enter(state<&LaunchPuff::burn>);
}

void LaunchPuff::burn() const {
    if (draw()) remove();
}

void DropperFace::appear() const {
    set_sprites(kFaceLayer, kFaceSheet);
    start_animation(kFaceScript);
    enter(state<&DropperFace::follow>);
}

void DropperFace::follow() const {
    follow_controller();
    draw();
}
