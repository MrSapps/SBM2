// The 4-8 robot: see boss_robot.hpp.
#include "boss_robot.hpp"

#include "bombs.hpp"
#include "boss.hpp"
#include "boss_blast.hpp"
#include "boss_engine.hpp"
#include "boss_shared.hpp"
#include "player.hpp"
#include "sound.hpp"
#include "stage.hpp"
#include "tiles.hpp"
#include "wram.hpp"

extern "C" {
#include "hook.h"
}

namespace {
using namespace boss_shared;

constexpr uint16_t kRobotState[] = {0xBFD0, 0xC019, 0xC050, 0xC38B, 0xC3F5};
constexpr uint16_t kRobotBombStates[] = {0xC554, 0xC596};
constexpr uint16_t kRobotHurtFlashTable = 0xA831, kRobotHurtFlashRepeat = 0xA83D;
constexpr uint16_t kRobotBox = 0xC339;           // contact with the player
constexpr uint16_t kRobotSightBox = 0xC498;      // the player this near: a bomb is put down
constexpr uint16_t kRobotThrownBombBox = 0x97D8; // thrown bombs that hit it
constexpr uint16_t kRobotExplosionArea = 0xA8E3;
constexpr uint16_t kRobotHitPoints = 8, kRobotFirstPosition[2] = {0x180, 0x68};
constexpr uint8_t kRobotLayer = 0x04, kRobotSheet = 0x10;
constexpr uint16_t kRobotScript = 0xCCC9;        // (bank $CA)
constexpr uint16_t kRobotArrival = 0x100, kRobotFlickerFrom = 0xC0, kRobotFlickerX = 0x100;
constexpr uint16_t kRobotFirstDirection = 2, kRobotStepFrames = 0x2A;
constexpr uint16_t kRobotBombWait = 0x80, kRobotBombFuse = 0x80, kRobotBombMemory = 0x180;
constexpr uint16_t kRobotBlastFrames = 0x140, kRobotBlinkBelow = 0x40, kRobotFadeFrames = 0x300;
constexpr uint16_t kRobotDeathScore = 500;       // in hundreds, as C:96AF counts
// What the robot does on the grid: cells are 32 pixels, its centre 8 below the top of its cell;
// the direction is picked from the angle to the player (16 steps of the circle), each direction has
// a walking animation (24-bit script pointers) and a speed (x, y words, 8.8 fixed point).
constexpr uint16_t kGridMask = 0xFFE0, kGridHalf = 0x10, kGridCentre = 0x08;
constexpr uint16_t kRobotDirections = 0xC4FA, kRobotScripts = 0xC4D2, kRobotSpeeds = 0xC4EA;
constexpr uint16_t kRobotStepFrameFirst = 1, kRobotStepFrameSecond = 5;   // the animation frames its feet land on
constexpr uint16_t kRobotBombScript = 0xCDBD;    // (bank $CA)
constexpr uint8_t kRobotBombLayer = 0x08, kRobotBombSheet = 0x1A;
constexpr uint16_t kScorchTile = 0xD6;           // put on the empty cells beside a landed bomb
constexpr uint16_t kRobotBombRange = 1;
constexpr uint32_t kRobotSenseEntry = 0xCCC4B9;   // (the bot watches it like the flame sense at C:A266)
// The arena's setup: five palettes and eleven tile blocks (each upload returns to the next step).
constexpr Colours kRobotSceneColours[] = {{0xC9FC42, 0x2560}, {0xCAE334, 0x2580}, {0xCAE3B4, 0x25A0},
                                          {0xCAE454, 0x25E0}, {0xC1F67C, 0x25C0}};
constexpr TileBlock kRobotTileUploads[RobotArena::kTileBlocks] = {
    {0xCAA298, 0x7000}, {0xCAA69A, 0x7200}, {0xCAAA9C, 0x7400}, {0xCAAE9E, 0x7600}, {0xCAB1F8, 0x7800},
    {0xCAB51A, 0x7A00}, {0xCAB7CC, 0x7C00}, {0xCAD2F3, 0x6C00}, {0xCAD6F5, 0x6E00}, {0xC4F8C5, 0x6800},
    {0xC4FC57, 0x6A00}};
constexpr uint32_t kRobotUploadReturn[RobotArena::kTileBlocks] = {
    0xCCBEC0, 0xCCBED8, 0xCCBEF0, 0xCCBF08, 0xCCBF20, 0xCCBF38, 0xCCBF50, 0xCCBF68, 0xCCBF80, 0xCCBF98, 0xCCBFB0};
}  // namespace

void RobotArena::prepare() const {
    wram::u16(wram::addr::PlayerCutsceneLock) = 0xFFFF;
    BossEngine::clear_picture();
    for (const Colours &c : kRobotSceneColours) copy_colours(0x7E0000 | c.to, c.from);
}

uint32_t RobotArena::upload_return(unsigned i) { return kRobotUploadReturn[i]; }

void RobotArena::queue_tile_block(unsigned i) const {
    wram::u16(0x6D) = uint16_t(kRobotTileUploads[i].from);
    wram::u8(0x6F) = uint8_t(kRobotTileUploads[i].from >> 16);
    wram::u16(0x73) = kRobotTileUploads[i].video;
}

// The robot is a child of this record; the record itself does nothing from now on.
Boss::Child RobotArena::begin() const {
    Child robot = spawn_child(rom(kRobotState[uint8_t(Robot::Phase::Arrive)]));
    set_state_address(kFirstState);
    return robot;
}

void Robot::enter(Phase p) const { set_state_address(kRobotState[uint8_t(p)]); }

