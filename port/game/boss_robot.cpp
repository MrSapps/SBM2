// The 4-8 robot: see boss_robot.hpp.
#include "boss_robot.hpp"
#include "palette.hpp"

#include "bombs.hpp"
#include "boss.hpp"
#include "boss_blast.hpp"
#include "boss_engine.hpp"
#include "boss_shared.hpp"
#include "boss_watch.hpp"
#include "player.hpp"
#include "sound.hpp"
#include "stage.hpp"
#include "tiles.hpp"
#include "wram.hpp"
#include "data.hpp"

namespace {
using namespace boss_shared;

constexpr data::Ref kRobotHurtFlashTable = data::Name::BossRobotHurtFlashTable, kRobotHurtFlashRepeat = data::Name::BossRobotHurtFlashRepeat;
constexpr data::Ref kRobotBox = data::Name::BossRobotBox;           // contact with the player
constexpr data::Ref kRobotSightBox = data::Name::BossRobotSightBox;      // the player this near: a bomb is put down
constexpr data::Ref kRobotThrownBombBox = data::Name::BossRobotThrownBombBox; // thrown bombs that hit it
constexpr data::Ref kRobotExplosionArea = data::Name::BossRobotExplosionArea;
constexpr uint16_t kRobotHitPoints = 8, kRobotFirstPosition[2] = {0x180, 0x68};
constexpr uint8_t kRobotLayer = 0x04, kRobotSheet = 0x10;
constexpr data::Ref kRobotScript = data::Name::BossRobotScript;        // (bank $CA)
constexpr uint16_t kRobotArrival = 0x100, kRobotFlickerFrom = 0xC0, kRobotFlickerX = 0x100;
constexpr uint16_t kRobotFirstDirection = 2, kRobotStepFrames = 0x2A;
constexpr uint16_t kRobotBombWait = 0x80, kRobotBombFuse = 0x80, kRobotBombMemory = 0x180;
constexpr uint16_t kRobotBlastFrames = 0x140, kRobotBlinkBelow = 0x40, kRobotFadeFrames = 0x300;
constexpr uint16_t kRobotDeathScore = 500;       // in hundreds, as C:96AF counts
// What the robot does on the grid: cells are 32 pixels, its centre 8 below the top of its cell;
// the direction is picked from the angle to the player (16 steps of the circle), each direction has
// a walking animation (24-bit script pointers) and a speed (x, y words, 8.8 fixed point).
constexpr uint16_t kGridMask = 0xFFE0, kGridHalf = 0x10, kGridCentre = 0x08;
constexpr data::Ref kRobotDirections = data::Name::BossRobotDirections, kRobotScripts = data::Name::BossRobotScripts, kRobotSpeeds = data::Name::BossRobotSpeeds;
constexpr uint16_t kRobotStepFrameFirst = 1, kRobotStepFrameSecond = 5;   // the animation frames its feet land on
constexpr data::Ref kRobotBombScript = data::Name::BossRobotBombScript;    // (bank $CA)
constexpr uint8_t kRobotBombLayer = 0x08, kRobotBombSheet = 0x1A;
constexpr uint16_t kScorchTile = 0xD6;           // put on the empty cells beside a landed bomb
constexpr uint16_t kRobotBombRange = 1;
// The arena's setup: five palettes and eleven tile blocks (each upload returns to the next step).
constexpr Colours kRobotSceneColours[] = {{data::Name::BossRobotColours1, 10}, {data::Name::BossRobotColours2, 11}, {data::Name::BossRobotColours3, 12},
                                          {data::Name::BossBlastColours, 14}, {data::Name::BossRobotColours4, 13}};
constexpr TileBlock kRobotTileUploads[RobotArena::kTileBlocks] = {
    {data::Name::BossRobotTiles1, 0x7000}, {data::Name::BossRobotTiles2, 0x7200}, {data::Name::BossRobotTiles3, 0x7400}, {data::Name::BossRobotTiles4, 0x7600}, {data::Name::BossRobotTiles5, 0x7800},
    {data::Name::BossRobotTiles6, 0x7A00}, {data::Name::BossRobotTiles7, 0x7C00}, {data::Name::BossBlastTilesUpper, 0x6C00}, {data::Name::BossBlastTilesLower, 0x6E00}, {data::Name::BossRobotTiles8, 0x6800},
    {data::Name::BossRobotTiles9, 0x6A00}};
}  // namespace

void RobotArena::prepare() const {
    g_state->player.held = 0xFFFF;
    BossEngine::clear_picture();
    for (const Colours &c : kRobotSceneColours) core::Palette::set_row(c.row, c.from);
}

boss_shared::TileBlock RobotArena::tile_block(unsigned i) { return kRobotTileUploads[i]; }

// The robot is a child of this record; the record itself does nothing from now on.
void RobotArena::begin() const {
    spawn_child(state<&Robot::arrive>);
    enter(state<&RobotArena::idle>);
}

