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
#include "wram.hpp"
#include "shared_constants.hpp"

boss_watch::Watcher *boss_watch::watcher;

namespace {
using namespace boss_shared;

constexpr uint16_t kDeathScore = 300;          // in hundreds of points... as ScoreHundreds counts
constexpr uint16_t kGameModeStageEnd = 0x4000; // GameModeFlags: the stage is over
constexpr uint16_t kBoxBase = 0x1000;          // box words are offsets from this
constexpr uint8_t kNewRecordDepth = 0x30;       // in front of all
// The hurt flash.
constexpr uint16_t kHurtFlashFrames = 0x3F;
constexpr uint16_t kFlashPhaseMask = 3;        // the script is picked on frames with 0, replayed on 1
constexpr uint8_t kFlashPick = 0, kFlashReplay = 1;
constexpr uint16_t kFlashScriptRecord = 6;     // destination (24 bit), source (24 bit)
constexpr uint16_t kFlashTableEntry = 4;       // hit points (8 bit), script (24 bit)
// At these hit points the final boss loses a part: where the explosion is.
constexpr uint16_t kHitPointsFirstSplit = 0x15, kHitPointsSecondSplit = 0x0D;
constexpr data::Ref kFirstSplitArea = data::Name::BossFinalSplitArea1, kSecondSplitArea = data::Name::BossFinalSplitArea2;
// The sense lists and thrown bomb checks.
constexpr uint16_t kSenseEnd = 0x8000;
constexpr int kFirstEnemyEntry = 5;           // of the listed objects
constexpr uint16_t kBombObjectType = 0x0100;   // +$7E of a bomb in the object list
constexpr uint16_t kKindFlying = 0x30;         // +$52 bits 4 / 5: thrown / rolling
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

// C:E3A1
void Boss::anchor_sprites(uint16_t anchor_x, uint16_t anchor_y) const {
    g_state->scroll.layer1_x = uint16_t(anchor_x - r_->x);
    g_state->scroll.layer1_y = uint16_t(anchor_y - r_->y);
}

// C:A573 / C:9775  A point against a box of 4 words (x1, x2, y1, y2: relative to the body, offset by
// $1000), read from a 24-bit pointer: a ROM table, normally.
bool Boss::inside(uint32_t box, uint16_t px, uint16_t py) const {
    auto edge = [&](uint16_t i) { return wram::rom16(box + 2 * i); };
    px += kBoxBase;
    py += kBoxBase;
    return uint16_t(r_->x + edge(0)) < px && uint16_t(r_->x + edge(1) - 1) >= px
        && uint16_t(r_->y + edge(2)) < py && uint16_t(r_->y + edge(3) - 1) >= py;
}

bool Boss::player_in_box(uint32_t box) const {
    return inside(box, g_state->objects.records[0].x, g_state->objects.records[0].y);
}

bool Boss::box_has_player(uint32_t box) const { return player_in_box(box); }

// C:A538  Only every other frame. In the others it makes a record that does nothing (the original meant to look
// at the box from there): it takes a place, so what is made next gets another one, and with it what the last
// user of that place left behind.
void Boss::touch_player(uint32_t box) const {
    if (boss_watch::watcher) boss_watch::watcher->tests_contact(place(), box);
    if (!(g_state->boss.frames & 1)) spawn_child(BossEngine::remove);
    else if (player_in_box(box)) g_state->boss.touches_player = 0xFFFF;
}

// C:E655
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

// C:9C62
void Boss::defeated() const {
    g_state->boss.saved_hearts = g_state->objects.records[0].kit.hearts;
    g_state->boss.player_safe = 0xFFFF;
}

// C:9C76
void Boss::keep_alive_while_player_dies() const {
    if ((g_state->objects.records[0].state & kPlayerDying) && r_->hit_points == 0) r_->hit_points = 1;
}

// C:A6E9
Boss::Hurt Boss::hurt_tick(HurtFlash flash) const {
    if (r_->hurt_timer) {
        r_->hit = 0;
        --r_->hurt_timer;
        flash_palette(flash);
        if (!r_->hurt_timer) --r_->hit_points;
        return Hurt::Flashing;
    }
    if (!r_->hit) return Hurt::None;
    sound::play(sound::Effect::BossHurt);   // (as the routine at C:815D does: the callers see its registers)
    r_->hurt_timer = kHurtFlashFrames;
    flash_palette(flash);
    return Hurt::Struck;
}

// C:A5BC
void Boss::hurt_tick_splitting(HurtFlash flash) const {
    if (hurt_tick(flash) != Hurt::Struck) return;
    uint32_t area;
    if (r_->hit_points == kHitPointsSecondSplit) area = kSecondSplitArea;
    else if (r_->hit_points == kHitPointsFirstSplit) area = kFirstSplitArea;
    else return;
    r_->rest_x = r_->x;
    BossRecord &blast = spawn_child(state<&Explosion::follow>);
    blast.blast_area = area;
    blast.countdown = kSplitFrames;
}

// C:A719  Every 4th frame of the flash the palette script for the boss's hit points is picked, and
// one frame in between the repeat script is played: each record copies 16 colours.
void Boss::flash_palette(HurtFlash flash) const {
    uint32_t script;
    switch (r_->hurt_timer & kFlashPhaseMask) {
    case kFlashPick: {
        uint32_t entry = flash.by_hit_points;
        for (uint8_t limit; (limit = wram::rom8(entry)) != 0 && limit < r_->hit_points;) entry += kFlashTableEntry;
        script = wram::rom24(entry + 1);
        break;
    }
    case kFlashReplay:
        script = flash.repeat;
        break;
    default:
        return;
    }
    for (; wram::rom16(script) != 0; script += kFlashScriptRecord) {
        constexpr uint16_t kFirstRow = 0x2420, kRowBytes = 32;     // (it says where the row lay in the original)
        core::Palette::set_row((wram::rom16(script) - kFirstRow) / kRowBytes, wram::rom24(script + 3));
    }
}

// C:A266
void Boss::sense_flames(uint32_t points) const {
    if (boss_watch::watcher) boss_watch::watcher->looks_for_flames(place());
    if (r_->hurt_timer) return;
    for (; wram::rom16(points) != kSenseEnd; points += 4) sense_flame_at(wram::rom16(points), wram::rom16(points + 2));
}

void Boss::sense_flame_at(uint16_t dx, uint16_t dy) const {
    uint16_t px = uint16_t(r_->x + dx), py = uint16_t(r_->y + dy);
    uint16_t cell = stage::Map::cell_at(px, py);
    uint16_t tile = cells::tile(cell);
    if (tile == tile::Flame) r_->hit = 0xFFFF;
    if (boss_watch::watcher) boss_watch::watcher->looks_at(int16_t(dx), int16_t(dy), r_->hurt_timer != 0);
    eat_bomb(cell, tile);
}

// C:A2C4  A lit bomb on the cell: it is taken out (unless it is flying or going off already).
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

// C:96D9  The first bomb that is on its way (or rolls) into the box is gone, and with it its object.
void Boss::sense_thrown_bombs(uint32_t box) const {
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

// The shared death: the player is frozen, the body keeps where it is, and the blast child (its
// +$30 pointer names the table of areas the blasts land in) starts.
void Boss::begin_dying(uint32_t explosion_area, uint16_t frames) const {
    defeated();
    r_->countdown = frames;
    r_->rest_x = r_->x;
    spawn_child(state<&Explosion::start>).blast_area = explosion_area;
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

// C:E2F3 / C:E32E  A picture of the scene buffer that changes: `script` is a list of records (the
// map, 24 bits, and the frames it shows, ended by a zero map); each record shows its map for its
// frames. A frame after the countdown ran out the next record is read (back to the first at the
// end of the list) and its map drawn on the frame after. (The index register is 16 bits.)
void Boss::animate_scene(uint32_t script, uint32_t words) const {
    if (r_->scene_delay) {
        if (--r_->scene_delay) return;
        ++r_->scene_step;
        if (!wram::rom24(script + uint16_t(r_->scene_step * kSceneRecord))) r_->scene_step = 0;
        return;
    }
    uint32_t record = script + uint16_t(r_->scene_step * kSceneRecord);
    r_->scene_delay = wram::rom16(record + 3);
    expand_scene_map(wram::rom24(record), words);
}
