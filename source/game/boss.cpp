// What every boss does: see boss.hpp.
#include "boss.hpp"
#include "data.hpp"
#include "object_list.hpp"
#include "palette.hpp"
#include "boss_watch.hpp"

#include "bombs.hpp"
#include "boss_blast.hpp"
#include "boss_engine.hpp"
#include "boss_shared.hpp"
#include "boss_sprites.hpp"
#include "objects.hpp"
#include "player.hpp"
#include "sound.hpp"
#include "stage.hpp"
#include "tiles.hpp"
#include "cells.hpp"
#include "shared_constants.hpp"

using boss_tables::Box;
using boss_tables::HurtFlash;

boss_watch::Watcher *boss_watch::watcher;

namespace {
using namespace boss_shared;

constexpr uint16_t kDeathScore = 300;          // in hundreds of points... as ScoreHundreds counts
constexpr uint16_t kGameModeStageEnd = 0x4000; // GameModeFlags: the stage is over
constexpr uint16_t kBoxBase = 0x1000;          // added to both sides, so that nothing compared is negative
constexpr uint8_t kNewRecordDepth = 0x30;       // in front of all
// The hurt flash.
constexpr uint16_t kHurtFlashFrames = 0x3F;
constexpr uint16_t kFlashPhaseMask = 3;        // the script is picked on frames with 0, replayed on 1
constexpr uint8_t kFlashPick = 0, kFlashReplay = 1;
// At these hit points the final boss loses a part: where the explosion is.
constexpr uint16_t kHitPointsFirstSplit = 0x15, kHitPointsSecondSplit = 0x0D;
// The sense lists and thrown bomb checks.
constexpr int kFirstEnemyEntry = 5;           // of the listed objects
constexpr uint16_t kBombObjectType = 0x0100;   // the `kind` of a bomb in the object list
constexpr uint16_t kKindFlying = 0x30;         // `status` bits 4 / 5: thrown / rolling
constexpr uint16_t kKindNoHit = 0x20;          // ... the one that is gone without hurting
constexpr uint16_t kBombMark = 0x7F;
constexpr uint16_t kBombBusy = 0x5000;         // flags of a bomb that is thrown or going off
constexpr uint16_t kPlayerDying = 0x0008;      // bit of P1's first word
}  // namespace

namespace {
// A step of 1/256 pixels.
void move(uint16_t &position, uint8_t &fraction, int16_t step) {
    const int sum = fraction + step;
    fraction = uint8_t(sum);
    position = uint16_t(position + (sum >> 8));
}
}  // namespace

void Boss::move_along_facing(uint16_t speed) const { move_horizontally(faces_left() ? uint16_t(-speed) : speed); }

void Boss::move_horizontally(uint16_t speed) const { move(r_->x, r_->x_fraction, int16_t(speed)); }

void Boss::move_vertically(uint16_t speed) const { move(r_->y, r_->y_fraction, int16_t(speed)); }

void Boss::anchor_sprites(uint16_t anchor_x, uint16_t anchor_y) const {
    g_state->scroll.layer1_x = uint16_t(anchor_x - r_->x);
    g_state->scroll.layer1_y = uint16_t(anchor_y - r_->y);
}

bool Boss::inside(const Box &box, uint16_t px, uint16_t py) const {
    const uint16_t x = r_->x + kBoxBase, y = r_->y + kBoxBase;
    px += kBoxBase;
    py += kBoxBase;
    return uint16_t(x + box.left) < px && uint16_t(x + box.right - 1) >= px
        && uint16_t(y + box.top) < py && uint16_t(y + box.bottom - 1) >= py;
}

bool Boss::player_in_box(const Box &box) const {
    return inside(box, g_state->objects.records[0].x, g_state->objects.records[0].y);
}

bool Boss::box_has_player(const Box &box) const { return player_in_box(box); }

// Only every other frame. In the others it makes a record that does nothing (the original meant to look
// at the box from there): it takes a place, so what is made next gets another one, and with it what the last
// user of that place left behind.
void Boss::touch_player(const Box &box) const {
    if (boss_watch::watcher) boss_watch::watcher->tests_contact(place(), box);
    if (!(g_state->boss.frames & 1)) spawn_child(BossEngine::remove);
    else if (player_in_box(box)) g_state->boss.touches_player = 0xFFFF;
}

BossRecord &Boss::insert_child(BossRecord::State state, uint8_t priority) const {
    const uint16_t free = BossEngine::free_place();
    BossRecord &child = g_state->boss.records[free];
    if (free == kMostBossRecords) return child;
    child.state = state;
    child.x_fraction = child.y_fraction = 0;
    child.x = r_->x;
    child.y = r_->y;
    child.depth = kNewRecordDepth;
    child.priority = priority;
    BossEngine::insert(free);
    return child;
}

void Boss::defeated() const {
    g_state->boss.saved_hearts = g_state->objects.records[0].kit.hearts;
    g_state->boss.player_safe = 0xFFFF;
}

void Boss::keep_alive_while_player_dies() const {
    if ((g_state->objects.records[0].state & kPlayerDying) && r_->hit_points == 0) r_->hit_points = 1;
}

Boss::Hurt Boss::hurt_tick(const HurtFlash &flash) const {
    if (r_->hurt_timer) {
        r_->hit = 0;
        --r_->hurt_timer;
        flash_palette(flash);
        if (!r_->hurt_timer) --r_->hit_points;
        return Hurt::Flashing;
    }
    if (!r_->hit) return Hurt::None;
    sound::play(sound::Effect::BossHurt);
    r_->hurt_timer = kHurtFlashFrames;
    flash_palette(flash);
    return Hurt::Struck;
}

