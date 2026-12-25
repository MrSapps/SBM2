// What every boss does: see boss.hpp.
#include "boss.hpp"

#include "bombs.hpp"
#include "boss_engine.hpp"
#include "boss_shared.hpp"
#include "boss_sprites.hpp"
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

constexpr uint16_t kDeathScore = 300;          // in hundreds of points... as ScoreHundreds counts
constexpr uint16_t kGameModeStageEnd = 0x4000; // GameModeFlags: the stage is over
constexpr uint16_t kTouchMarkerChild = 0xA43C; // the child of a contact check
constexpr uint16_t kMarkerBoxField = 0x30;     // ... it keeps the box it belongs to
constexpr uint16_t kBoxBase = 0x1000;          // box words are offsets from this
// ROM routines the bot watches (exec callbacks): the code that replaces them reports their entry.
constexpr uint32_t kContactEntry = 0xCCA538, kFlameSenseEntry = 0xCCA266, kEatBombEntry = 0xCCA2C4;
constexpr uint32_t kSensePoint = 0x4A;         // x, y of the point being sensed
constexpr uint32_t kBoxPointer = 0x6D;         // the box a contact check takes
// The record list at $001000 (docs/enemies.md section 6a): 32 records of 64 bytes; a free one has
// a zero first word. The records are linked in the order the engine runs them (by priority).
constexpr uint16_t kRecordsStart = 0x1000, kRecordSize = 0x40, kRecordsEnd = 0x1800;
constexpr uint16_t kListTail = 0x1040;         // where the walk for the place of a new record starts
constexpr uint16_t kNextLink = 4, kPrevLink = 6, kPriority = 3;
constexpr int kListWalkLimit = 4096;           // the original would loop forever on a broken list
constexpr uint8_t kNewRecordSpriteOrigin = 0x30;   // +$0E of every new record
// The hurt flash.
constexpr uint16_t kHurtFlashFrames = 0x3F;
constexpr uint16_t kFlashPhaseMask = 3;        // the script is picked on frames with 0, replayed on 1
constexpr uint8_t kFlashPick = 0, kFlashReplay = 1;
constexpr uint16_t kFlashScriptRecord = 6;     // destination (24 bit), source (24 bit)
constexpr uint16_t kFlashTableEntry = 4;       // hit points (8 bit), script (24 bit)
// What the hurt tick of the last form leaves behind when the boss is hit at these hit points.
constexpr uint16_t kHitPointsFirstSplit = 0x15, kHitPointsSecondSplit = 0x0D;
constexpr uint16_t kSplitChild = 0xA920;
constexpr uint16_t kSplitCallbackFirst = 0xA8F3, kSplitCallbackSecond = 0xA8FB;
// The sense lists and thrown bomb checks.
constexpr uint16_t kSenseEnd = 0x8000;
constexpr uint32_t kObjectList = 0x7E262A;     // pointers to the objects, $FFFF ends
constexpr uint16_t kListEnd = 0xFFFF;
constexpr uint16_t kBombObjectType = 0x0100;   // +$7E of a bomb in the object list
constexpr uint16_t kObjectType = 0x7E, kObjectKind = 0x52, kObjectBombRecord = 0x40;
constexpr uint16_t kKindFlying = 0x30;         // +$52 bits 4 / 5: thrown / rolling
constexpr uint16_t kKindNoHit = 0x20;          // ... the one that is gone without hurting
constexpr uint16_t kBombMark = 0x7F;
constexpr uint32_t kBombBank = 0x7F, kObjectBank = 0x7E;
constexpr uint16_t kBombCell = 0x0A, kBombGfx = 0x02;
constexpr uint16_t kBombBusy = 0x5000;         // flags of a bomb that is thrown or going off
constexpr uint16_t kPlayerDying = 0x0008;      // bit of P1's first word
constexpr uint16_t kPlayerHearts = 0xEF;
}  // namespace

void Boss::set_state_address(uint16_t a) const {
    u16(0) = a;
    u8(2) = kBank;
}

void Boss::save_state() const {
    u16(3) = u16(0);
    u8(5) = u8(2);
}

void Boss::restore_state() const {
    u16(0) = u16(3);
    u8(2) = u8(5);
}

// C:E73D  A 24-bit position: the fraction word at +$10 and the high byte at +$12 follow the
// carry or borrow of the signed step.
void Boss::move_along_facing(uint16_t speed) const {
    move_axis(0x10, faces_left() ? -int16_t(speed) : int16_t(speed));
}

void Boss::move_horizontally(uint16_t speed) const { move_axis(0x10, int16_t(speed)); }

