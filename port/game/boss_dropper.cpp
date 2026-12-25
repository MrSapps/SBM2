// The 2-8 boss and what it throws: see boss_dropper.hpp.
#include "boss_dropper.hpp"

#include "bombs.hpp"
#include "boss.hpp"
#include "boss_shared.hpp"
#include "player.hpp"
#include "scene_random.hpp"
#include "sound.hpp"
#include "stage.hpp"
#include "tiles.hpp"
#include "wram.hpp"

extern "C" {
#include "hook.h"
}

namespace {
using namespace boss_shared;

constexpr uint16_t kDropperState[] = {0xAB9C, 0xABC4, 0xAC45, 0xAE84, 0xAF1D, 0xAF89};
constexpr uint16_t kDropperBox = 0xAC3D;        // contact with the player
constexpr uint16_t kDropperBombBox = 0x97C8;    // thrown bombs that hit the head
constexpr uint16_t kDropperExplosionArea = 0xA8D3;
constexpr uint16_t kDropperHurtFlashTable = 0xA7D1, kDropperHurtFlashRepeat = 0xA7DD;
constexpr uint16_t kDropperFlashChild = 0xAFA3;
constexpr uint16_t kDropperHitPoints = 0x0A, kDropperIntroFrames = 0x0100;
constexpr uint16_t kDropperDeathBlinkBelow = 0x80, kDropperFadeFrames = 0x220;
constexpr uint16_t kDropperTravelFrames = 0x80;
constexpr uint16_t kDropperFaceChild = 0xB30B;
// Where the head may settle: 16 pairs of x, y (the original picks one with a random number & $3C).
constexpr uint16_t kDropperSpots = 0xAD87, kDropperSpotMask = 0x3C;
// The picture animation of its mouth: records of 6 bytes (a map in a 24-bit pointer, the frames
// it stays, a pad byte); the table the map's bytes are looked up in.
constexpr uint16_t kMouthScript = 0xADCB;
constexpr uint32_t kMouthMapWords = 0xCAEFF6;
constexpr uint16_t kMouthThrowDelay = 6;        // records with this delay throw a bomb (steps 1, 5, 9 and 13)
constexpr uint16_t kMouthDone = 0x8000;         // a delay from this on: the animation is over
// The four bombs: at the mouth's step, the offset of the bomb from the head, a flag the bomb
// takes along (which of the cells round the player it picks).
struct BombThrow { uint16_t step; int16_t dx, dy; uint16_t pick; };
constexpr BombThrow kBombThrows[] = {{1, -0x20, -0x20, 0}, {5, 0x20, 0, 0x10}, {9, 0x20, -0x20, 0}, {13, -0x20, 0, 0}};
constexpr uint8_t kDroppedBombPriority = 0x60;
constexpr uint16_t kDroppedBombWaitBase = 0x80;
// The bomb that was thrown.
constexpr uint16_t kBombStates[] = {0xB034, 0xB078, 0xB0A9, 0xB0D5, 0xB189};
constexpr uint16_t kBombLaunchPuff = 0xB286, kBombMarker = 0xB2BC;
constexpr uint16_t kBombScripts[] = {0xC7F7, 0xC7FC, 0xC809};   // rising, climbing out of sight, falling
constexpr uint8_t kBombLayer = 0x08, kBombSheet = 0x10;
constexpr uint16_t kRiseSpeed = 0xFF00, kClimbSpeed = 0xFC00, kFallSpeed = 0x0200;   // 8.8 fixed
// The cells it may come down on: offsets from the player (x, y), 4 pairs of words; the choice is
// random or the one the head says.
constexpr uint16_t kLandingOffsets = 0xB175, kLandingRandomMask = 0x000C;
constexpr uint16_t kLandingCellMask = 0xFFF0;
constexpr uint16_t kMarkerDrop = 8;             // the marker sits a little below the cell's top
// The things round it.
constexpr uint16_t kPuffStates[] = {0xB286, 0xB2B1};
constexpr uint16_t kMarkerStates[] = {0xB2BC, 0xB2F1};
constexpr uint16_t kFaceStates[] = {0xB30B, 0xB336};
constexpr uint8_t kPuffLayer = 0x04, kPuffSheet = 0x12, kFaceLayer = 0x06, kFaceSheet = 0x14;
constexpr uint16_t kPuffScript = 0xC89E, kMarkerScript = 0xC8CB, kFaceScript = 0xC8E1;
// The tile blocks of the head's setup, where each upload returns to, the colours and the map.
constexpr Colours kDropperSetupColours[] = {{0xC797E6, 0x2460}};
constexpr Colours kDropperSceneColours[] = {{0xC9FBC2, 0x2560}, {0xC1F63C, 0x2580}, {0xCAE494, 0x25A0},
                                            {0xCAE454, 0x25E0}, {0xC1F63C, 0x25C0}};
constexpr uint32_t kDropperSceneMap = 0xCAE976;
constexpr TileBlock kDropperTileUploads[BombDropper::kTileBlocks] = {
    {0xCA911C, 0x7000}, {0xCA94AE, 0x7200}, {0xCA9840, 0x7400},
    {0xC4F4C3, 0x7E00}, {0xCAD2F3, 0x6C00}, {0xCAD6F5, 0x6E00}};
constexpr uint32_t kDropperUploadReturn[BombDropper::kTileBlocks] = {0xCCAAF1, 0xCCAB09, 0xCCAB21, 0xCCAB39, 0xCCAB51, 0xCCAB69};
}  // namespace