void Robot::arrive() const {
    set_sprites(kRobotLayer, kRobotSheet);
    start_animation(kRobotScript);
    x() = kRobotFirstPosition[0];
    y() = kRobotFirstPosition[1];
    direction() = kRobotFirstDirection;
    step_timer() = kRobotStepFrames;
    bomb_wait() = kRobotArrival;
    hit_points() = kRobotHitPoints;
    enter(Phase::Enter);
}

// It flickers in (its x alternates between two places) while the player is frozen.
void Robot::enter_arena() const {
    draw_around_player();
    if (bomb_wait() >= kRobotFlickerFrom) x() ^= kRobotFlickerX;
    if (--bomb_wait() != 0) return;
    bomb_wait() = kRobotBombWait;
    wram::u16(wram::addr::PlayerCutsceneLock) = 0;
    enter(Phase::Walk);
}

// Every `kRobotStepFrames` frames it puts itself on the grid and turns towards the player.
void Robot::step_on_grid() const {
    step_timer() = kRobotStepFrames;
    x() = uint16_t((x() + kGridHalf) & kGridMask);
    y() = uint16_t(((y() + kGridHalf) & kGridMask) + kGridCentre);
    direction() = wram::rom16(rom(kRobotDirections) + 2 * direction_to_player());
    uint32_t script = wram::rom24(rom(kRobotScripts) + 3 * (direction() & 3));
    if (uint16_t(u16(0x08) - 1) != uint16_t(script)) start_animation(uint16_t(script), uint8_t(script >> 16));
}

// It walks one step along its direction, draws, and its feet make a sound on two frames of the
// animation.
void Robot::move_and_draw() const {
    uint32_t speed = rom(kRobotSpeeds) + uint16_t(4 * direction());   // (the index register is 16 bits)
    move_horizontally(wram::rom16(speed));
    move_vertically(wram::rom16(speed + 2));
    uint8_t before = u8(0x0B);
    draw_around_player();
    uint8_t frame = u8(0x0B);
    if (frame != before && (frame == kRobotStepFrameFirst || frame == kRobotStepFrameSecond))
        sound::play(sound::Effect::RobotStep);
}

// C:C4B9  A flame on the cell under its centre hurts it; a bomb there it swallows.
void Robot::sense_flame_under_centre() const {
    hook_observe(kRobotSenseEntry, record());
    sense_flame_at(0, 0);
}

void Robot::walk() const {
    hurt_tick({rom(kRobotHurtFlashTable), rom(kRobotHurtFlashRepeat)});
    if (!step_timer()) step_on_grid();
    move_and_draw();
    --step_timer();
    sense_thrown_bombs(rom(kRobotThrownBombBox));
    sense_flame_under_centre();
    touch_player(rom(kRobotBox));
    keep_alive_while_player_dies();
    if (!hit_points()) {
        begin_death();
        return;
    }
    if (bomb_wait()) {
        --bomb_wait();
        return;
    }
    if (box_has_player(kRobotSightBox)) drop_bomb();
}

// The player is near: a bomb is made on the spot (it is on the map only when its fuse is out), and
// it waits before the next. It remembers where it put the bomb down.
void Robot::drop_bomb() const {
    bomb_wait() = kRobotBombWait;
    spawn_child(rom(kRobotBombStates[uint8_t(RobotBomb::Phase::Arm)]));
    u16(0x3C) = x();
    u16(0x3E) = y();
    u16(0x34) = kRobotBombMemory;
}

void Robot::begin_death() const {
    begin_dying(kRobotExplosionArea, kRobotBlastFrames);
    enter(Phase::Dying);
}

void Robot::dying() const {
    dying_blink(kRobotBlinkBelow);
    draw();
    if (--countdown() != 0) return;
    add_score(kRobotDeathScore);
    Child flash = spawn_child(rom(kRobotFlashLook.states[uint8_t(DeathFlash::Phase::Appear)]));
    sound::send_volume();
    wram::u16(flash.record + 0x11) = rest_x();     // (the white-out starts where the body died)
    countdown() = kRobotFadeFrames;
    enter(Phase::Fading);
}

void Robot::fading() const {
    if (--countdown() != 0) return;
    end_stage();
}

void RobotBomb::enter(Phase p) const { set_state_address(kRobotBombStates[uint8_t(p)]); }

void RobotBomb::arm() const {
    start_animation(kRobotBombScript);
    set_sprites(kRobotBombLayer, kRobotBombSheet);
    x() &= kGridMask;
    y() = uint16_t((y() & kGridMask) + kGridCentre);
    fuse_timer() = kRobotBombFuse;
    enter(Phase::Fuse);
}

// The bomb goes off when its fuse is out or a flame is on its cell. It puts a bomb of the player the
// record belongs to there, about to go off, with the blast of a bomb of range 1; the empty cells
// beside it get the scorched floor.
void RobotBomb::fuse() const {
    draw();
    uint16_t cell = stage::Map::cell_at(uint16_t(x()), uint16_t(y()));
    if (wram::tile(cell) != tile::Flame && --fuse_timer() != 0) return;
    player::Player owner(u16(0x2A));
    for (int16_t side : {2, -2}) {
        auto beside = wram::tile(uint16_t(cell + side));
        if (uint16_t(beside) == 0) beside = kScorchTile;
    }
    uint16_t gfx = stage::Map::gfx_index_at(uint16_t(x()), uint16_t(y()));
    bombs::Bomb bomb = put_down_bomb(owner, cell, gfx);
    bomb.range() = kRobotBombRange;
    set_off_put_down_bomb(owner, bomb);
    remove();
}