void Boss::move_vertically(uint16_t speed) const { move_axis(0x13, int16_t(speed)); }

// A 16-bit fraction at `fraction_at` and the byte above it that follows its carry or borrow.
void Boss::move_axis(uint8_t fraction_at, int16_t step) const {
    uint32_t sum = uint32_t(uint16_t(u16(fraction_at))) + uint16_t(step);
    u16(fraction_at) = uint16_t(sum);
    bool carry = sum > 0xFFFF;
    if (step < 0 ? !carry : carry) u8(fraction_at + 2) += step < 0 ? 0xFF : 1;
}

// C:E3A1
void Boss::anchor_sprites(uint16_t anchor_x, uint16_t anchor_y) const {
    wram::u16(0x7E5EFF) = uint16_t(anchor_x - x());
    wram::u16(0x7E5EF9) = uint16_t(anchor_y - y());
}

// C:A573 / C:9775  A point against a box of 4 words (x1, x2, y1, y2: relative to the body, offset by
// $1000), read from a 24-bit pointer: a ROM table, normally.
Boss::BoxTest Boss::test_box(uint32_t box, uint16_t px, uint16_t py) const {
    auto edge = [&](uint16_t i) { return wram::rom16(box + 2 * i); };
    px += kBoxBase;
    py += kBoxBase;
    if (!(uint16_t(x() + edge(0)) < px)) return BoxTest::LeftOf;
    if (!(uint16_t(x() + edge(1) - 1) >= px)) return BoxTest::RightOf;
    if (!(uint16_t(y() + edge(2)) < py)) return BoxTest::Above;
    if (!(uint16_t(y() + edge(3) - 1) >= py)) return BoxTest::Below;
    return BoxTest::Inside;
}

bool Boss::player_in_box(uint32_t box) const {
    return test_box(box, wram::u16(wram::addr::Player1 + kObjectX), wram::u16(wram::addr::Player1 + kObjectY)) == BoxTest::Inside;
}

bool Boss::box_has_player(uint16_t box) const { return player_in_box(rom(box)); }

// C:A538  Every other frame a marker child is spawned. It deletes itself on its first frame
// (C:A43C jumps to the remove routine; the code at A440 that would have used the box is dead).
// The original has two quirks, kept so the game plays the same: it stores [$6D] in the child's
// +$30..+$32 after the spawn, and the spawn (which links the child into the boss list with
// $6D as its cursor) leaves $6D pointing at the last node it looked at, so on those frames the
// contact test reads its box from there and not from the table.
uint32_t Boss::touch_player(uint32_t box) const {
    wram::u16(kBoxPointer) = uint16_t(box);       // (the callers pass the box in [$6D]; the bot reads it there)
    wram::u8(kBoxPointer + 2) = uint8_t(box >> 16);
    hook_observe(kContactEntry, record());
    uint32_t box_ptr = box;
    if (!(wram::u16(kBossFrameCount) & 1)) {
        Child marker = spawn_child(rom(kTouchMarkerChild));
        box_ptr = marker.next;
        wram::u16(marker.record + kMarkerBoxField) = marker.next;
        wram::u8(marker.record + kMarkerBoxField + 2) = 0;
    }
    if (player_in_box(box_ptr)) wram::u16(wram::addr::BossTouchP1) = 0xFFFF;
    return box_ptr;
}

// C:E655
Boss::Child Boss::insert_child(uint32_t state, uint8_t priority) const {
    uint16_t slot = kRecordsStart;
    while (wram::u16(slot) != 0) {
        slot += kRecordSize;
        if (slot == kRecordsEnd) return {kNoRecord, wram::u16(0x6D)};
    }
    Boss child(slot);
    wram::u16(slot) = uint16_t(state);
    wram::u8(slot + 2) = uint8_t(state >> 16);
    child.u8(0x10) = 0;
    child.x() = x();
    child.u8(0x13) = 0;
    child.y() = y();
    child.u8(0x0E) = kNewRecordSpriteOrigin;
    child.u8(kPriority) = priority;
    // Link it in behind the last record (walking back from the tail) that runs after it.
    uint16_t at = kListTail;
    for (int i = 0; i < kListWalkLimit; ++i, at = wram::u16(at + kPrevLink)) {
        if (wram::u8(at + kPriority) <= priority) continue;
        uint16_t next = wram::u16(at + kNextLink);
        child.u16(kNextLink) = next;
        wram::u16(at + kNextLink) = slot;
        child.u16(kPrevLink) = at;
        wram::u16(next + kPrevLink) = slot;
        return {slot, next};
    }
    return {slot, at};
}