void BombDropper::enter(Phase p) const { set_state_address(kDropperState[uint8_t(p)]); }

uint32_t BombDropper::upload_return(unsigned i) { return kDropperUploadReturn[i]; }

void BombDropper::prepare() const {
    wram::u16(wram::addr::PlayerCutsceneLock) = 0xFFFF;
    x() = kSunFirstPosition[0];
    y() = kSunFirstPosition[1];
    for (const Colours &c : kDropperSetupColours) copy_colours(0x7E0000 | c.to, c.from);
    expand_scene_map(kDropperSceneMap, kMouthMapWords, kSceneBuffer);
    anchor_sprites();
    for (const Colours &c : kDropperSceneColours) copy_colours(0x7E0000 | c.to, c.from);
}

void BombDropper::queue_tile_block(unsigned i) const {
    wram::u16(0x6D) = uint16_t(kDropperTileUploads[i].from);
    wram::u8(0x6F) = uint8_t(kDropperTileUploads[i].from >> 16);
    wram::u16(0x73) = kDropperTileUploads[i].video;
}

Boss::Child BombDropper::begin() const {
    Child face = spawn_child(rom(kDropperFaceChild));
    hit_points() = kDropperHitPoints;
    travel_timer() = kDropperIntroFrames;
    speed_x() = 0;
    speed_y() = 0;
    u16(0x36) = 0;
    u16(0x32) = 0;
    enter(Phase::Intro);
    return face;
}

void BombDropper::intro() const {
    anchor_sprites();
    if (travel_timer() >= kIntroFlickerAbove) x() ^= kFlickerX;
    if (--travel_timer() != 0) return;
    wram::u16(wram::addr::PlayerCutsceneLock) = 0;
    pick_spot();
}

// Picks one of the spots at random (not the one it is at) and sets off for it: the speed is
// worked out so that it arrives after `kDropperTravelFrames`.
void BombDropper::pick_spot() const {
    for (;;) {
        uint32_t spot = rom(kDropperSpots) + (scene_random::next() & kDropperSpotMask);
        speed_x() = uint16_t((wram::rom16(spot) - x()) * 2);
        speed_y() = uint16_t((wram::rom16(spot + 2) - y()) * 2);
        if (speed_x() | speed_y()) break;
    }
    travel_timer() = kDropperTravelFrames;
    enter(Phase::Travel);
}

// What the head does every frame it is not hurt: draw offsets, thrown bombs, flames, the player
// touching it. True when it was hit.
bool BombDropper::checks() const {
    sense_thrown_bombs(rom(kDropperBombBox));
    sense_flames(rom(kFlameSenseList));
    touch_player(rom(kDropperBox));
    return hit() != 0;
}

void BombDropper::travel() const {
    if (travel_timer()) {
        --travel_timer();
        move_horizontally(speed_x());
        move_vertically(speed_y());
    }
    anchor_sprites();
    if (checks()) {
        save_state();
        enter(Phase::Hurt);
        return;
    }
    if (travel_timer()) return;
    u16(0x36) = kDroppedBombWaitBase;
    scene_step() = 0;
    scene_delay() = 0;
    enter(Phase::Drop);
}

void BombDropper::animate_mouth() const { animate_scene(rom(kMouthScript), kMouthMapWords); }

void BombDropper::drop() const {
    animate_mouth();
    anchor_sprites();
    if (checks()) {
        save_state();
        enter(Phase::Hurt);
        return;
    }
    if (scene_delay() == kMouthThrowDelay) throw_bomb();
    if (scene_delay() >= kMouthDone) pick_spot();
}

// A bomb leaves the head at four of the frames of the mouth animation, to the corner or side
// the step stands for; it takes along how long it waits (by the step) and which cell it picks.
void BombDropper::throw_bomb() const {
    for (const BombThrow &t : kBombThrows) {
        if (scene_step() != t.step) continue;
        Child bomb = insert_child(rom(kBombStates[uint8_t(DroppedBomb::Phase::Launch)]), kDroppedBombPriority);
        wram::u16(bomb.record + 0x11) = uint16_t(t.dx + wram::u16(kBossController + 0x11));
        wram::u16(bomb.record + 0x14) = uint16_t(t.dy + wram::u16(kBossController + 0x14));
        wram::u16(bomb.record + 0x38) = t.pick;
        wram::u16(bomb.record + 0x36) = uint16_t(scene_step() << 4);
        return;
    }
}