void Boss::hurt_tick_splitting(const HurtFlash &flash) const {
    if (hurt_tick(flash) != Hurt::Struck) return;
    if (r_->hit_points != kHitPointsFirstSplit && r_->hit_points != kHitPointsSecondSplit) return;
    r_->rest_x = r_->x;
    BossRecord &blast = spawn_child(state<&Explosion::follow>);
    blast.blast_area = &boss_tables::all().final.splits[r_->hit_points == kHitPointsFirstSplit ? 0 : 1];
    blast.countdown = kSplitFrames;
}

// Every 4th frame of the flash shows the colours for the boss's hit points, and one frame in between the others.
void Boss::flash_palette(const HurtFlash &flash) const {
    const std::vector<boss_tables::RowColours> *rows;
    switch (r_->hurt_timer & kFlashPhaseMask) {
    case kFlashPick: {
        auto look = flash.looks.begin();
        while (look->hit_points && look->hit_points < r_->hit_points) look++;
        rows = &look->rows;
        break;
    }
    case kFlashReplay:
        rows = &flash.between;
        break;
    default:
        return;
    }
    for (const boss_tables::RowColours &row : *rows) core::Palette::set_row(row.row, row.colours);
}

void Boss::sense_flames(const std::vector<boss_tables::Point> &points) const {
    if (boss_watch::watcher) boss_watch::watcher->looks_for_flames(place());
    if (r_->hurt_timer) return;
    for (const boss_tables::Point &point : points) sense_flame_at(uint16_t(point.x), uint16_t(point.y));
}

void Boss::sense_flame_at(uint16_t dx, uint16_t dy) const {
    uint16_t px = uint16_t(r_->x + dx), py = uint16_t(r_->y + dy);
    uint16_t cell = stage::Map::cell_at(px, py);
    uint16_t tile = cells::tile(cell);
    if (tile == tile::Flame) r_->hit = 0xFFFF;
    if (boss_watch::watcher) boss_watch::watcher->looks_at(int16_t(dx), int16_t(dy), r_->hurt_timer != 0);
    eat_bomb(cell, tile);
}

// A lit bomb on the cell: it is taken out (unless it is flying or going off already).
void Boss::eat_bomb(uint16_t cell, uint16_t tile) const {
    if (tile != tile::BombTicking) return;
    for (int i = 0; const auto bomb = bombs::listed(i); i++) {
        if (bomb->cell() != cell) continue;
        if (bomb->state() & kBombBusy) return;
        bomb->state() = 0;
        player::Player::numbered(bomb->owner()).bomb_went_off();
        stage::Map::restore(bomb->cell(), bomb->gfx());
        return;
    }
}

// The first bomb that is on its way (or rolls) into the box is gone, and with it its object.
void Boss::sense_thrown_bombs(const Box &box) const {
    if (r_->hurt_timer) return;
    for (const Object &o : object_list::from(kFirstEnemyEntry)) {
        if (o->kind != kBombObjectType || !(o->status & kKindFlying) || !inside(box, o->x, o->y)) continue;
        const bombs::Bomb bomb(o->bomb);
        const uint16_t gone = uint16_t(bomb.ptr() & 0xFF00) | kBombMark;
        bomb.state() = gone;
        o->state = gone;
        player::Player::numbered(bomb.owner()).bomb_went_off();
        if (!(o->status & kKindNoHit)) r_->hit = 0xFFFF;
        return;
    }
}

void Boss::follow_controller() const {
    const Boss body(kBossController);
    r_->x = body->x;
    r_->y = body->y;
}

bool Boss::draw() const { return boss_sprites::draw(*r_); }

bool Boss::draw_around_player() const { return boss_sprites::draw_around_player(*r_); }

void Boss::start_animation(uint32_t script) const { boss_sprites::start_script(*r_, script); }

void Boss::set_sprites(uint8_t layer, uint8_t sheet) const {
    r_->layer = layer;
    r_->sheet = sheet;
}

void Boss::remove() const { BossEngine::remove(place()); }

// The shared death: the player is frozen, the body keeps where it is, and the blast child starts.
void Boss::begin_dying(const boss_tables::BlastArea &area, uint16_t frames) const {
    defeated();
    r_->countdown = frames;
    r_->rest_x = r_->x;
    spawn_child(state<&Explosion::start>).blast_area = &area;
    g_state->player.held = 0xFFFF;
}

void Boss::dying_blink(uint16_t blink_below) const {
    r_->x = r_->rest_x;
    uint16_t left = r_->countdown;
    if (left == blink_below) sound::play(sound::Effect::BossBlast);
    if (left < blink_below && (left & 1)) r_->x = kOffScreenX;
}

void Boss::vanish(const DeathFlashLook &look, uint16_t fade_frames) const {
    add_score(kDeathScore);
    spawn_child(state<&DeathFlash::appear>).look = &look;
    BossEngine::clear_picture();
    sound::fade_out_music();
    r_->x = kOffScreenX;
    r_->countdown = fade_frames;
}

void Boss::end_stage() const {
    g_state->mode.flags |= kGameModeStageEnd;
    g_state->boss.beaten = 0xFFFF;
}

// Each step shows its map for its frames. A frame after they ran out the next step is taken (the first one again
// at the end) and its map drawn on the frame after.
void Boss::animate_scene(const boss_tables::Scene &scene, uint32_t words) const {
    if (r_->scene_delay) {
        if (--r_->scene_delay) return;
        ++r_->scene_step;
        if (r_->scene_step >= scene.size()) r_->scene_step = 0;
        return;
    }
    if (r_->scene_step >= scene.size()) r_->scene_step = 0;     // (it was another, longer one's)
    const boss_tables::SceneStep &step = scene[r_->scene_step];
    r_->scene_delay = step.frames;
    expand_scene_map(step.map, words);
}