// C:9C62
void Boss::defeated() const {
    wram::u8(wram::addr::BossSavedHearts) = wram::u8(wram::addr::Player1 + kPlayerHearts);
    wram::u16(wram::addr::BossP1Invuln) = 0xFFFF;
}

// C:9C76
void Boss::keep_alive_while_player_dies() const {
    if ((wram::u16(wram::addr::Player1) & kPlayerDying) && hit_points() == 0) hit_points() = 1;
}

// C:A6E9
Boss::Hurt Boss::hurt_tick(HurtFlash flash) const {
    if (hurt_timer()) {
        hit() = 0;
        --hurt_timer();
        flash_palette(flash);
        if (!hurt_timer()) --hit_points();
        return Hurt::Flashing;
    }
    if (!hit()) return Hurt::None;
    sound::send_effect(sound::Effect::BossHurt);   // (as the routine at C:815D does: the callers see its registers)
    hurt_timer() = kHurtFlashFrames;
    flash_palette(flash);
    return Hurt::Struck;
}

// C:A5BC  The same for the bosses that change at some hit points: at $15 and $0D a child is made
// that carries the next stage of the fight.
Boss::Hurt Boss::hurt_tick_splitting(HurtFlash flash) const {
    Hurt hurt = hurt_tick(flash);
    if (hurt != Hurt::Struck) return hurt;
    uint16_t callback;
    if (hit_points() == kHitPointsSecondSplit) callback = kSplitCallbackSecond;
    else if (hit_points() == kHitPointsFirstSplit) callback = kSplitCallbackFirst;
    else return hurt;
    rest_x() = x();
    Child child = spawn_child(rom(kSplitChild));
    wram::u16(child.record + kSplitCallbackField) = callback;
    wram::u8(child.record + kSplitCallbackField + 2) = kBank;
    wram::u16(child.record + kSplitTimerField) = kSplitFrames;
    return child.made() ? Hurt::Split : Hurt::SplitLost;
}