void BombDropper::hurt() const {
    anchor_sprites();
    hurt_tick({rom(kDropperHurtFlashTable), rom(kDropperHurtFlashRepeat)});
    touch_player(rom(kDropperBox));
    keep_alive_while_player_dies();
    if (hit_points()) {
        if (!hurt_timer()) restore_state();
        return;
    }
    begin_dying(kDropperExplosionArea, kBlastFrames);
    enter(Phase::Dying);
}

void BombDropper::dying() const {
    dying_blink(kDropperDeathBlinkBelow);
    anchor_sprites();
    if (--countdown() != 0) return;
    vanish(kDropperFlashChild, kDropperFadeFrames);
    enter(Phase::Fading);
}

void BombDropper::fading() const {
    if (--countdown() != 0) return;
    end_stage();
}

void DroppedBomb::enter(Phase p) const { set_state_address(kBombStates[uint8_t(p)]); }

void DroppedBomb::launch() const {
    sound::play(sound::Effect::BossBombLaunch);
    spawn_child(rom(kBombLaunchPuff));
    set_sprites(kBombLayer, kBombSheet);
    start_animation(kBombScripts[0]);
    enter(Phase::Rise);
}

void DroppedBomb::rise() const {
    move_vertically(kRiseSpeed);
    if (!draw()) return;
    start_animation(kBombScripts[1]);
    enter(Phase::Climb);
}

// Out of sight above the screen it waits (the head says how long beyond a minimum).
void DroppedBomb::climb() const {
    move_vertically(kClimbSpeed);
    draw();
    if (int16_t(y()) >= 0) return;
    fall_timer() = uint16_t(kDroppedBombWaitBase + wait_extra());
    enter(Phase::Wait);
}

void DroppedBomb::wait() const {
    if (--fall_timer() != 0) return;
    pick_cell();
}

// Picks a cell round the player (the one the head said, or a random one of the four) and goes
// down there from the top of the screen; if the cell is not free the next offset is tried.
void DroppedBomb::pick_cell() const {
    tries() = 0;
    uint16_t pick = offset_pick() ? offset_pick() : uint16_t(scene_random::next() & kLandingRandomMask);
    for (;;) {
        uint32_t offsets = rom(kLandingOffsets) + pick;
        x() = uint16_t(wram::rom16(offsets) + wram::u16(wram::addr::Player1 + kObjectX)) & kLandingCellMask;
        y() = uint16_t(wram::rom16(offsets + 2) + wram::u16(wram::addr::Player1 + kObjectY)) & kLandingCellMask;
        uint16_t tile = wram::tile(stage::Map::cell_at(uint16_t(x()), uint16_t(y())));
        if (tile == tile::Flame || tile == 0) break;
        pick = tries();
        ++tries();
    }
    Child marker = spawn_child(rom(kBombMarker));
    fall_timer() = uint16_t(y() >> 1);
    y() = 0;
    start_animation(kBombScripts[2]);
    wram::u16(marker.record + 0x34) = fall_timer();
    enter(Phase::Fall);
}

void DroppedBomb::fall() const {
    move_vertically(kFallSpeed);
    draw();
    if (int16_t(--fall_timer()) >= 0) return;
    land();
}

// It lands: a bomb of the player the record belongs to is put on the cell, about to go off.
void DroppedBomb::land() const {
    player::Player owner(u16(0x2A));
    uint16_t cell = stage::Map::cell_at(uint16_t(x()), uint16_t(y()));
    uint16_t gfx = stage::Map::gfx_index_at(uint16_t(x()), uint16_t(y()));
    set_off_put_down_bomb(owner, put_down_bomb(owner, cell, gfx));
    remove();
}

void DropMarker::enter(Phase p) const { set_state_address(kMarkerStates[uint8_t(p)]); }

void DropMarker::appear() const {
    y() += kMarkerDrop;
    set_sprites(kPuffLayer, kPuffSheet);
    start_animation(kMarkerScript);
    enter(Phase::Blink);
}

// Drawn on every other frame; it is gone when the bomb has landed (the countdown the bomb gave).
void DropMarker::blink() const {
    if (!(wram::u16(kBossFrameCount) & 1)) draw();
    if (int16_t(--u16(0x34)) < 0) remove();
}

void LaunchPuff::enter(Phase p) const { set_state_address(kPuffStates[uint8_t(p)]); }

void LaunchPuff::appear() const {
    set_sprites(kPuffLayer, kPuffSheet);
    start_animation(kPuffScript);
    enter(Phase::Burn);
}

void LaunchPuff::burn() const {
    if (draw()) remove();
}

void DropperFace::enter(Phase p) const { set_state_address(kFaceStates[uint8_t(p)]); }

void DropperFace::appear() const {
    set_sprites(kFaceLayer, kFaceSheet);
    start_animation(kFaceScript);
    enter(Phase::Follow);
}

void DropperFace::follow() const {
    follow_controller();
    draw();
}