void Robot::arrive() const {
    set_sprites(kRobotLayer, kRobotSheet);
    start_animation(kRobotScript);
    r_->x = kRobotFirstPosition[0];
    r_->y = kRobotFirstPosition[1];
    r_->direction = kRobotFirstDirection;
    r_->step_timer = kRobotStepFrames;
    r_->bomb_wait = kRobotArrival;
    r_->hit_points = kRobotHitPoints;
    enter(state<&Robot::enter_arena>);
}

// It flickers in (its x alternates between two places) while the player is frozen.
void Robot::enter_arena() const {
    draw_around_player();
    if (r_->bomb_wait >= kRobotFlickerFrom) r_->x ^= kRobotFlickerX;
    if (--r_->bomb_wait != 0) return;
    r_->bomb_wait = kRobotBombWait;
    g_state->player.held = 0;
    enter(state<&Robot::walk>);
}

// Every `kRobotStepFrames` frames it puts itself on the grid and turns towards the player.
void Robot::step_on_grid() const {
    r_->step_timer = kRobotStepFrames;
    r_->x = uint16_t((r_->x + kGridHalf) & kGridMask);
    r_->y = uint16_t(((r_->y + kGridHalf) & kGridMask) + kGridCentre);
    r_->direction = wram::rom16(kRobotDirections + 2 * direction_to_player());
    uint32_t script = wram::rom24(kRobotScripts + 3 * (r_->direction & 3));
    if (!plays(script)) start_animation(script);
}

// It walks one step along its direction, draws, and its feet make a sound on two frames of the
// animation.
void Robot::move_and_draw() const {
    uint32_t speed = kRobotSpeeds + uint16_t(4 * r_->direction);   // (the index register is 16 bits)
    move_horizontally(wram::rom16(speed));
    move_vertically(wram::rom16(speed + 2));
    draw_around_player();
}

// C:C4B9  A flame on the cell under its centre hurts it; a bomb there it swallows.
void Robot::sense_flame_under_centre() const {
    if (boss_watch::watcher) boss_watch::watcher->looks_for_flames(place());
    sense_flame_at(0, 0);
}

void Robot::walk() const {
    hurt_tick({kRobotHurtFlashTable, kRobotHurtFlashRepeat});
    if (!r_->step_timer) step_on_grid();
    move_and_draw();
    --r_->step_timer;
    sense_thrown_bombs(kRobotThrownBombBox);
    sense_flame_under_centre();
    touch_player(kRobotBox);
    keep_alive_while_player_dies();
    if (!r_->hit_points) {
        begin_death();
        return;
    }
    if (r_->bomb_wait) {
        --r_->bomb_wait;
        return;
    }
    if (box_has_player(kRobotSightBox)) drop_bomb();
}

// The player is near: a bomb is made on the spot (it is on the map only when its fuse is out), and
// it waits before the next. It remembers where it put the bomb down.
void Robot::drop_bomb() const {
    r_->bomb_wait = kRobotBombWait;
    spawn_child(state<&RobotBomb::arm>);
}

void Robot::begin_death() const {
    begin_dying(kRobotExplosionArea, kRobotBlastFrames);
    enter(state<&Robot::dying>);
}

void Robot::dying() const {
    dying_blink(kRobotBlinkBelow);
    draw();
    if (--r_->countdown != 0) return;
    add_score(kRobotDeathScore);
    BossRecord &flash = spawn_child(state<&DeathFlash::appear>);
    flash.look = &kRobotFlashLook;
    sound::fade_out_music();
    flash.x = r_->rest_x;     // (the white-out starts where the body died)
    r_->countdown = kRobotFadeFrames;
    enter(state<&Robot::fading>);
}

void Robot::fading() const {
    if (--r_->countdown != 0) return;
    end_stage();
}

void RobotBomb::arm() const {
    start_animation(kRobotBombScript);
    set_sprites(kRobotBombLayer, kRobotBombSheet);
    r_->x &= kGridMask;
    r_->y = uint16_t((r_->y & kGridMask) + kGridCentre);
    r_->fuse_timer = kRobotBombFuse;
    enter(state<&RobotBomb::fuse>);
}

// The bomb goes off when its fuse is out or a flame is on its cell. It puts a bomb there,
// about to go off, with the blast of a bomb of range 1; the empty cells
// beside it get the scorched floor.
void RobotBomb::fuse() const {
    draw();
    uint16_t cell = stage::Map::cell_at(r_->x, r_->y);
    if (cells::tile(cell) != tile::Flame && --r_->fuse_timer != 0) return;
    for (int16_t side : {2, -2}) {
        uint16_t &beside = cells::tile(uint16_t(cell + side));
        if (uint16_t(beside) == 0) beside = kScorchTile;
    }
    uint16_t gfx = stage::Map::gfx_index_at(r_->x, r_->y);
    bombs::Bomb bomb = put_down_bomb(cell, gfx);
    bomb.range() = kRobotBombRange;
    set_off_put_down_bomb(bomb);
    remove();
}