// C:A719  Every 4th frame of the flash the palette script for the boss's hit points is picked, and
// one frame in between the repeat script is played: each record copies 16 colours.
void Boss::flash_palette(HurtFlash flash) const {
    uint32_t script;
    switch (hurt_timer() & kFlashPhaseMask) {
    case kFlashPick: {
        uint32_t entry = flash.by_hit_points;
        for (uint8_t limit; (limit = wram::rom8(entry)) != 0 && limit < hit_points();) entry += kFlashTableEntry;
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
        uint32_t to = wram::rom24(script), from = wram::rom24(script + 3);
        for (uint16_t i = 0; i < kPaletteWords; ++i) wram::u16(to + 2 * i) = wram::rom16(from + 2 * i);
    }
    // The original keeps its place in the script in the scratch word [$79]; a boss that does not
    // set it again before the next flash replays from there (an empty rest of the script).
    wram::u16(kScriptCursor) = uint16_t(script);
    wram::u8(kScriptCursor + 2) = uint8_t(script >> 16);
}

// C:A266
bool Boss::sense_flames(uint32_t points) const {
    hook_observe(kFlameSenseEntry, record());
    bool ate = false;
    if (hurt_timer()) return ate;
    for (; wram::rom16(points) != kSenseEnd; points += 4) ate = sense_flame_at(wram::rom16(points), wram::rom16(points + 2));
    return ate;
}

bool Boss::sense_flame_at(uint16_t dx, uint16_t dy) const {
    uint16_t px = uint16_t(x() + dx), py = uint16_t(y() + dy);
    wram::u16(kSensePoint) = px;                  // (the bot reads the point where it is eaten)
    wram::u16(kSensePoint + 2) = py;
    uint16_t cell = stage::Map::cell_at(px, py);
    uint16_t tile = wram::tile(cell);
    if (tile == tile::Flame) hit() = 0xFFFF;
    hook_observe(kEatBombEntry, record());
    return eat_bomb(cell, tile);
}

// C:A2C4  A lit bomb on the cell: it is taken out (unless it is flying or going off already).
bool Boss::eat_bomb(uint16_t cell, uint16_t tile) const {
    if (tile != tile::BombTicking) return false;
    for (uint16_t i = 0;; i += 2) {
        uint16_t bomb = wram::u16(wram::addr::BombList + i);
        if (bomb == kListEnd) return false;
        uint32_t record = kBombBank << 16 | bomb;
        if (wram::u16(record + kBombCell) != cell) continue;
        if (wram::u16(record) & kBombBusy) return false;
        wram::u16(record) = 0;
        const bombs::Bomb eaten(bomb);
        player::Player::numbered(eaten.owner()).bomb_went_off();
        stage::Map::restore(eaten.cell(), eaten.gfx());
        return true;
    }
}

// C:96D9
uint16_t Boss::sense_thrown_bombs(uint32_t box) const {
    if (hurt_timer()) return 0;
    for (uint32_t list = kObjectList; wram::u16(list) != kListEnd; list += 2)
        if (sense_thrown_bomb(wram::u16(list), box) == Thrown::Hit) return wram::u16(list);
    return 0;
}

Boss::Thrown Boss::sense_thrown_bomb(uint16_t pointer, uint32_t box) const {
    uint32_t object = uint32_t(pointer) | uint32_t(kObjectBank) << 16;
    if (wram::u16(object + kObjectType) != kBombObjectType) return Thrown::NotABomb;
    if (!(wram::u16(object + kObjectKind) & kKindFlying)) return Thrown::NotFlying;
    switch (test_box(box, wram::u16(object + kObjectX), wram::u16(object + kObjectY))) {
    case BoxTest::LeftOf: return Thrown::LeftOfBox;
    case BoxTest::RightOf: return Thrown::RightOfBox;
    case BoxTest::Above: return Thrown::AboveBox;
    case BoxTest::Below: return Thrown::BelowBox;
    case BoxTest::Inside: break;
    }
    // The bomb and its object are marked gone ($7F in the low byte, the rest as it was).
    uint16_t bomb = wram::u16(object + kObjectBombRecord);
    uint16_t gone = uint16_t(bomb & 0xFF00) | kBombMark;
    wram::u16(kBombBank << 16 | bomb) = gone;
    wram::u16(object) = gone;
    player::Player::numbered(bombs::Bomb(bomb).owner()).bomb_went_off();
    if (!(wram::u16(object + kObjectKind) & kKindNoHit)) hit() = 0xFFFF;
    return Thrown::Hit;
}

void Boss::follow_controller() const {
    x() = wram::u16(kBossController + 0x11);
    y() = wram::u16(kBossController + 0x14);
}

bool Boss::draw() const { return boss_sprites::draw(record()); }

bool Boss::draw_around_player() const { return boss_sprites::draw_around_player(record()); }

void Boss::start_animation(uint16_t script, uint8_t bank) const { boss_sprites::start_script(record(), uint32_t(bank) << 16 | script); }

void Boss::set_sprites(uint8_t layer, uint8_t sheet) const {
    u8(0x1E) = layer;
    u8(0x1D) = sheet;
}

void Boss::remove() const { BossEngine::remove(record()); }

// The shared death: the player is frozen, the body keeps where it is, and the blast child (its
// +$30 pointer names the table of areas the blasts land in) starts.
void Boss::begin_dying(uint16_t explosion_area, uint16_t frames) const {
    defeated();
    countdown() = frames;
    rest_x() = x();
    Child blast = spawn_child(rom(kExplosionChild));
    wram::u16(blast.record + kExplosionCallbackField) = explosion_area;
    wram::u8(blast.record + kExplosionCallbackField + 2) = kBank;
    wram::u16(wram::addr::PlayerCutsceneLock) = 0xFFFF;
}

void Boss::dying_blink(uint16_t blink_below) const {
    x() = rest_x();
    uint16_t left = countdown();
    if (left == blink_below) sound::play(sound::Effect::BossBlast);
    if (left < blink_below && (left & 1)) x() = kOffScreenX;
}

void Boss::vanish(uint16_t flash_child, uint16_t fade_frames) const {
    add_score(kDeathScore);
    spawn_child(rom(flash_child));
    BossEngine::clear_picture();
    sound::send_volume();
    x() = kOffScreenX;
    countdown() = fade_frames;
}

void Boss::end_stage() const {
    wram::u16(wram::addr::GameModeFlags) |= kGameModeStageEnd;
    wram::u16(wram::addr::BossStageClear) = 0xFFFF;
}

// C:E2F3 / C:E32E  A picture of the scene buffer that changes: `script` is a list of records (the
// map, 24 bits, and the frames it shows, ended by a zero map); each record shows its map for its
// frames. A frame after the countdown ran out the next record is read (back to the first at the
// end of the list) and its map drawn on the frame after. (The index register is 16 bits.)
void Boss::animate_scene(uint32_t script, uint32_t words) const {
    if (scene_delay()) {
        if (--scene_delay()) return;
        ++scene_step();
        if (!wram::rom24(script + uint16_t(scene_step() * kSceneRecord))) scene_step() = 0;
        return;
    }
    uint32_t record = script + uint16_t(scene_step() * kSceneRecord);
    scene_delay() = wram::rom16(record + 3);
    expand_scene_map(wram::rom24(record), words, kSceneBuffer);
}
