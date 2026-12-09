#include "bosses.hpp"

#include <utility>

#include "bombs.hpp"
#include "objects.hpp"
#include "player.hpp"
#include "sound.hpp"
#include "stage.hpp"
#include "tiles.hpp"

#include "dead_scratch.h"

extern "C" {
#include "hook.h"
}

namespace {

constexpr uint8_t kBank = 0xCC;   // the boss code and its tables
constexpr uint32_t rom(uint16_t address) { return uint32_t(kBank) << 16 | address; }

// Frames and speeds of the sun's beat.
constexpr uint16_t kWalkSpeed = 0x100;         // 1 px/frame (8.8 fixed)
constexpr uint16_t kFirstWalkFrames = 0x40;    // after the intro
constexpr uint16_t kWalkFrames = 0x80;         // between two turns
constexpr uint16_t kPauseFrames = 0x32;
constexpr uint16_t kStrikeFrames = 0xC0;
constexpr uint16_t kStrikeCooldownFrames = 0x80;
constexpr uint16_t kIntroFlickerAbove = 0xC0;  // the intro flickers while this many frames are left
constexpr uint16_t kFlickerX = 0x100;          // x bit toggled by the flicker (on / off screen)
constexpr uint16_t kOffScreenX = 0x180;
constexpr uint16_t kDeathFrames = 0x140;
constexpr uint16_t kDeathBlinkBelow = 0x40;    // blinks off screen on odd frames from here on
constexpr uint16_t kFadeFrames = 0x2C0;
constexpr uint16_t kDeathScore = 300;          // in hundreds of points... as ScoreHundreds counts
constexpr uint16_t kSparkHitPoints = 5;        // below this many hit points it throws sparks
constexpr uint16_t kFastSparkHitPoints = 3;    // ... every 8 frames below this, else every 32
constexpr uint16_t kSparkPriority = 0x60;
constexpr uint16_t kSparkSpread = 0x40;        // a spark lands within +-$20 of the body
constexpr uint8_t kSparkAnimSet = 0x1A, kSparkAnimLayer = 0x08;
constexpr uint16_t kGameModeStageEnd = 0x4000; // GameModeFlags: the stage is over

// Boxes and lists in the ROM, as the checks below take them (all relative to the body; box words
// are offsets + $1000: x1, x2, y1, y2).
constexpr uint16_t kBombBox = 0x97C0;          // thrown bombs that hit the body
constexpr uint16_t kFlameSenseList = 0xA31E;   // 5x5 grid of sense points
constexpr uint16_t kBodyBox = 0x9B4C;          // contact with the player
constexpr uint16_t kHurtFlashTable = 0xA771;   // the hurt flash: palette scripts by hit points ...
constexpr uint16_t kHurtFlashRepeat = 0xA77D;  // ... and the one played on the frames between
constexpr uint16_t kSightBoxLeft = 0x9E9A, kSightBoxRight = 0x9EA2;   // where the player is "beside" it
constexpr uint16_t kExplosionChild = 0xA90B;   // the object that plays the death blast
constexpr uint16_t kExplosionCallback = 0xA8CB;   // ... and the code its +$30 pointer gets
constexpr uint16_t kExplosionCallbackField = 0x30;
constexpr uint16_t kFlashChild = 0x9DCE;       // the white-out child after the blast
constexpr uint16_t kSparkScript = 0xC79F;      // animation script (bank $CA)
constexpr uint8_t kScriptBank = 0xCA;
constexpr uint16_t kBossController = 0x1000;   // the boss controller record (the sparks cluster round it)
constexpr uint16_t kBossFrameCount = 0x1C7A;   // BossEngineTick counts frames here
constexpr uint16_t kTouchMarkerChild = 0xA43C; // the child of a contact check
constexpr uint16_t kMarkerBoxField = 0x30;     // ... it keeps the box it belongs to
constexpr uint16_t kBoxBase = 0x1000;          // box words are offsets from this
// ROM routines the bot watches (exec callbacks): the code that replaces them reports their entry.
constexpr uint32_t kContactEntry = 0xCCA538, kFlameSenseEntry = 0xCCA266, kEatBombEntry = 0xCCA2C4;
constexpr uint32_t kSensePoint = 0x4A;         // x, y of the point being sensed
constexpr uint32_t kBoxPointer = 0x6D;         // the box a contact check takes
// The parts of the sun (animation scripts are in bank $CA, the box in $CC).
constexpr uint32_t kGlowPalette = 0xCAE474, kScenePalette = 0x7E25A0;   // what the glow's end restores
constexpr uint16_t kGlowScript = 0xC757, kGlowSprites = 0x14;
constexpr uint8_t kGlowLayer = 0x08;
constexpr uint16_t kFlareScripts[] = {0xC717, 0xC71C, 0xC749};   // appear, burst, hold
constexpr uint16_t kFlareChargeFrames = 0x40;
constexpr uint8_t kFlareLayer = 0x04, kFlareSheet = 0x10;
constexpr uint8_t kLimbLayer = 0x06, kLimbSheet = 0x12;
constexpr uint16_t kHandReach = 3, kHandDrop = 0x24, kHandSpan = 0x1C;
constexpr uint16_t kHandScript[] = {0xC635, 0xC621};             // right, left
constexpr uint16_t kHandBox = 0xA23F;
// How far a limb swings down while the sun strikes: by the frames of the strike left.
constexpr uint16_t kSwingSoundAt = 0x70, kSwingFallingBelow = 0x70, kSwingPlateauBelow = 0x5A;
constexpr uint16_t kSwingHoldBelow = 0x26, kSwingStartBelow = 0x10, kSwingHold = 0x16;
struct ArmKind { uint16_t script; SunSide side; uint16_t segment; };
constexpr ArmKind kArms[] = {
    {0xC626, SunSide::Right, 0}, {0xC62B, SunSide::Right, 1}, {0xC630, SunSide::Right, 2},
    {0xC612, SunSide::Left, 0},  {0xC617, SunSide::Left, 1},  {0xC61C, SunSide::Left, 2},
};
constexpr uint16_t kPartState[] = {
    0x9F51, 0x9F7C, 0x9F9E,                 // glow
    0x9FC0, 0x9FF2, 0xA022, 0xA04C,         // flare
    0xA10B,                                 // arm sway
    0xA1A2, 0xA1C2, 0xA203,                 // hands
};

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
constexpr uint16_t kPaletteWords = 16;
constexpr uint16_t kFlashScriptRecord = 6;     // destination (24 bit), source (24 bit)
constexpr uint16_t kFlashTableEntry = 4;       // hit points (8 bit), script (24 bit)
// What the hurt tick of the last form leaves behind when the boss is hit at these hit points.
constexpr uint16_t kHitPointsFirstSplit = 0x15, kHitPointsSecondSplit = 0x0D;
constexpr uint16_t kSplitChild = 0xA920;
constexpr uint16_t kSplitCallbackFirst = 0xA8F3, kSplitCallbackSecond = 0xA8FB;
constexpr uint16_t kSplitCallbackField = 0x30, kSplitTimerField = 0x3A, kSplitFrames = 0x40;

// The sense lists and thrown bomb checks.
constexpr uint16_t kSenseEnd = 0x8000;
constexpr uint32_t kObjectList = 0x7E262A;     // pointers to the objects, $FFFF ends
constexpr uint16_t kListEnd = 0xFFFF;
constexpr uint16_t kBombObjectType = 0x0100;   // +$7E of a bomb in the object list
constexpr uint16_t kObjectX = 0x10, kObjectY = 0x18;   // position of an Object
constexpr uint16_t kObjectType = 0x7E, kObjectKind = 0x52, kObjectBombRecord = 0x40;
constexpr uint16_t kKindFlying = 0x30;         // +$52 bits 4 / 5: thrown / rolling
constexpr uint16_t kKindNoHit = 0x20;          // ... the one that is gone without hurting
constexpr uint16_t kBombMark = 0x7F;
constexpr uint32_t kBombBank = 0x7F, kObjectBank = 0x7E;
constexpr uint16_t kBombCell = 0x0A, kBombGfx = 0x02;
constexpr uint16_t kBombBusy = 0x5000;         // flags of a bomb that is thrown or going off
constexpr uint32_t kScriptCursor = 0x79;
constexpr uint16_t kPlayerDying = 0x0008;      // bit of P1's first word
constexpr uint16_t kPlayerHearts = 0xEF;

// Calls into routines of the boss code that are not converted yet.   TODO(bosses)
namespace asm_ {
void run(uint32_t addr, uint16_t record) {
    g_cpu->x = record;
    SetM8(0);
    SetX8(0);
    CallLong(addr);
}
// Takes a bomb out of the list and the map (C0:E42E, then C0:DDF7 for its cell).
void remove_bomb(uint16_t bomb, uint16_t a) {
    wram::u16(0x6A) = bomb;
    wram::u8(0x6C) = kBombMark;
    g_cpu->a = a;
    uint16_t keep = wram::u16(0x70);    // C0:E42E leaves the bomb's owner there
    uint8_t keep_bank = wram::u8(0x72);
    CallLong(0xC0E42E);
    wram::u16(0x70) = keep;
    wram::u8(0x72) = keep_bank;
}
void restore_bomb_cell(uint16_t bomb) {
    wram::u16(0x42) = wram::u16(kBombBank << 16 | uint16_t(bomb + kBombCell));
    wram::u16(0x44) = wram::u16(kBombBank << 16 | uint16_t(bomb + kBombGfx));
    g_cpu->a = wram::u16(kBombBank << 16 | uint16_t(bomb + kBombGfx));
    g_cpu->y = 2;
    CallLong(0xC0DDF7);
}
void start_script(uint16_t rec, uint16_t script, uint8_t bank = kScriptBank) {
    wram::u16(0x6A) = script;
    wram::u8(0x6C) = bank;
    run(0xCCE49E, rec);
}
bool draw_animation_done(uint16_t rec) { run(0xCCE4BE, rec); return GetFlag(FC); }   // ObjSpriteDraw
void remove(uint16_t rec) { run(0xCCE70A, rec); }
uint16_t random() { run(0xCC5A92, 0); return g_cpu->a; }
// C:5A61  A random number below `range` (the high word of the product with a random word).
uint16_t random_below(uint16_t range) { g_cpu->y = range; run(0xCC5A61, 0); return g_cpu->a; }
// C:DCA5  Draw like C:E4BE, but into the buffer behind the player when the record is below it; true
// when the animation has run out.
bool draw_below_player(uint16_t rec) { run(0xCCDCA5, rec); return GetFlag(FC); }
void add_score(uint16_t hundreds) { g_cpu->a = hundreds; SetM8(0); CallLong(0xCC96AF); }
// C:DF53  The angle from the record to player 1, in sixteenths of the circle.
uint16_t angle_to_player(uint16_t rec) { run(0xCCDF53, rec); return g_cpu->a & 0xF; }
// C:DF53, then C:DED6 with the angle it left: the heading (+$2F, 16 steps) turns one step towards
// the player.
void turn_towards_player(uint16_t rec) {
    run(0xCCDF53, rec);
    run(0xCCDED6, rec);
}
void clear_scene_buffer(uint16_t rec) { run(0xCCA247, rec); }       // the 960 bytes at $7F1080
void sound_volume(uint16_t rec) { run(0xCC816F, rec); }
}  // namespace asm_

}  // namespace


// ---------------------------------------------------------------------------------------------
// Every boss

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
        asm_::remove_bomb(bomb, 0);
        asm_::restore_bomb_cell(bomb);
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
    asm_::remove_bomb(bomb, gone);
    if (!(wram::u16(object + kObjectKind) & kKindNoHit)) hit() = 0xFFFF;
    return Thrown::Hit;
}

// ---------------------------------------------------------------------------------------------
// The sun

namespace {
// The state routine each phase is: the game keeps the address in the record, so this table is the
// only place the ROM addresses live (the hook rows in game.c name the same ones).
constexpr uint16_t kSunState[] = {0x9A85, 0x9ABA, 0x9B54, 0x9BDD, 0x9CA7, 0x9D44, 0x9DB4};
constexpr uint16_t kSparkState[] = {0x9EE4, 0x9F37};

// The setup of the fight (C:97F0). Colours go to $7E:to (sixteen of them), the picture of the
// parts is a map of 8 x 16 tiles looked up in a table of words and written to the scene buffer,
// the tile blocks are uploaded to video memory.
struct Colours { uint32_t from; uint16_t to; };
constexpr Colours kSetupColours[] = {{0xC7886C, 0x2460}};
constexpr Colours kSceneColours[] = {{0xC9FB22, 0x2560}, {0xC9FAA2, 0x2580}, {0xC9FBA2, 0x25A0},
                                     {0xCAE454, 0x25E0}, {0xC1F61C, 0x25C0}};
constexpr uint32_t kSceneMap = 0xC77F32, kSceneMapWords = 0xC77FB2, kSceneBuffer = 0x7F1080;
constexpr uint16_t kSceneRows = 8, kSceneColumns = 16, kSceneRowStride = 0x40, kSceneRecord = 6;
struct TileBlock { uint32_t from; uint16_t video; };
constexpr TileBlock kTileUploads[SunBoss::kTileBlocks] = {
    {0xCA8910, 0x7000}, {0xCA865E, 0x7200}, {0xCA8A56, 0x7400}, {0xCAD2F3, 0x6C00}, {0xCAD6F5, 0x6E00},
    {0xCA8B80, 0x7A00}, {0xCA8F2E, 0x7C00}, {0xC39C0B, 0x7600}, {0xC39F2D, 0x7800}};
// Where C:E3E1 returns to after each upload (the setup goes on from there).
constexpr uint32_t kUploadReturn[SunBoss::kTileBlocks] = {0xCC98F3, 0xCC990B, 0xCC9923, 0xCC993B, 0xCC9953,
                                                          0xCC996B, 0xCC9983, 0xCC999B, 0xCC99B3};
constexpr uint32_t kTileUpload = 0xCCE3E1;
// The parts, in the order the original makes them: flare, glow, right hand, right arm (outer
// segment first), left hand, left arm.
constexpr uint16_t kSunParts[] = {0x9FC0, 0x9F51, 0xA1A2, 0xA089, 0xA070, 0xA055, 0xA1C2, 0xA0D4, 0xA0BB, 0xA0A2};
constexpr uint16_t kSunFirstPosition[2] = {0x0180, 0x0040};
constexpr uint8_t kSunFacingLeft = 0x80;
constexpr uint16_t kSunHitPoints = 0x0B, kSunIntroFrames = 0x0100;
}  // namespace

void SunBoss::enter(Phase p) const { set_state_address(kSunState[uint8_t(p)]); }

void SunBoss::intro() const {
    anchor_sprites();
    if (phase_timer() >= kIntroFlickerAbove) x() ^= kFlickerX;
    if (--phase_timer() != 0) return;
    walk_timer() = kFirstWalkFrames;
    wram::u16(wram::addr::PlayerCutsceneLock) = 0;
    enter(Phase::Walk);
}

void SunBoss::walk() const {
    if (walk_timer()) --walk_timer();
    move_along_facing(kWalkSpeed);
    if (checks()) return take_hit();
    if (!walk_timer()) {
        phase_timer() = kPauseFrames;
        enter(Phase::TurnPause);
        return;
    }
    watch_for_player();
}

void SunBoss::turn_pause() const {
    if (checks()) return take_hit();
    if (--phase_timer() == 0) {
        turn_around();
        walk_timer() = kWalkFrames;
        enter(Phase::Walk);
        return;
    }
    watch_for_player();
}

void SunBoss::strike() const {
    if (checks()) return take_hit();
    if (--strike_timer() != 0) return;
    strike_cooldown() = kStrikeCooldownFrames;
    seen_side() = 0;
    enter(walk_timer() ? Phase::Walk : Phase::TurnPause);
}

void SunBoss::hurt() const {
    anchor_sprites();
    spawn_sparks();
    hurt_tick({rom(kHurtFlashTable), rom(kHurtFlashRepeat)});
    touch_player(rom(kBodyBox));
    keep_alive_while_player_dies();
    if (hit_points()) {
        if (!hurt_timer()) restore_state();
        return;
    }
    start_dying();
}

void SunBoss::dying() const {
    dying_blink(kDeathBlinkBelow);
    anchor_sprites();
    spawn_sparks();
    if (--phase_timer() != 0) return;
    vanish(kFlashChild, kFadeFrames);
    enter(Phase::Fading);
}

// Gone from the screen; the stage ends when the timer runs out.
void SunBoss::fading() const {
    if (--phase_timer() != 0) return;
    end_stage();
}

// The checks of the phases that walk, pause and strike, in the original's order: draw offsets,
// sparks, thrown bombs, flames, the player touching the body. True when the body was hit.
bool SunBoss::checks() const {
    anchor_sprites();
    spawn_sparks();
    sense_thrown_bombs(rom(kBombBox));
    sense_flames(rom(kFlameSenseList));
    touch_player(rom(kBodyBox));
    return hit() != 0;
}

// Remember the phase, show the hurt flash.
void SunBoss::take_hit() const {
    save_state();
    enter(Phase::Hurt);
}

// Hit points gone: the player is frozen, the body stays where it is and the blast child starts.
void SunBoss::start_dying() const {
    begin_dying(kExplosionCallback, kDeathFrames);
    enter(Phase::Dying);
}

// While walking or pausing: once the cooldown is over and the player stands beside it, strike.
void SunBoss::watch_for_player() const {
    if (strike_cooldown()) {
        --strike_cooldown();
        return;
    }
    if (!sees_player()) return;
    strike_timer() = kStrikeFrames;
    enter(Phase::Strike);
}

// Two boxes beside the body (right first); the side the player is on is noted.
bool SunBoss::sees_player() const {
    for (auto [box, side] : {std::pair{kSightBoxRight, uint16_t(2)}, std::pair{kSightBoxLeft, uint16_t(1)}}) {
        if (box_has_player(box)) {
            seen_side() |= side;
            return true;
        }
    }
    return false;
}

// Below 5 hit points it throws a spark every 32 frames, below 3 every 8.
void SunBoss::spawn_sparks() const {
    uint16_t hp = hit_points();
    if (hp >= kSparkHitPoints) return;
    uint16_t every = hp < kFastSparkHitPoints ? 8 : 32;
    if (wram::u16(wram::addr::NmiCount) & (every - 1)) return;
    insert_child(rom(kSparkState[uint8_t(SunSpark::Phase::Appear)]), kSparkPriority);
}

// ---------------------------------------------------------------------------------------------
// The sparks

void SunSpark::enter(Phase p) const { set_state_address(kSparkState[uint8_t(p)]); }

// Somewhere within +-$20 of the boss controller's position (the sun's), a short animation.
void SunSpark::appear() const {
    uint16_t jitter_x = asm_::random() & (kSparkSpread - 1);
    x() = wram::u16(kBossController + 0x11) + jitter_x - kSparkSpread / 2;
    uint16_t jitter_y = asm_::random() & (kSparkSpread - 1);
    y() = wram::u16(kBossController + 0x14) + jitter_y - kSparkSpread / 2;
    u8(0x1E) = kSparkAnimLayer;
    u8(0x1D) = kSparkAnimSet;
    asm_::start_script(record(), kSparkScript);
    enter(Phase::Burn);
}

void SunSpark::burn() const {
    if (asm_::draw_animation_done(record())) asm_::remove(record());
}

// ---------------------------------------------------------------------------------------------
// The parts of the sun

void Boss::follow_controller() const {
    x() = wram::u16(kBossController + 0x11);
    y() = wram::u16(kBossController + 0x14);
}

bool Boss::draw() const { return asm_::draw_animation_done(record()); }

void Boss::start_animation(uint16_t script, uint8_t bank) const { asm_::start_script(record(), script, bank); }

void Boss::set_sprites(uint8_t layer, uint8_t sheet) const {
    u8(0x1E) = layer;
    u8(0x1D) = sheet;
}

void Boss::remove() const { asm_::remove(record()); }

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
    asm_::add_score(kDeathScore);
    spawn_child(rom(flash_child));
    asm_::clear_scene_buffer(record());
    asm_::sound_volume(record());
    x() = kOffScreenX;
    countdown() = fade_frames;
}

void Boss::end_stage() const {
    wram::u16(wram::addr::GameModeFlags) |= kGameModeStageEnd;
    wram::u16(wram::addr::BossStageClear) = 0xFFFF;
}

bool SunBoss::in_phase(Phase p) const { return state_address() == kSunState[uint8_t(p)]; }

namespace {
// C:E3D0  Sixteen colours.
void copy_colours(uint32_t to, uint32_t from) {
    for (uint16_t i = 0; i < kPaletteWords; ++i) wram::u16(to + 2 * i) = wram::rom16(from + 2 * i);
}
}  // namespace

// C:E32E  The picture of the parts: a map of bytes, each the index of a word of the table.
namespace {
void expand_scene_map(uint32_t map, uint32_t words, uint32_t buffer) {
    for (uint16_t row = 0; row < kSceneRows; ++row)
        for (uint16_t column = 0; column < kSceneColumns; ++column) {
            uint8_t index = wram::rom8(map);
            map = (map & 0xFF0000) | uint16_t(map + 1);   // (the pointer's bank stays)
            wram::u16(buffer + row * kSceneRowStride + 2 * column) = wram::rom16(words + 2 * index);
        }
}
}  // namespace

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

void SunBoss::prepare() const {
    wram::u16(wram::addr::PlayerCutsceneLock) = 0xFFFF;
    x() = kSunFirstPosition[0];
    y() = kSunFirstPosition[1];
    for (const Colours &c : kSetupColours) copy_colours(0x7E0000 | c.to, c.from);
    expand_scene_map(kSceneMap, kSceneMapWords, kSceneBuffer);
    anchor_sprites();
    for (const Colours &c : kSceneColours) copy_colours(0x7E0000 | c.to, c.from);
}

uint32_t SunBoss::upload_return(unsigned i) { return kUploadReturn[i]; }

// What C:E3E1 takes: the compressed tiles at [$6D] and the video address in $73.
void SunBoss::queue_tile_block(unsigned i) const {
    wram::u16(0x6D) = uint16_t(kTileUploads[i].from);
    wram::u8(0x6F) = uint8_t(kTileUploads[i].from >> 16);
    wram::u16(0x73) = kTileUploads[i].video;
}

Boss::Child SunBoss::begin() const {
    Child last{kNoRecord, 0};
    for (uint16_t part : kSunParts) last = spawn_child(rom(part));
    u8(0x0F) = kSunFacingLeft;
    hit_points() = kSunHitPoints;
    walk_timer() = 0;
    strike_timer() = 0;
    seen_side() = 0;
    strike_cooldown() = 0;
    phase_timer() = kSunIntroFrames;
    enter(Phase::Intro);
    return last;
}

// --- the glow (C:9F51)
void SunGlow::enter(Phase p) const { set_state_address(kPartState[uint8_t(p)]); }

void SunGlow::appear() const {
    set_sprites(kGlowLayer, kGlowSprites);
    start_animation(kGlowScript);
    enter(Phase::Follow);
}

void SunGlow::follow() const {
    follow_sun();
    draw();
    if (!SunBoss(kBossController).in_phase(SunBoss::Phase::Intro)) enter(Phase::Fade);
}

void SunGlow::fade() const {
    copy_colours(kScenePalette, kGlowPalette);
    asm_::remove(record());
}

// --- the flare (C:9FC0)
void SunFlare::enter(Phase p) const { set_state_address(kPartState[3 + uint8_t(p)]); }

void SunFlare::appear() const {
    set_sprites(kFlareLayer, kFlareSheet);
    start_animation(kFlareScripts[0]);
    charge_timer() = kFlareChargeFrames;
    enter(Phase::Charge);
}

void SunFlare::charge() const {
    draw();
    if (--charge_timer() != 0) return;
    start_animation(kFlareScripts[1]);
    sound::play(sound::Effect::SunFlare);
    enter(Phase::Burst);
}

void SunFlare::burst() const {
    follow_sun();
    if (!draw()) return;
    start_animation(kFlareScripts[2]);
    enter(Phase::Hold);
}

void SunFlare::hold() const {
    follow_sun();
    draw();
}

// --- limbs (C:A118)
// While the sun strikes, a limb on the side it saw the player on moves down: faster as the strike
// goes on, held, then released; a limb further out (a larger reach) moves more.
void SunLimb::swing() const {
    SunBoss sun(kBossController);
    if (!(sun.seen_side() & side() & 3)) return;
    uint16_t left = sun.strike_timer();
    if (left == 0) return;
    if (left == kSwingSoundAt && reach() == kHandReach) sound::play(sound::Effect::SunSwing);
    uint16_t amount;
    if (left >= kSwingFallingBelow) return;
    else if (left >= kSwingPlateauBelow) amount = kSwingFallingBelow - left;
    else if (left >= kSwingHoldBelow) amount = kSwingHold;
    else if (left >= kSwingStartBelow) amount = left - kSwingStartBelow;
    else return;
    uint16_t step = uint16_t(amount << 8);
    move_vertically(uint16_t(step * ((reach() & 3) + 1)));
}

void SunArm::appear(uint8_t index) const {
    const ArmKind &kind = kArms[index];
    side() = uint16_t(kind.side);
    reach() = kind.segment;
    start_animation(kind.script);
    set_sprites(kLimbLayer, kLimbSheet);
    set_state_address(kPartState[7]);
}

void SunArm::sway() const {
    follow_sun();
    swing();
    draw();
}

void SunHand::appear(SunSide which) const {
    bool right = which == SunSide::Right;
    offset_x() = right ? kHandSpan : uint16_t(-int16_t(kHandSpan));
    offset_y() = kHandDrop;
    side() = uint16_t(which);
    start_animation(kHandScript[right ? 0 : 1]);
    reach() = kHandReach;
    set_sprites(kLimbLayer, kLimbSheet);
    set_state_address(kPartState[10]);
}

// The contact box lies at the hand's offset from the sun's position.
void SunHand::strike() const {
    follow_sun();
    swing();
    draw();
    uint16_t home_x = x(), home_y = y();
    x() = uint16_t(home_x + offset_x());
    y() = uint16_t(home_y + offset_y());
    touch_player(rom(kHandBox));
    x() = home_x;
    y() = home_y;
}

// ---------------------------------------------------------------------------------------------
// The death blast (shared by the bosses)

namespace {
constexpr uint16_t kBlastFrames = 0x140;
constexpr uint16_t kBlastStates[] = {0xA90B, 0xA92E};
constexpr uint16_t kBlastSparkStates[] = {0xA9BE, 0xA9E3};
constexpr uint8_t kBlastSparkPriority = 0x40;
constexpr uint8_t kBlastSparkLayer = 0x0C, kBlastSparkSheet = 0x0C;
constexpr uint16_t kBlastSparkScript = 0xDADA;
constexpr uint16_t kBlastSkipBits = 0x06;       // frames with both of these bits set make no spark
constexpr uint16_t kBlastSoundMask = 0x0F;      // a sound every 16 frames
constexpr uint16_t kBlastAreaField = 0x30;      // +$30: the table of areas (24-bit pointer)
constexpr uint16_t kBlastAreaOffsets[] = {0, 2, 4, 6};   // range x, offset x, range y, offset y
}  // namespace

void Explosion::enter(Phase p) const { set_state_address(kBlastStates[uint8_t(p)]); }

void Explosion::start() const {
    countdown() = kBlastFrames;
    enter(Phase::Burst);
}

// Every other frame, but not on those with both of the bits 1 and 2 set, a spark appears at a
// random spot of the area; a sound on every 16th frame.
void Explosion::burst() const {
    if (--countdown() == 0) return remove();
    uint16_t left = countdown();
    if (left & 1) return;
    if ((left & kBlastSkipBits) == kBlastSkipBits) return;
    if (!(left & kBlastSoundMask)) sound::play(sound::Effect::BlastCrackle);
    Child spark = insert_child(rom(kBlastSparkStates[uint8_t(ExplosionSpark::Phase::Appear)]), kBlastSparkPriority);
    uint32_t area = wram::ptr24(uint32_t(record()) + kBlastAreaField);
    uint16_t at_x = asm_::random_below(wram::rom16(area + kBlastAreaOffsets[0]));
    wram::u16(spark.record + 0x11) = uint16_t(at_x - wram::rom16(area + kBlastAreaOffsets[1]) + x());
    uint16_t at_y = asm_::random_below(wram::rom16(area + kBlastAreaOffsets[2]));
    wram::u16(spark.record + 0x14) = uint16_t(at_y - wram::rom16(area + kBlastAreaOffsets[3]) + y());
    wram::u8(spark.record + 0x1E) = kBlastSparkLayer;
}

void ExplosionSpark::enter(Phase p) const { set_state_address(kBlastSparkStates[uint8_t(p)]); }

void ExplosionSpark::appear() const {
    u8(0x1D) = kBlastSparkSheet;
    start_animation(kBlastSparkScript);
    enter(Phase::Burn);
}

void ExplosionSpark::burn() const {
    if (draw()) remove();
}

// ---------------------------------------------------------------------------------------------
// The 2-8 boss

namespace {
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
constexpr uint16_t kMouthPictureWords = 0x0100;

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
constexpr uint8_t kLandedBombRange = 9;
constexpr uint16_t kLandedBombKind = 0x02;      // what the player's last bomb kind becomes (+$42)
constexpr uint16_t kBombMemoryTop = 0x4800;     // where a search of all 40 bomb slots ends

// The things round it.
constexpr uint16_t kPuffStates[] = {0xB286, 0xB2B1};
constexpr uint16_t kMarkerStates[] = {0xB2BC, 0xB2F1};
constexpr uint16_t kFaceStates[] = {0xB30B, 0xB336};
constexpr uint8_t kPuffLayer = 0x04, kPuffSheet = 0x12, kFaceLayer = 0x06, kFaceSheet = 0x14;
constexpr uint16_t kPuffScript = 0xC89E, kMarkerScript = 0xC8CB, kFaceScript = 0xC8E1;
constexpr uint8_t kFlashScriptBank = 0xC7;
constexpr DeathFlash::Look kDropperFlashLook = {0x0A, 0x1E, 0x7300, 0x7319, true, {0xAFA3, 0xAFD6, 0xB003}};
constexpr DeathFlash::Look kRobotFlashLook = {0x0A, 0x08, 0xFACD, 0xFB62, false, {0xC40F, 0xC43A, 0xC467}};
constexpr uint16_t kFlashBlinkFrames = 0x40;
constexpr uint32_t kBossMusicPack = 0xC3A273;
constexpr uint8_t kBossMusicEnd = 0x02;         // raw sound command that ends the fight's sounds

// The tile blocks of the head's setup, where each upload returns to, the colours and the map.
constexpr Colours kDropperSetupColours[] = {{0xC797E6, 0x2460}};
constexpr Colours kDropperSceneColours[] = {{0xC9FBC2, 0x2560}, {0xC1F63C, 0x2580}, {0xCAE494, 0x25A0},
                                            {0xCAE454, 0x25E0}, {0xC1F63C, 0x25C0}};
constexpr uint32_t kDropperSceneMap = 0xCAE976;
constexpr TileBlock kDropperTileUploads[BombDropper::kTileBlocks] = {
    {0xCA911C, 0x7000}, {0xCA94AE, 0x7200}, {0xCA9840, 0x7400},
    {0xC4F4C3, 0x7E00}, {0xCAD2F3, 0x6C00}, {0xCAD6F5, 0x6E00}};
constexpr uint32_t kDropperUploadReturn[BombDropper::kTileBlocks] = {0xCCAAF1, 0xCCAB09, 0xCCAB21, 0xCCAB39, 0xCCAB51, 0xCCAB69};

// ---------------------------------------------------------------------------------------------
// The 4-8 robot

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
        uint32_t spot = rom(kDropperSpots) + (asm_::random() & kDropperSpotMask);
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

// ---------------------------------------------------------------------------------------------
// What the head throws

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
    uint16_t pick = offset_pick() ? offset_pick() : uint16_t(asm_::random() & kLandingRandomMask);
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

namespace {
// C:B1FB  A bomb of the player is put on the cell, about to go off. When all the slots are taken
// the bomb is the (nonexistent) one past the last, and what the callers do to it goes there.
bombs::Bomb put_down_bomb(player::Player owner, uint16_t cell, uint16_t gfx) {
    std::optional<bombs::Bomb> slot = bombs::Bomb::allocate();
    bombs::Bomb bomb = slot ? *slot : bombs::Bomb(kBombMemoryTop);
    if (slot) {
        owner.u8(player::off::LastBombKind) = kLandedBombKind;
        bomb.state() = uint16_t((bomb.state() & 0xFF00) | bombs::state::Live | kLandedBombKind);
        bomb.gfx() = gfx;
        bomb.fuse() = 1;
        bomb.owner() = uint8_t(owner.number());
        bomb.attr() = 4;
        uint16_t serial = uint16_t(owner.u16(player::off::Serial) + 1);
        owner.u16(player::off::Serial) = serial;
        wram::u8(bomb.base() + 5) = uint8_t(serial);
        bomb.timer() = 1;
        bomb.frame() = 0;
        bomb.cell() = cell;
        wram::tile(cell) = tile::BombTicking;
        bomb.range() = kLandedBombRange;
    }
    return bomb;
}

// What the boss bombs do once it is down: it counts as placed and its blast is worked out like a
// placed bomb's.
void set_off_put_down_bomb(player::Player owner, bombs::Bomb bomb) {
    ++owner.u8(player::off::Placed);
    bombs::light_cell(bomb);
    for (bombs::Side s : {bombs::Side::Up, bombs::Side::Down, bombs::Side::Left, bombs::Side::Right}) bomb.extend(s);
}
}  // namespace

// It lands: a bomb of the player the record belongs to is put on the cell, about to go off.
void DroppedBomb::land() const {
    player::Player owner(u16(0x2A));
    uint16_t cell = stage::Map::cell_at(uint16_t(x()), uint16_t(y()));
    uint16_t gfx = stage::Map::gfx_index_at(uint16_t(x()), uint16_t(y()));
    set_off_put_down_bomb(owner, put_down_bomb(owner, cell, gfx));
    remove();
}

// ---------------------------------------------------------------------------------------------
// The small things round the head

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

void DeathFlash::enter(Phase p) const { set_state_address(look_.states[uint8_t(p)]); }

void DeathFlash::appear() const {
    set_sprites(look_.layer, look_.sheet);
    start_animation(look_.first_script, kFlashScriptBank);
    if (look_.at_rest_position) x() = wram::u16(kBossController + 0x1A);
    enter(Phase::First);
}

void DeathFlash::first() const {
    if (!asm_::draw_below_player(record())) return;
    start_animation(look_.second_script, kFlashScriptBank);
    blink_timer() = kFlashBlinkFrames;
    enter(Phase::Second);
}

// Blinks (drawn on every other frame) for a while, then the fight's music is replaced and the
// record is gone.
void DeathFlash::second() const {
    if (blink_timer()) {
        --blink_timer();
        if (blink_timer() & 1) asm_::draw_below_player(record());
        return;
    }
    if (look_.ends_music) {
        sound::upload_music_pack(kBossMusicPack);
        sound::send_raw(kBossMusicEnd);
    }
    remove();
}

// ---------------------------------------------------------------------------------------------
// The 4-8 robot

void RobotArena::prepare() const {
    wram::u16(wram::addr::PlayerCutsceneLock) = 0xFFFF;
    asm_::clear_scene_buffer(record());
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
    asm_::draw_below_player(record());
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
    direction() = wram::rom16(rom(kRobotDirections) + 2 * asm_::angle_to_player(record()));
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
    asm_::draw_below_player(record());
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
    asm_::add_score(kRobotDeathScore);
    Child flash = spawn_child(rom(kRobotFlashLook.states[uint8_t(DeathFlash::Phase::Appear)]));
    asm_::sound_volume(record());
    wram::u16(flash.record + 0x11) = rest_x();     // (the white-out starts where the body died)
    countdown() = kRobotFadeFrames;
    enter(Phase::Fading);
}

void Robot::fading() const {
    if (--countdown() != 0) return;
    end_stage();
}

// ---------------------------------------------------------------------------------------------
// The bomb the robot puts down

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

// ---------------------------------------------------------------------------------------------
// The 5-8 final boss

namespace {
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
constexpr uint32_t kPlayerPose = 0xC13ACC;      // C1:3ACC  on a world's last stages ($1A & $F >= 6) the player stops in its pose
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
// The arm.
constexpr uint16_t kArmState[] = {0xD5A3, 0xD5CE, 0xD5FC, 0xD647, 0xD6CA, 0xD733, 0xD770, 0xD7A4};
constexpr uint8_t kArmLayer = 0x04, kArmSheet = 0x10;
constexpr uint16_t kArmScripts[] = {0xD08C, 0xD091, 0xD0CB, 0xD0AE, 0xD0D0, 0xD0D5, 0xD0E2};   // hang, drop, swing, lift, sink, fall, gone
constexpr uint16_t kArmDropSteps = 0x10, kArmHoldDrop = 0x10, kArmLiftBelow = 0x11;
constexpr uint16_t kBallEvery = 0x3F, kBallAt = 0x20;   // a ball when (volley - $20) & $3F is 0
constexpr uint16_t kBallFirst = 0xD7C6;
constexpr uint8_t kBallPriority = 0x60;
// The head and its beam.
constexpr uint16_t kHeadState[] = {0xDCF6, 0xDD21, 0xDD70, 0xDDA6, 0xDDE2, 0xDE13, 0xDE67};
constexpr uint16_t kBeamState[] = {0xDE83, 0xDEBD};
constexpr uint8_t kHeadLayer = 0x06, kHeadSheet = 0x14, kFallenHeadSheet = 0x1C;
constexpr uint16_t kHeadScripts[] = {0xD124, 0xE2B2, 0xE2B7, 0xE2C8, 0xE2D9};   // on the body, fallen, rising, flash, fade
constexpr uint16_t kHeadAbove = 0x0C, kFallenHead[2] = {0x80, 0x84};
constexpr uint16_t kHeadRiseFrames = 0x40, kHeadRiseSpeed = 0x80, kHeadRestFrames = 0x60;
constexpr uint16_t kHeadFlashFrames = 0x80, kHeadBeamAt = 0x0C, kHeadFadeFrames = 0x80, kHeadBlinkBelow = 0x40;
constexpr uint8_t kBeamLayer = 0x0A, kBeamSheet = 0x1C;
constexpr uint16_t kBeamScript = 0xE2EA, kBeamAbove = 0x48, kBeamFrames = 0x0C, kBeamFall = 6;
// The balls.
constexpr uint16_t kBallState[] = {0xD7C6, 0xD813, 0xD849, 0xDA58, 0xDAA8};
constexpr uint8_t kBallLayer = 0x08, kBallSheet = 0x1A;
constexpr uint16_t kBallScript = 0xD28C;          // (bank $CA)
constexpr uint16_t kBallLife = 0x200, kBallFirstDirection = 2, kBallBlinkFrames = 0x10, kBallY = 0x78;
constexpr uint16_t kBallColumn = 0xFFE0;
constexpr uint8_t kBallTakeOverPriority = 0xA0;
constexpr uint8_t kBallBlinkOrigin[] = {0x10, 0x30};   // +$0E on even / odd frames of the blink
constexpr uint16_t kBallFieldsFrom = 0x20, kBallFieldWords = 0x10;
constexpr uint16_t kBallSpeeds = 0xDC19;          // (x, y) by direction
constexpr uint16_t kBallAhead = 0xDC29;           // the point looked at ahead, by direction
constexpr uint16_t kBallLanes = 0xDC39;           // 3 boxes by direction: ahead, to its right, to its left
constexpr uint16_t kBallLaneBoxes = 24, kBallBox = 8;
constexpr uint16_t kBallScripts = 0xDC99;         // a 24-bit animation by direction
constexpr uint16_t kBallTouchBox = 0xDC11;
constexpr uint16_t kBallAimFrames = 0x20, kBallTurnAt = 0x10, kBallTurns = 4;
constexpr uint16_t kBallFlickerBelow = 0x20, kBallFlickerBit = 2, kBallHurryFrom = 0x40, kBallHurried = 0x3C;
constexpr uint16_t kBallStuck = 0xFFFF;
constexpr uint16_t kHardBlockTiles[] = {0xC6, 0xC5};
}  // namespace

namespace {
// C:E998  A palette starts to fade towards the 16 colours at `to`, `speed` frames a step (the slots
// at $7F1000, 8 bytes a palette).
void start_palette_fade(uint8_t palette, uint32_t to, uint8_t speed) {
    constexpr uint32_t kFadeSlots = 0x7F1000;
    constexpr uint8_t kFadeSteps = 0x20, kFadeOn = 1;
    uint32_t slot = kFadeSlots + uint16_t((palette & 0xF) * 8);
    wram::u8(slot) = uint8_t(to);
    wram::u8(slot + 1) = speed;
    wram::u8(slot + 2) = kFadeSteps;
    wram::u8(slot + 3) = kFadeOn;
    wram::u16(slot + 6) = uint16_t(to >> 8);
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
    for (uint8_t palette : kFadeOutPalettes) start_palette_fade(palette, kDarkColours, kFadeOutSpeed);
}

// C:CDE3
void FinalBoss::fade_in_colours() const {
    for (const PaletteFade &f : kFadeInPalettes) start_palette_fade(f.palette, f.to, kFadeInSpeed);
}

// Form 1 breaks down while the blast plays: the music ends, the colours fade out, the bombs on the
// map go off; then the body and the player are put in place for the scene.
void FinalBoss::collapse_scene() const {
    wram::u16(wram::addr::BossForcedPad) = kPadNone;
    animate_by_hit_points();
    anchor();
    if (scene_timer() == kFadeOutAt) {
        fade_out_colours();
        asm_::sound_volume(record());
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
    asm_::run(kPlayerPose, record());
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
    asm_::run(kPlayerPose, record());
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
    if (box_has_player(kWaypointBox)) waypoint() = asm_::random() & 0xF;
    heading() = uint8_t(asm_::angle_to_player(record()));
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
    asm_::add_score(kFinalDeathScore);
    asm_::clear_scene_buffer(record());
    asm_::sound_volume(record());
    x() = kOffScreenX;
    countdown() = kSilenceFrames;
    enter(Phase::Silence);
}

void FinalBoss::silence() const {
    if (--countdown() != 0) return;
    countdown() = kEscapeFrames;
    blast_timer() = (asm_::random() & kBlastsMask) + kBlastsMin;
    enter(Phase::Escape);
}

// A direction at random, but not into the edge of the arena the player is near (the first edge
// found, in the order left, right, top, bottom); a refused pick takes the next one of the table.
void FinalBoss::pick_run_direction() const {
    uint16_t pick = asm_::random();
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
    for (uint16_t n = (wram::u16(wram::addr::BossFrameCount) & 3) + 1; n; --n) asm_::random();
    blast_timer() = (asm_::random() & kBlastsMask) + kBlastsMin;
    if (blast_timer() & kBlastsCrackle) sound::play(sound::Effect::BlastCrackle);
    Child left = insert_child(rom(kEscapeSpark), kEscapeSparkPriority);
    wram::u16(left.record + 0x11) = uint16_t(((asm_::random() & 0x3F) - 0x20) & 0xFF);
    wram::u16(left.record + 0x14) = asm_::random() & 0xFF;
    wram::u8(left.record + 0x1E) = kEscapeSparkLayer;
    Child right = insert_child(rom(kEscapeSpark), kEscapeSparkPriority);
    wram::u16(right.record + 0x11) = asm_::random() & 0xFF;
    uint16_t y = uint16_t(((asm_::random() & 0x7F) - 0x40) & 0xFF);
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
        run_timer() = (asm_::random() & kRunFramesMask) + kRunFramesMin;
        pick_run_direction();
    }
    wram::u16(wram::addr::BossForcedPad) = run_direction() | kPadNone;
    if (--blast_timer() == 0) scatter_blasts();
    if (countdown() == kEscapeFadeAt) fade_out_colours();
    if (--countdown() != 0) return;
    end_stage();
    enter(Phase::Over);
}

// ---------------------------------------------------------------------------------------------
// The arm

void FinalBossArm::enter(Phase p) const { set_state_address(kArmState[uint8_t(p)]); }

void FinalBossArm::appear() const {
    set_sprites(kArmLayer, kArmSheet);
    start_animation(kArmScripts[0]);
    enter(Phase::Hang);
}

void FinalBossArm::start_sinking() const {
    start_animation(kArmScripts[4]);
    enter(Phase::Sink);
}

namespace {
bool final_boss_in(FinalBoss::Phase p) { return FinalBoss(kBossController).in_phase(p); }
uint16_t volley_left() { return wram::u16(kBossController + 0x3C); }
}  // namespace

void FinalBossArm::hang() const {
    follow_controller();
    draw();
    if (final_boss_in(FinalBoss::Phase::Brighten)) {
        start_sinking();
        return;
    }
    if (!volley_left()) return;
    drop_step() = 0;
    enter(Phase::Drop);
}

void FinalBossArm::drop() const {
    follow_controller();
    y() += drop_step();
    draw();
    if (final_boss_in(FinalBoss::Phase::Brighten)) {
        start_sinking();
        return;
    }
    if (++drop_step() < kArmDropSteps) return;
    start_animation(kArmScripts[1]);
    enter(Phase::Hold);
}

// Down: it swings and lets a ball go every 64 frames of the volley.
void FinalBossArm::hold() const {
    follow_controller();
    y() += kArmHoldDrop;
    if (draw()) start_animation(kArmScripts[2]);
    if (final_boss_in(FinalBoss::Phase::Brighten)) {
        start_sinking();
        return;
    }
    if (!(uint16_t(volley_left() - kBallAt) & kBallEvery)) insert_child(rom(kBallFirst), kBallPriority);
    if (volley_left() >= kArmLiftBelow) return;
    start_animation(kArmScripts[3]);
    enter(Phase::Lift);
}

void FinalBossArm::lift() const {
    follow_controller();
    y() += volley_left();
    draw();
    if (final_boss_in(FinalBoss::Phase::Brighten)) {
        start_sinking();
        return;
    }
    if (volley_left()) return;
    start_animation(kArmScripts[0]);
    enter(Phase::Hang);
}

void FinalBossArm::sink() const {
    follow_controller();
    y() += kArmHoldDrop;
    draw();
    if (!final_boss_in(FinalBoss::Phase::Descend)) return;
    start_animation(kArmScripts[5]);
    enter(Phase::Fall);
}

void FinalBossArm::fall() const {
    follow_controller();
    y() += kArmHoldDrop;
    if (!draw()) return;
    start_animation(kArmScripts[6]);
    enter(Phase::Gone);
}

void FinalBossArm::gone() const {
    follow_controller();
    y() += kArmHoldDrop;
    draw();
    if (final_boss_in(FinalBoss::Phase::Reform)) remove();
}

// ---------------------------------------------------------------------------------------------
// The head and its beam

void FinalBossHead::enter(Phase p) const { set_state_address(kHeadState[uint8_t(p)]); }

void FinalBossHead::appear() const {
    set_sprites(kHeadLayer, kHeadSheet);
    start_animation(kHeadScripts[0]);
    enter(Phase::Watch);
}

void FinalBossHead::watch() const {
    follow_controller();
    y() -= kHeadAbove;
    draw();
    if (!final_boss_in(FinalBoss::Phase::Brighten)) return;
    u8(0x1D) = kFallenHeadSheet;
    start_animation(kHeadScripts[1]);
    x() = kFallenHead[0];
    y() = kFallenHead[1];
    enter(Phase::Fallen);
}

void FinalBossHead::fallen() const {
    draw();
    if (!final_boss_in(FinalBoss::Phase::Hold)) return;
    start_animation(kHeadScripts[2]);
    timer() = kHeadRiseFrames;
    enter(Phase::Rise);
}

void FinalBossHead::rise() const {
    move_vertically(kHeadRiseSpeed);
    draw();
    if (--timer() != 0) return;
    start_animation(kHeadScripts[1]);
    timer() = kHeadRestFrames;
    enter(Phase::Rest);
}

void FinalBossHead::rest() const {
    draw();
    if (--timer() != 0) return;
    start_animation(kHeadScripts[3]);
    timer() = kHeadFlashFrames;
    enter(Phase::Flash);
}

void FinalBossHead::flash() const {
    draw();
    if (timer() == kHeadBeamAt) {
        spawn_child(rom(kBeamState[uint8_t(FinalBossBeam::Phase::Appear)]));
        sound::play(sound::Effect::HeadBeam);
    }
    if (--timer() != 0) return;
    start_animation(kHeadScripts[4]);
    timer() = kHeadFadeFrames;
    enter(Phase::Fade);
}

// Blinks out (drawn on odd frames only, at the end), then is gone.
void FinalBossHead::fade() const {
    if (--timer() == 0) {
        remove();
        return;
    }
    if (timer() < kHeadBlinkBelow && !(timer() & 1)) return;
    draw();
}

void FinalBossBeam::enter(Phase p) const { set_state_address(kBeamState[uint8_t(p)]); }

void FinalBossBeam::appear() const {
    set_sprites(kBeamLayer, kBeamSheet);
    start_animation(kBeamScript);
    y() -= kBeamAbove;
    timer() = kBeamFrames;
    enter(Phase::Fall);
}

void FinalBossBeam::fall() const {
    y() += kBeamFall;
    draw();
    if (--timer() == 0) remove();
}

// ---------------------------------------------------------------------------------------------
// The balls

void FinalBall::enter(Phase p) const { set_state_address(kBallState[uint8_t(p)]); }

void FinalBall::drop() const {
    set_sprites(kBallLayer, kBallSheet);
    life() = kBallLife;
    direction() = kBallFirstDirection;
    aim_timer() = kBallTurnAt;
    x() &= kBallColumn;
    y() = kBallY;
    start_animation(kBallScript);
    blink_timer() = kBallBlinkFrames;
    enter(Phase::Blink);
}

// It blinks (and rolls); at the end a record of a later priority takes over and this one is gone.
void FinalBall::blink() const {
    if (blink_timer()) {
        if (--blink_timer() == 0) {
            Child next = insert_child(rom(kBallState[uint8_t(Phase::TakeOver)]), kBallTakeOverPriority);
            wram::u16(next.record + 0x30) = record();
            enter(Phase::HandOver);
            return;
        }
        u8(0x0E) = kBallBlinkOrigin[blink_timer() & 1];
    }
    roll();
}

void FinalBall::take_over() const {
    set_sprites(kBallLayer, kBallSheet);
    uint16_t from = uint16_t(blink_timer() + kBallFieldsFrom), to = uint16_t(record() + kBallFieldsFrom);
    for (uint16_t i = 0; i < kBallFieldWords; ++i) wram::u16(uint16_t(to + 2 * i)) = wram::u16(uint16_t(from + 2 * i));
    start_animation(kBallScript);
    enter(Phase::Roll);
}

void FinalBall::move() const {
    uint32_t speed = rom(kBallSpeeds) + uint16_t((direction() & 3) * 4);
    move_horizontally(wram::rom16(speed));
    move_vertically(wram::rom16(speed + 2));
}

// C:D9C7  The tile under the point is a lit bomb or a hard block.
bool FinalBall::blocked_ahead() const {
    uint16_t tile = stage::Map::tile_under(x(), y()).tile;
    return tile == tile::BombTicking || tile == kHardBlockTiles[0] || tile == kHardBlockTiles[1];
}

// C:D9F0  The point 16 px ahead is blocked: it turns clockwise, up to four times; blocked all
// round, it stops and hurries its end.
void FinalBall::avoid_obstacles() const {
    turns_left() = kBallTurns;
    for (;;) {
        uint16_t keep_x = x(), keep_y = y();
        uint32_t ahead = rom(kBallAhead) + uint16_t((direction() & 3) * 4);
        x() += wram::rom16(ahead);
        y() += wram::rom16(ahead + 2);
        bool blocked = blocked_ahead();
        y() = keep_y;
        x() = keep_x;
        if (!blocked) return;
        direction() = (direction() + 1) & 3;
        if (--turns_left()) continue;
        stuck() = kBallStuck;
        if (life() >= kBallHurryFrom) life() = kBallHurried;
        return;
    }
}

namespace {
uint32_t ball_script(uint16_t direction) { return wram::rom24(rom(kBallScripts) + uint16_t((direction & 3) * 3)); }
}  // namespace

// Every 32 frames: keep going while the player is in the lane ahead, turn towards a side lane the
// player is in, else go any way.
void FinalBall::aim() const {
    aim_timer() = kBallAimFrames;
    uint16_t lanes = uint16_t(kBallLanes + (direction() & 3) * kBallLaneBoxes);
    if (!box_has_player(lanes)) {
        if (box_has_player(uint16_t(lanes + kBallBox))) direction() = (direction() + 1) & 3;
        else if (box_has_player(uint16_t(lanes + 2 * kBallBox))) direction() = (direction() - 1) & 3;
        else direction() = asm_::random() & 3;
    }
    avoid_obstacles();
    uint32_t script = ball_script(direction());
    start_animation(uint16_t(script), uint8_t(script >> 16));
}

// Half way to the next aim it looks ahead again (a new animation only for a new direction).
void FinalBall::steer() const {
    avoid_obstacles();
    uint32_t script = ball_script(direction());
    if (uint16_t(u16(0x08) - 1) != uint16_t(script)) start_animation(uint16_t(script), uint8_t(script >> 16));
}

// Drawn (blinking at the end of its life), deadly to touch; once form 1 is beaten it hurries.
void FinalBall::draw_and_age() const {
    if (life() >= kBallFlickerBelow || (life() & kBallFlickerBit)) asm_::draw_below_player(record());
    touch_player(rom(kBallTouchBox));
    if (final_boss_in(FinalBoss::Phase::Collapse) && life() >= kBallHurryFrom) life() = kBallHurried;
    if (--life() == 0) remove();
}

// Blocked all round it waits; else it moves, aims every 32 frames and looks ahead half way.
void FinalBall::roll() const {
    if (stuck()) {
        --stuck();
    } else {
        move();
        if (--aim_timer() == 0) aim();
        if (aim_timer() == kBallTurnAt) steer();
    }
    draw_and_age();
}

void FinalBall::roll_on() const {
    u8(0x0E) = kBallBlinkOrigin[0];
    roll();
}

// ---------------------------------------------------------------------------------------------
// The 3-8 boss

namespace {
constexpr uint16_t kBouncerState[] = {0xB4E9, 0xB549, 0xB6A4, 0xB6EF, 0xB76D, 0xB7E9, 0xB940, 0xBA1C, 0xBA83};
constexpr uint16_t kBouncerFirstPosition[2] = {0x0080, 0xFFC0};   // above the screen
constexpr uint16_t kBouncerHitPoints = 0x0B;
constexpr uint16_t kBouncerEyeFirst = 0xBCB6, kBouncerSeekerFirst = 0xBB15, kBouncerShotFirst = 0xBC29;
constexpr uint8_t kBouncerChildPriority = 0x60;
// Its picture: the maps (of bytes, each the index of a word of the table) for the plain body, the
// lowered one at the end of the descent, the ones it lets the ring / a seeker out with, the hurt
// one; the animation it plays while it chases.
constexpr uint32_t kBouncerWords = 0xCAF532;
constexpr uint32_t kBouncerPlain = 0xCAF0B2, kBouncerLowered = 0xCAF4B2, kBouncerRingMouth = 0xCAF132,
                   kBouncerSeekerMouth = 0xCAF1B2, kBouncerHurtFace = 0xCAF232;
constexpr uint16_t kBouncerChaseScene = 0xB8E4;
// The descent: it moves down at 0.5 px/frame while its timer is at $80 or more, lowers its face 7
// frames before the end.
constexpr uint16_t kBouncerDescentFrames = 0x180, kBouncerDescentMoveFrom = 0x80, kBouncerLowerAt = 7;
constexpr uint16_t kBouncerSpeed = 0x0080;     // 0.5 px/frame on each axis
constexpr uint16_t kBouncerBounceFrames = 0xC0, kBouncerHoldFrames = 0x80;
// The arena: it turns back when x is below $30 or from $D1 on, y below $30 or from $C1 on.
constexpr uint16_t kArenaLeft = 0x30, kArenaRight = 0xD1, kArenaTop = 0x30, kArenaBottom = 0xC1;
constexpr uint8_t kFacingLeft = 0x80, kFacingUp = 0x40;
// What it does when a bounce ends: 8 entries of 24-bit state pointers (the seeker or the ring),
// one picked by a random number.
constexpr uint16_t kBouncerStops = 0xB674;
constexpr uint16_t kRandomStopMask = 0x000E;
// The ring: 8 shots, each with its speed (x, y words) from this table of 8-byte entries.
constexpr uint16_t kRingShots = 8, kRingSpeeds = 0xE0EF, kRingSpeedStride = 8;
// The chase (a seeker sets its timer to $180): it shows its chase animation from $20 on, moves
// while the timer is between $40 and $FF, turning one step towards the player every 16 frames, at
// the speed of its heading (16 headings, x and y words).
constexpr uint16_t kChaseShowFrom = 0x20, kChaseMoveFrom = 0x40, kChaseMoveBelow = 0x100;
constexpr uint16_t kChaseTurnFrames = 0x10, kHeadingSpeeds = 0xE12F;
// Contact and senses: the body's box, the box thrown bombs hit it in, the flame points (the sun's).
constexpr uint16_t kBouncerBox = 0xB66C, kBouncerThrownBombBox = 0x97D0, kBouncerSensePoints = 0xA31E;
constexpr uint16_t kBouncerHurtFlashTable = 0xA801, kBouncerHurtFlashRepeat = 0xA80D;
// After a hurt flash the bounce lasts $C0 frames plus what is left of the stop; the original skips
// that when the saved state is C:B567, a point inside the bounce that is never a state.
constexpr uint16_t kNeverSavedState = 0xB567;
constexpr uint16_t kBouncerExplosionArea = 0xA8DB;
constexpr uint16_t kBouncerBlastFrames = 0x140, kBouncerBlinkBelow = 0x40, kBouncerFadeFrames = 0x140;
constexpr uint16_t kBouncerDeathScore = 400;     // in hundreds, as C:96AF counts
constexpr DeathFlash::Look kBouncerFlashLook = {0x0A, 0x1E, 0x732B, 0x7330, true, {0xBA9D, 0xBAD0, 0xBAFD}, false};
// The setup: its colours, the picture, five palettes and six tile blocks.
constexpr Colours kBouncerSetupColours[] = {{0xC7C41A, 0x2460}};
constexpr Colours kBouncerSceneColours[] = {{0xC9FBE2, 0x2560}, {0xC9FC02, 0x2580}, {0xC9FC22, 0x25A0},
                                            {0xCAE454, 0x25E0}, {0xC1F65C, 0x25C0}};
constexpr TileBlock kBouncerTileUploads[Bouncer::kTileBlocks] = {
    {0xCA99DA, 0x7000}, {0xCA9C54, 0x7200}, {0xCAA056, 0x7400},
    {0xCAD2F3, 0x6C00}, {0xCAD6F5, 0x6E00}, {0xC770A4, 0x7E00}};
constexpr uint32_t kBouncerUploadReturn[Bouncer::kTileBlocks] = {0xCCB442, 0xCCB45A, 0xCCB472, 0xCCB48A, 0xCCB4A2, 0xCCB4BA};
}  // namespace

void Bouncer::enter(Phase p) const { set_state_address(kBouncerState[uint8_t(p)]); }

void Bouncer::show_picture(uint32_t map) const { expand_scene_map(map, kBouncerWords, kSceneBuffer); }

void Bouncer::prepare() const {
    wram::u16(wram::addr::PlayerCutsceneLock) = 0xFFFF;
    x() = kBouncerFirstPosition[0];
    y() = kBouncerFirstPosition[1];
    for (const Colours &c : kBouncerSetupColours) copy_colours(0x7E0000 | c.to, c.from);
    show_picture(kBouncerPlain);
    anchor_sprites();
    for (const Colours &c : kBouncerSceneColours) copy_colours(0x7E0000 | c.to, c.from);
}

uint32_t Bouncer::upload_return(unsigned i) { return kBouncerUploadReturn[i]; }

void Bouncer::queue_tile_block(unsigned i) const {
    wram::u16(0x6D) = uint16_t(kBouncerTileUploads[i].from);
    wram::u8(0x6F) = uint8_t(kBouncerTileUploads[i].from >> 16);
    wram::u16(0x73) = kBouncerTileUploads[i].video;
}

Boss::Child Bouncer::begin() const {
    Child eye = spawn_child(rom(kBouncerEyeFirst));
    hit_points() = kBouncerHitPoints;
    hold_timer() = 0;
    bounce_timer() = kBouncerDescentFrames;
    u16(0x32) = 0;
    enter(Phase::Descend);
    return eye;
}

void Bouncer::move_along_vertical_facing(uint16_t speed) const {
    if (u8(0x0F) & kFacingUp) speed = uint16_t(-speed);
    move_vertically(speed);
}

void Bouncer::descend() const {
    if (bounce_timer() >= kBouncerDescentMoveFrom) move_vertically(kBouncerSpeed);
    anchor_sprites();
    if (bounce_timer() == kBouncerLowerAt) show_picture(kBouncerLowered);
    if (--bounce_timer() != 0) return;
    bounce_timer() = kBouncerBounceFrames;
    wram::u16(wram::addr::PlayerCutsceneLock) = 0;
    enter(Phase::Bounce);
}

void Bouncer::checks() const {
    anchor_sprites();
    sense_thrown_bombs(rom(kBouncerThrownBombBox));
    sense_flames(rom(kBouncerSensePoints));
    touch_player(rom(kBouncerBox));
}

// At an edge it turns back and makes the step it made once more the other way.
void Bouncer::keep_inside_arena() const {
    if (x() < kArenaLeft) {
        u8(0x0F) &= uint8_t(~kFacingLeft);
        move_along_facing(kBouncerSpeed);
    } else if (x() >= kArenaRight) {
        u8(0x0F) |= kFacingLeft;
        move_along_facing(kBouncerSpeed);
    }
    if (y() < kArenaTop) {
        u8(0x0F) &= uint8_t(~kFacingUp);
        move_along_vertical_facing(kBouncerSpeed);
    } else if (y() >= kArenaBottom) {
        u8(0x0F) |= kFacingUp;
        move_along_vertical_facing(kBouncerSpeed);
    }
}

void Bouncer::bounce() const {
    show_picture(kBouncerPlain);
    move_along_facing(kBouncerSpeed);
    move_along_vertical_facing(kBouncerSpeed);
    checks();
    keep_inside_arena();
    if (chase_timer()) return start_chase();
    if (hit()) return take_hit();
    if (bounce_timer()) {
        --bounce_timer();
        return;
    }
    // The stop is picked at random; the pointer is copied as two overlapping words (+0..1, +1..2).
    uint16_t pick = asm_::random() & kRandomStopMask;
    uint32_t entry = rom(kBouncerStops) + uint16_t(pick + (pick >> 1));
    u16(0) = wram::rom16(entry);
    u16(1) = wram::rom16(entry + 1);
}

void Bouncer::let_out_seeker() const {
    show_picture(kBouncerSeekerMouth);
    insert_child(rom(kBouncerSeekerFirst), kBouncerChildPriority);
    hold_timer() = kBouncerHoldFrames;
    enter(Phase::Hold);
    hold();
}

// The stop's timer counts the shots made.
void Bouncer::let_out_ring() const {
    show_picture(kBouncerRingMouth);
    hold_timer() = 0;
    do {
        Child shot = insert_child(rom(kBouncerShotFirst), kBouncerChildPriority);
        uint32_t speed = rom(kRingSpeeds) + uint16_t((hold_timer() & (kRingShots - 1)) * kRingSpeedStride);
        wram::u16(shot.record + 0x34) = wram::rom16(speed);
        wram::u16(shot.record + 0x36) = wram::rom16(speed + 2);
        ++hold_timer();
    } while (hold_timer() < kRingShots);
    hold_timer() = kBouncerHoldFrames;
    enter(Phase::Hold);
    hold();
}

void Bouncer::hold() const {
    checks();
    if (chase_timer()) return start_chase();
    if (hit()) return take_hit();
    if (--hold_timer() != 0) return;
    bounce_timer() = kBouncerBounceFrames;
    enter(Phase::Bounce);
}

void Bouncer::start_chase() const {
    turn_timer() = 1;
    scene_step() = 0;
    scene_delay() = 0;
    enter(Phase::Chase);
}

void Bouncer::head_for_player() const { asm_::turn_towards_player(record()); }

void Bouncer::chase() const {
    if (chase_timer() >= kChaseShowFrom) animate_scene(rom(kBouncerChaseScene), kBouncerWords);
    checks();
    if (chase_timer() < kChaseMoveBelow) {
        if (chase_timer() == kChaseShowFrom) show_picture(kBouncerPlain);
        if (chase_timer() >= kChaseMoveFrom) {
            if (--turn_timer() == 0) {
                turn_timer() = kChaseTurnFrames;
                head_for_player();
            }
            uint32_t speed = rom(kHeadingSpeeds) + uint16_t((u8(0x2F) & 0xF) * 4);
            move_horizontally(wram::rom16(speed));
            move_vertically(wram::rom16(speed + 2));
        }
    }
    if (hit()) return take_hit();
    if (--chase_timer() != 0) return;
    bounce_timer() = kBouncerBounceFrames;
    enter(Phase::Bounce);
}

void Bouncer::take_hit() const {
    save_state();
    if (u16(3) != kBouncerState[uint8_t(Phase::Chase)]) show_picture(kBouncerHurtFace);
    enter(Phase::Hurt);
}

void Bouncer::hurt() const {
    if (u16(3) == kBouncerState[uint8_t(Phase::Chase)]) animate_scene(rom(kBouncerChaseScene), kBouncerWords);
    anchor_sprites();
    hurt_tick({rom(kBouncerHurtFlashTable), rom(kBouncerHurtFlashRepeat)});
    touch_player(rom(kBouncerBox));
    keep_alive_while_player_dies();
    if (!hit_points()) {
        begin_dying(kBouncerExplosionArea, kBouncerBlastFrames);
        enter(Phase::Dying);
        return;
    }
    if (hurt_timer()) return;
    if (chase_timer()) return start_chase();
    if (u16(3) != kNeverSavedState) bounce_timer() = uint16_t(kBouncerBounceFrames + hold_timer());
    enter(Phase::Bounce);
}

void Bouncer::dying() const {
    dying_blink(kBouncerBlinkBelow);
    anchor_sprites();
    if (--countdown() != 0) return;
    asm_::add_score(kBouncerDeathScore);
    spawn_child(rom(kBouncerFlashLook.states[uint8_t(DeathFlash::Phase::Appear)]));
    asm_::clear_scene_buffer(record());
    asm_::sound_volume(record());
    countdown() = kBouncerFadeFrames;
    enter(Phase::Fading);
}

void Bouncer::fading() const {
    if (--countdown() != 0) return;
    end_stage();
}

// ---------------------------------------------------------------------------------------------
// What the 3-8 boss lets out, and its eye

namespace {
constexpr uint16_t kShotState[] = {0xBC29, 0xBC5C};
constexpr uint16_t kSeekerState[] = {0xBB15, 0xBB56, 0xBC03};
constexpr uint16_t kEyeState[] = {0xBCB6, 0xBCEC, 0xBD41};
constexpr uint16_t kPartBox = 0xBC21;            // contact with the player (shots and seekers)
// The screen a part may be on: x and y from -$10 to $FF (tested with $1000 added).
constexpr uint16_t kScreenBias = 0x1000, kScreenFrom = 0x0FF0, kScreenTo = 0x1100;
constexpr uint8_t kShotLayer = 0x04, kShotSheet = 0x10;
constexpr uint16_t kShotScript = 0xC904, kShotOffsetX = 0x10;
constexpr uint8_t kSeekerLayer = 0x06, kSeekerSheet = 0x12;
constexpr uint8_t kSeekerFirstHeading = 0x0C;    // up (in sixteenths of the circle)
constexpr uint16_t kSeekerScript = 0xC96B, kSeekerBurstScript = 0xC97C, kSeekerOffsetX = 0x10;
constexpr uint16_t kSeekerTurnFrames = 0x10, kSeekerFirstTurn = 0x18, kSeekerLife = 0x140;
constexpr uint16_t kChaseFrames = 0x180;          // the body's chase a burst seeker starts
constexpr uint8_t kEyeLayer = 0x08, kEyeSheet = 0x14, kEyeDrawFlags = 0x20;
constexpr uint16_t kEyeScript = 0xCA02, kEyeOpenFrames = 0x180;
// While it opens, from $60 frames before the end, every 8 frames the next of its looks (24-bit
// script pointers).
constexpr uint16_t kEyeOpeningFrom = 0x61, kEyeOpeningStep = 7, kEyeOpeningMask = 0x78, kEyeOpening = 0xBDBD;
// It looks at the player every 16 frames (by the frame counter in $36): 8 looks by the angle, from
// one table or (the body chases) the other; the hurt look while the body flashes.
constexpr uint16_t kFrameCounter = 0x36, kEyeLookEvery = 0x0F;
constexpr uint16_t kEyeLooks = 0xBDC3, kEyeChaseLooks = 0xBDED, kEyeHurtScript = 0xCA16;
constexpr uint16_t kAngleRound = 8, kAngleEighths = 0x0E;
}  // namespace

bool Bouncer::in_phase(Phase p) const { return state_address() == kBouncerState[uint8_t(p)]; }

bool BouncerPart::left_screen() const {
    uint16_t sx = uint16_t(x() + kScreenBias), sy = uint16_t(y() + kScreenBias);
    return sx < kScreenFrom || sx >= kScreenTo || sy < kScreenFrom || sy >= kScreenTo;
}

void BouncerShot::enter(Phase p) const { set_state_address(kShotState[uint8_t(p)]); }

void BouncerShot::appear() const {
    set_sprites(kShotLayer, kShotSheet);
    x() = uint16_t(x() + kShotOffsetX);
    start_animation(kShotScript);
    enter(Phase::Fly);
}

void BouncerShot::fly() const {
    move_horizontally(u16(0x34));
    move_vertically(u16(0x36));
    draw();
    touch_player(rom(kPartBox));
    if (left_screen()) remove();
}

void BouncerSeeker::enter(Phase p) const { set_state_address(kSeekerState[uint8_t(p)]); }

void BouncerSeeker::appear() const {
    u8(0x2F) = kSeekerFirstHeading;
    set_sprites(kSeekerLayer, kSeekerSheet);
    start_animation(kSeekerScript);
    x() = uint16_t(x() - kSeekerOffsetX);
    turn_timer() = kSeekerFirstTurn;
    life() = kSeekerLife;
    enter(Phase::Seek);
}

// (The original also tests the player against the part's box here and ignores the answer: the
// test leaves nothing but dead scratch.)
void BouncerSeeker::seek() const {
    if (life() && --turn_timer() == 0) {
        turn_timer() = kSeekerTurnFrames;
        asm_::turn_towards_player(record());
    }
    uint32_t speed = rom(kHeadingSpeeds) + uint16_t((u8(0x2F) & 0xF) * 4);
    move_horizontally(wram::rom16(speed));
    move_vertically(wram::rom16(speed + 2));
    draw();
    if (stage::Map::tile_under(x(), y()).tile == tile::Flame) {
        start_animation(kSeekerBurstScript);
        enter(Phase::Burst);
        return;
    }
    if (life()) {
        --life();
        return;
    }
    if (left_screen()) remove();
}

void BouncerSeeker::burst() const {
    if (!draw()) return;
    Bouncer body(kBossController);
    if (!body.chase_timer()) body.chase_timer() = kChaseFrames;
    remove();
}

void BouncerEye::enter(Phase p) const { set_state_address(kEyeState[uint8_t(p)]); }

void BouncerEye::appear() const {
    u8(0x0E) = kEyeDrawFlags;
    set_sprites(kEyeLayer, kEyeSheet);
    open_timer() = kEyeOpenFrames;
    start_animation(kEyeScript);
    enter(Phase::Open);
}

void BouncerEye::open() const {
    follow_controller();
    uint16_t left = open_timer();
    if (left < kEyeOpeningFrom && !(left & kEyeOpeningStep)) {
        uint16_t step = (left & kEyeOpeningMask) >> 3;
        uint32_t script = wram::rom24(rom(kEyeOpening) + uint16_t(3 * step));
        start_animation(uint16_t(script), uint8_t(script >> 16));
    }
    draw();
    if (--open_timer() != 0) return;
    enter(Phase::Watch);
}

void BouncerEye::watch() const {
    if (!(wram::u16(kFrameCounter) & kEyeLookEvery)) {
        uint16_t look = uint16_t(asm_::angle_to_player(record()) + kAngleRound) & kAngleEighths;
        uint16_t looks = Bouncer(kBossController).in_phase(Bouncer::Phase::Chase) ? kEyeChaseLooks : kEyeLooks;
        uint32_t script = wram::rom24(rom(looks) + uint16_t(look + (look >> 1)));
        start_animation(uint16_t(script), uint8_t(script >> 16));
    }
    if (Boss(kBossController).hurt_timer() && u16(0x08) != uint16_t(kEyeHurtScript + 1)) start_animation(kEyeHurtScript);
    follow_controller();
    draw();
}

// ---------------------------------------------------------------------------------------------
// The boss engine

namespace {
constexpr uint16_t kBossFirstStates[] = {0xB33F, 0xBE05, 0xC63D};
constexpr uint16_t kListHead = 0x1040, kListEndRecord = 0x1080;
constexpr uint16_t kIdleState = 0xEB8E;     // an empty routine: the list's ends run it
constexpr uint8_t kHeadPriority = 0x00, kEndPriority = 0xFF;
constexpr uint16_t kNoLink = 0x0000, kEndLink = 0xFFFF;
constexpr uint16_t kSpawnerField = 0x2A;    // the controller's pointer to the spawner object (24 bits)
constexpr uint32_t kFadeSlots = 0x7F1000;
constexpr uint16_t kFadeSlotCount = 0x10, kFadeSlotSize = 8, kPaletteSize = 0x20;
}  // namespace

void BossEngine::reset() {
    for (uint16_t r = kRecordsStart; r < kRecordsEnd; r += 2) wram::u16(r) = 0;
    wram::u16(kListHead) = kIdleState;
    wram::u8(kListHead + 2) = kBank;
    wram::u8(kListHead + kPriority) = kHeadPriority;
    wram::u16(kListHead + kNextLink) = kNoLink;
    wram::u16(kListHead + kPrevLink) = kListEndRecord;
    wram::u16(kListEndRecord) = kIdleState;
    wram::u8(kListEndRecord + 2) = kBank;
    wram::u8(kListEndRecord + kPriority) = kEndPriority;
    wram::u16(kListEndRecord + kNextLink) = kListHead;
    wram::u16(kListEndRecord + kPrevLink) = kEndLink;
}

void BossEngine::reset_palette_fades() {
    for (uint16_t i = 0; i < kFadeSlotCount; ++i) {
        uint32_t slot = kFadeSlots + i * kFadeSlotSize;
        wram::u16(slot) = 0;
        wram::u16(slot + 2) = 0;
        wram::u16(slot + 6) = 0;
        wram::u16(slot + 4) = uint16_t(i * kPaletteSize);
    }
}

void BossEngine::start(Kind boss, uint32_t spawner) {
    if (wram::u16(kBossController)) return;
    reset();
    reset_palette_fades();
    wram::u16(kBossController + kSpawnerField) = uint16_t(spawner);
    wram::u8(kBossController + kSpawnerField + 2) = uint8_t(spawner >> 16);
    wram::u16(kBossController) = kBossFirstStates[uint8_t(boss)];
    wram::u8(kBossController + 2) = kBank;
    wram::u16(wram::addr::BossStageClear) = 0;
    wram::u16(wram::addr::BossP1Invuln) = 0;
}

// ---------------------------------------------------------------------------------------------
// Hook adapters (game.c). The caller is the boss loop, which resets the register widths and reads
// nothing but X; the DP temporaries are dead scratch of this module.

namespace {
template <class T, class F>
void run_state_with(F state) {
    uint16_t record = g_cpu->x;
    state(T(record));
    dead_scratch_poison(DEAD_BOSSES);
    g_cpu->x = record;
    Ret_RTL();
}
template <class T, void (T::*state)() const>
void run_state() {
    run_state_with<T>([](const T &boss) { (boss.*state)(); });
}
// A state that also leaves what the shared routines it calls leave in the scratch.
template <class T, void (T::*state)() const, DeadOwner... owners>
void run_state_poisoning() {
    run_state_with<T>([](const T &boss) { (boss.*state)(); (dead_scratch_poison(owners), ...); });
}
// The states of the final boss and its parts leave what every shared routine they call leaves.
template <class T, void (T::*state)() const>
void run_final() {
    run_state_poisoning<T, state, DEAD_BOSS_HURT, DEAD_BOSS_FLAME, DEAD_BOSS_CHILD, DEAD_BOSS_BOX, DEAD_BOSS_SETUP>();
}
// The 3-8 boss and its parts: as the final boss's, and the tile lookup of the seeker.
template <class T, void (T::*state)() const>
void run_bouncer() {
    run_state_poisoning<T, state, DEAD_BOSS_HURT, DEAD_BOSS_FLAME, DEAD_BOSS_CHILD, DEAD_BOSS_BOX, DEAD_BOSS_SETUP,
                        DEAD_TILE_LOOKUP>();
}
template <void (DeathFlash::*state)() const>
void run_flash(const DeathFlash::Look &look) {
    uint16_t record = g_cpu->x;
    (DeathFlash(record, look).*state)();
    dead_scratch_poison(DEAD_BOSSES);
    g_cpu->x = record;
    Ret_RTL();
}
}  // namespace

namespace { void leave_insert(Boss::Child child); template <class B> void run_setup(uint32_t entry); }

extern "C" {
void Sun_Setup(void) { run_setup<SunBoss>(0xCC97F0); }
void Dropper_Setup(void) { run_setup<BombDropper>(0xCCA9EE); }
void Explosion_Start(void) { run_state<Explosion, &Explosion::start>(); }
void Explosion_Burst(void) { run_state<Explosion, &Explosion::burst>(); }
void ExplosionSpark_Appear(void) { run_state<ExplosionSpark, &ExplosionSpark::appear>(); }
void ExplosionSpark_Burn(void) { run_state<ExplosionSpark, &ExplosionSpark::burn>(); }
void Dropper_Intro(void) { run_state<BombDropper, &BombDropper::intro>(); }
void Dropper_Travel(void) { run_state<BombDropper, &BombDropper::travel>(); }
void Dropper_Drop(void) { run_state<BombDropper, &BombDropper::drop>(); }
void Dropper_Hurt(void) { run_state<BombDropper, &BombDropper::hurt>(); }
void Dropper_Dying(void) { run_state<BombDropper, &BombDropper::dying>(); }
void Dropper_Fading(void) { run_state<BombDropper, &BombDropper::fading>(); }
void DroppedBomb_Launch(void) { run_state<DroppedBomb, &DroppedBomb::launch>(); }
void DroppedBomb_Rise(void) { run_state<DroppedBomb, &DroppedBomb::rise>(); }
void DroppedBomb_Climb(void) { run_state<DroppedBomb, &DroppedBomb::climb>(); }
void DroppedBomb_Wait(void) { run_state<DroppedBomb, &DroppedBomb::wait>(); }
void DroppedBomb_Fall(void) { run_state<DroppedBomb, &DroppedBomb::fall>(); }
void DropMarker_Appear(void) { run_state<DropMarker, &DropMarker::appear>(); }
void DropMarker_Blink(void) { run_state<DropMarker, &DropMarker::blink>(); }
void LaunchPuff_Appear(void) { run_state<LaunchPuff, &LaunchPuff::appear>(); }
void LaunchPuff_Burn(void) { run_state<LaunchPuff, &LaunchPuff::burn>(); }
void DropperFace_Appear(void) { run_state<DropperFace, &DropperFace::appear>(); }
void DropperFace_Follow(void) { run_state<DropperFace, &DropperFace::follow>(); }
void DropperFlash_Appear(void) { run_flash<&DeathFlash::appear>(kDropperFlashLook); }
void DropperFlash_First(void) { run_flash<&DeathFlash::first>(kDropperFlashLook); }
void DropperFlash_Second(void) { run_flash<&DeathFlash::second>(kDropperFlashLook); }
void Robot_Setup(void) { run_setup<RobotArena>(0xCCBE05); }
void FinalBoss_Setup(void) { run_setup<FinalBoss>(0xCCC63D); }
void Bouncer_Setup(void) { run_setup<Bouncer>(0xCCB33F); }
void Bouncer_Descend(void) { run_bouncer<Bouncer, &Bouncer::descend>(); }
void Bouncer_Bounce(void) { run_bouncer<Bouncer, &Bouncer::bounce>(); }
void Bouncer_Seeker(void) { run_bouncer<Bouncer, &Bouncer::let_out_seeker>(); }
void Bouncer_Ring(void) { run_bouncer<Bouncer, &Bouncer::let_out_ring>(); }
void Bouncer_Hold(void) { run_bouncer<Bouncer, &Bouncer::hold>(); }
void Bouncer_Chase(void) { run_bouncer<Bouncer, &Bouncer::chase>(); }
void Bouncer_Hurt(void) { run_bouncer<Bouncer, &Bouncer::hurt>(); }
void Bouncer_Dying(void) { run_bouncer<Bouncer, &Bouncer::dying>(); }
void Bouncer_Fading(void) { run_bouncer<Bouncer, &Bouncer::fading>(); }
void BouncerFlash_Appear(void) { run_flash<&DeathFlash::appear>(kBouncerFlashLook); }
void BouncerFlash_First(void) { run_flash<&DeathFlash::first>(kBouncerFlashLook); }
void BouncerFlash_Second(void) { run_flash<&DeathFlash::second>(kBouncerFlashLook); }
void BouncerShot_Appear(void) { run_bouncer<BouncerShot, &BouncerShot::appear>(); }
void BouncerShot_Fly(void) { run_bouncer<BouncerShot, &BouncerShot::fly>(); }
void BouncerSeeker_Appear(void) { run_bouncer<BouncerSeeker, &BouncerSeeker::appear>(); }
void BouncerSeeker_Seek(void) { run_bouncer<BouncerSeeker, &BouncerSeeker::seek>(); }
void BouncerSeeker_Burst(void) { run_bouncer<BouncerSeeker, &BouncerSeeker::burst>(); }
void BouncerEye_Appear(void) { run_bouncer<BouncerEye, &BouncerEye::appear>(); }
void BouncerEye_Open(void) { run_bouncer<BouncerEye, &BouncerEye::open>(); }
void BouncerEye_Watch(void) { run_bouncer<BouncerEye, &BouncerEye::watch>(); }

void FinalBoss_Appear(void) { run_state_poisoning<FinalBoss, &FinalBoss::appear, DEAD_BOSS_SETUP>(); }
void FinalBoss_Patrol(void) { run_state_poisoning<FinalBoss, &FinalBoss::patrol, DEAD_BOSS_HURT, DEAD_BOSS_FLAME, DEAD_BOSS_CHILD, DEAD_BOSS_BOX, DEAD_BOSS_SETUP>(); }
void FinalBoss_Slam(void) { run_state_poisoning<FinalBoss, &FinalBoss::slam, DEAD_BOSS_HURT, DEAD_BOSS_FLAME, DEAD_BOSS_CHILD, DEAD_BOSS_BOX, DEAD_BOSS_SETUP>(); }
void FinalBoss_Collapse(void) { run_state_poisoning<FinalBoss, &FinalBoss::collapse_scene, DEAD_BOSS_SETUP>(); }
void FinalBoss_Pose(void) { run_state<FinalBoss, &FinalBoss::pose>(); }
void FinalBoss_Brighten(void) { run_state<FinalBoss, &FinalBoss::brighten>(); }
void FinalBoss_Hold(void) { run_state<FinalBoss, &FinalBoss::hold>(); }
void FinalBoss_Descend(void) { run_state<FinalBoss, &FinalBoss::descend>(); }
void FinalBoss_Burst(void) { run_state_poisoning<FinalBoss, &FinalBoss::burst, DEAD_BOSS_CHILD>(); }
void FinalBoss_Vanish(void) { run_state_poisoning<FinalBoss, &FinalBoss::vanish_form1, DEAD_BOSS_SETUP>(); }
void FinalBoss_Reform(void) { run_final<FinalBoss, &FinalBoss::reform>(); }
void FinalBoss_Fly(void) { run_final<FinalBoss, &FinalBoss::fly>(); }
void FinalBoss_Hurt(void) { run_final<FinalBoss, &FinalBoss::hurt>(); }
void FinalBoss_Dying(void) { run_final<FinalBoss, &FinalBoss::dying>(); }
void FinalBoss_Silence(void) { run_final<FinalBoss, &FinalBoss::silence>(); }
void FinalBoss_Escape(void) { run_final<FinalBoss, &FinalBoss::escape>(); }
void FinalBoss_Over(void) { run_state<FinalBoss, &FinalBoss::over>(); }
void FinalBossArm_Appear(void) { run_final<FinalBossArm, &FinalBossArm::appear>(); }
void FinalBossArm_Hang(void) { run_final<FinalBossArm, &FinalBossArm::hang>(); }
void FinalBossArm_Drop(void) { run_final<FinalBossArm, &FinalBossArm::drop>(); }
void FinalBossArm_Hold(void) { run_final<FinalBossArm, &FinalBossArm::hold>(); }
void FinalBossArm_Lift(void) { run_final<FinalBossArm, &FinalBossArm::lift>(); }
void FinalBossArm_Sink(void) { run_final<FinalBossArm, &FinalBossArm::sink>(); }
void FinalBossArm_Fall(void) { run_final<FinalBossArm, &FinalBossArm::fall>(); }
void FinalBossArm_Gone(void) { run_final<FinalBossArm, &FinalBossArm::gone>(); }
void FinalBall_Drop(void) { run_final<FinalBall, &FinalBall::drop>(); }
void FinalBall_Blink(void) { run_final<FinalBall, &FinalBall::blink>(); }
void FinalBall_HandOver(void) { run_final<FinalBall, &FinalBall::hand_over>(); }
void FinalBall_TakeOver(void) { run_final<FinalBall, &FinalBall::take_over>(); }
void FinalBall_Roll(void) { run_final<FinalBall, &FinalBall::roll_on>(); }
void FinalBossHead_Appear(void) { run_final<FinalBossHead, &FinalBossHead::appear>(); }
void FinalBossHead_Watch(void) { run_final<FinalBossHead, &FinalBossHead::watch>(); }
void FinalBossHead_Fallen(void) { run_final<FinalBossHead, &FinalBossHead::fallen>(); }
void FinalBossHead_Rise(void) { run_final<FinalBossHead, &FinalBossHead::rise>(); }
void FinalBossHead_Rest(void) { run_final<FinalBossHead, &FinalBossHead::rest>(); }
void FinalBossHead_Flash(void) { run_final<FinalBossHead, &FinalBossHead::flash>(); }
void FinalBossHead_Fade(void) { run_final<FinalBossHead, &FinalBossHead::fade>(); }
void FinalBossBeam_Appear(void) { run_final<FinalBossBeam, &FinalBossBeam::appear>(); }
void FinalBossBeam_Fall(void) { run_final<FinalBossBeam, &FinalBossBeam::fall>(); }
void FinalBoss_Volley(void) { run_state_poisoning<FinalBoss, &FinalBoss::volley, DEAD_BOSS_HURT, DEAD_BOSS_FLAME, DEAD_BOSS_CHILD, DEAD_BOSS_BOX, DEAD_BOSS_SETUP>(); }
void Robot_Idle(void) { run_state<RobotArena, &RobotArena::idle>(); }
void Robot_Arrive(void) { run_state<Robot, &Robot::arrive>(); }
void Robot_Enter(void) { run_state<Robot, &Robot::enter_arena>(); }
void Robot_Walk(void) { run_state_poisoning<Robot, &Robot::walk, DEAD_BOSS_HURT, DEAD_BOSS_FLAME, DEAD_BOSS_CHILD>(); }
void Robot_Dying(void) { run_state_poisoning<Robot, &Robot::dying, DEAD_BOSS_CHILD>(); }
void Robot_Fading(void) { run_state<Robot, &Robot::fading>(); }
void RobotFlash_Appear(void) { run_flash<&DeathFlash::appear>(kRobotFlashLook); }
void RobotFlash_First(void) { run_flash<&DeathFlash::first>(kRobotFlashLook); }
void RobotFlash_Second(void) { run_flash<&DeathFlash::second>(kRobotFlashLook); }
void RobotBomb_Arm(void) { run_state<RobotBomb, &RobotBomb::arm>(); }
void RobotBomb_Fuse(void) { run_state_poisoning<RobotBomb, &RobotBomb::fuse, DEAD_BOSS_FLAME>(); }
void Sun_Intro(void) { run_state<SunBoss, &SunBoss::intro>(); }
void Sun_Walk(void) { run_state<SunBoss, &SunBoss::walk>(); }
void Sun_TurnPause(void) { run_state<SunBoss, &SunBoss::turn_pause>(); }
void Sun_Strike(void) { run_state<SunBoss, &SunBoss::strike>(); }
void Sun_Hurt(void) { run_state<SunBoss, &SunBoss::hurt>(); }
void Sun_Dying(void) { run_state<SunBoss, &SunBoss::dying>(); }
void Sun_Fading(void) { run_state<SunBoss, &SunBoss::fading>(); }
void SunSpark_Appear(void) { run_state<SunSpark, &SunSpark::appear>(); }
void SunSpark_Burn(void) { run_state<SunSpark, &SunSpark::burn>(); }
void SunGlow_Appear(void) { run_state<SunGlow, &SunGlow::appear>(); }
void SunGlow_Follow(void) { run_state<SunGlow, &SunGlow::follow>(); }
void SunGlow_Fade(void) { run_state<SunGlow, &SunGlow::fade>(); }
void SunFlare_Appear(void) { run_state<SunFlare, &SunFlare::appear>(); }
void SunFlare_Charge(void) { run_state<SunFlare, &SunFlare::charge>(); }
void SunFlare_Burst(void) { run_state<SunFlare, &SunFlare::burst>(); }
void SunFlare_Hold(void) { run_state<SunFlare, &SunFlare::hold>(); }
void SunArm_Right0(void) { run_state_with<SunArm>([](const SunArm &a) { a.appear(0); }); }
void SunArm_Right1(void) { run_state_with<SunArm>([](const SunArm &a) { a.appear(1); }); }
void SunArm_Right2(void) { run_state_with<SunArm>([](const SunArm &a) { a.appear(2); }); }
void SunArm_Left0(void) { run_state_with<SunArm>([](const SunArm &a) { a.appear(3); }); }
void SunArm_Left1(void) { run_state_with<SunArm>([](const SunArm &a) { a.appear(4); }); }
void SunArm_Left2(void) { run_state_with<SunArm>([](const SunArm &a) { a.appear(5); }); }
void SunArm_Sway(void) { run_state<SunArm, &SunArm::sway>(); }
void SunHand_Right(void) { run_state_with<SunHand>([](const SunHand &h) { h.appear(SunSide::Right); }); }
void SunHand_Left(void) { run_state_with<SunHand>([](const SunHand &h) { h.appear(SunSide::Left); }); }
void SunHand_Strike(void) { run_state<SunHand, &SunHand::strike>(); }
}

// ---------------------------------------------------------------------------------------------
// Shared helpers: hook adapters of the routines every boss calls (the generated code of the
// bosses not converted yet calls them through the hook table). The callers pass X = the record
// and the arguments in the direct page; they reload A and the flags after the call (checked at
// each call site), except where an adapter says otherwise.

namespace {
Boss::HurtFlash hurt_flash_from_dp() { return {wram::ptr24(0x76), wram::ptr24(kScriptCursor)}; }

// The registers a hook adapter hands back. The original's last instructions leave artefacts of
// their compares and loads in them (the callers reload what they need, but the shadow check and
// the interpreter see these). X is the record, the widths are 16 bit; `flags_of` is the value N
// and Z were set from.
struct Exit {
    uint16_t a, y;
    uint16_t flags_of;
    bool c, v;
};

void leave(uint16_t record, const Exit &e) {
    Cpu *cpu = g_cpu;
    SetM8(0);
    cpu->x = record;
    cpu->a = e.a;
    cpu->y = e.y;
    SetNZ16(e.flags_of);
    SetFlag(FC, e.c);
    SetFlag(FV, e.v);
    Ret_RTL();
}

Exit entry_registers() { return {g_cpu->a, g_cpu->y, 0, GetFlag(FC), GetFlag(FV)}; }

bool overflow(uint16_t a, uint16_t b, uint16_t sum) { return ((a ^ sum) & (b ^ sum) & 0x8000) != 0; }

// What the box test of C:A573 / C:9775 leaves: it adds each edge to the body, compares with the
// point (offset by kBoxBase) and stops at the first edge the point is outside of. Y is the index
// of that edge (`first_y` for the first: the object test loads it, the player test does not), A
// the last sum, N and Z those of the last compare, V that of the last addition.
struct BoxExit {
    uint16_t a, y, diff;
    bool inside, v;
};

BoxExit box_exit(const Boss &boss, uint32_t box, uint16_t px, uint16_t py, uint16_t first_y) {
    BoxExit r{};
    auto inside_edge = [&](uint16_t body, uint16_t i, uint16_t point, bool upper, uint16_t y) {
        uint16_t edge = wram::rom16(box + 2 * i);
        uint16_t sum = uint16_t(body + edge);
        r.v = overflow(body, edge, sum);
        r.a = upper ? uint16_t(sum - 1) : sum;
        r.diff = uint16_t(r.a - point);
        r.y = y;
        return upper ? r.a >= point : r.a < point;
    };
    px += kBoxBase;
    py += kBoxBase;
    uint16_t bx = boss.x(), by = boss.y();
    r.inside = inside_edge(bx, 0, px, false, first_y) && inside_edge(bx, 1, px, true, 2) &&
               inside_edge(by, 2, py, false, 4) && inside_edge(by, 3, py, true, 6);
    return r;
}

// What C:A719 (the flash) leaves when it is entered with the registers `in` and the timer reads
// `timer`. The phase decides (see flash_palette). Picking walks the table: Y is the offset of the
// entry plus 2 and C that of the last compare (the entry's when the table ended at once). Picking
// and replaying then run the script, which ends in the palette copy (Y = $20, C = 1) when it has
// a record. The phases that do nothing compare the phase with 1.
Exit flash_exit(uint16_t timer, uint16_t hit_points, Boss::HurtFlash flash, Exit in) {
    Exit e = in;
    e.flags_of = 0;
    uint32_t script;
    switch (timer & kFlashPhaseMask) {
    case kFlashPick: {
        uint32_t entry = flash.by_hit_points;
        uint16_t offset = 0;
        bool carry = in.c;
        for (;;) {
            uint8_t limit = wram::rom8(entry);
            if (limit == 0) break;
            carry = limit >= hit_points;
            if (carry) break;
            entry += kFlashTableEntry;
            offset += kFlashTableEntry;
        }
        script = wram::rom24(entry + 1);
        e.y = uint16_t(offset + 2);
        e.c = carry;
        break;
    }
    case kFlashReplay:
        script = flash.repeat;
        e.c = true;
        break;
    default:
        e.a = e.flags_of = uint16_t(timer & kFlashPhaseMask);
        e.c = true;
        return e;
    }
    e.a = 0;
    if (wram::rom16(script) != 0) {
        e.y = 0x20;
        e.c = true;
    }
    return e;
}

// The hurt ticks (C:A6E9, C:A5BC). The registers the method leaves are those the flash routine
// is entered with (the sound routine's, when a new hit plays it).
void hurt_tick_adapter(bool splitting) {
    uint16_t record = g_cpu->x;
    Boss boss(record);
    uint16_t timer = boss.hurt_timer(), hit_points = boss.hit_points();
    bool hit = boss.hit() != 0;
    Boss::HurtFlash flash = hurt_flash_from_dp();
    Boss::Hurt result = splitting ? boss.hurt_tick_splitting(flash) : boss.hurt_tick(flash);
    dead_scratch_poison(DEAD_BOSS_HURT);
    if (splitting) dead_scratch_poison(DEAD_BOSS_CHILD);
    Exit e = entry_registers();
    if (!timer && !hit) {                   // nothing to do: the tests loaded zero
        e.a = 0;
        leave(record, e);
        return;
    }
    if (timer) {                            // counting down: the flash, then the timer is read back
        uint16_t left = uint16_t(timer - 1);
        e = flash_exit(left, hit_points, flash, e);
        e.a = left;
        e.flags_of = left ? left : uint16_t(hit_points - 1);    // (it was the end of the flash)
        leave(record, e);
        return;
    }
    e = flash_exit(kHurtFlashFrames, hit_points, flash, e);     // a new hit
    if (splitting) {
        if (result == Boss::Hurt::Split || result == Boss::Hurt::SplitLost) {
            e.a = e.flags_of = kSplitFrames;                    // the child's timer is written last
            e.y = kSplitTimerField;
            e.c = result == Boss::Hurt::SplitLost;
            e.v = false;
        } else {                                                // compared with both split points
            e.a = hit_points;
            e.flags_of = uint16_t(hit_points - kHitPointsFirstSplit);
            e.c = hit_points >= kHitPointsFirstSplit;
        }
    }
    leave(record, e);
}

// What C:E655 leaves: the new record in [$70], and the registers of its last instructions (some
// callers return straight through it).
void leave_insert(Boss::Child child) {
    wram::u16(0x70) = child.record;
    wram::u8(0x72) = 0;
    dead_scratch_poison(DEAD_BOSS_CHILD);
    if (child.made()) {
        g_cpu->y = kPrevLink;    // the link it set last
        g_cpu->a = child.record;
        SetM8(0);
        SetNZ16(child.record);
        SetFlag(FC, 0);
    } else {
        g_cpu->y = kRecordsEnd - kRecordsStart;
        g_cpu->a = child.record;
        SetM8(1);
        SetNZ8(0);
        SetFlag(FC, 1);
    }
    SetFlag(FV, 0);
}
void finish_insert(Boss::Child child) {
    leave_insert(child);
    Ret_RTL();
}

// A boss setup that spans frames (C:97F0, C:A9EE): the setup, then each tile block goes to the
// video memory by C:E3E1, which waits for a vertical blank. The setup is entered at the start and
// again at the address each upload returns to when it had to wait: that tells where it was.
template <class B>
void run_setup(uint32_t entry) {
    B boss(g_cpu->x);
    unsigned next = 0;
    if (g_entry_pc == entry) {
        boss.prepare();
    } else {
        while (B::upload_return(next) != g_entry_pc) ++next;
        ++next;
    }
    for (; next < B::kTileBlocks; ++next) {
        boss.queue_tile_block(next);
        if (!CallLongC(kTileUpload, B::upload_return(next))) return;
    }
    leave_insert(boss.begin());
    // The last things it did: stored the first state's address and its bank byte.
    g_cpu->a = uint16_t(B::kFirstState & 0xFF00) | kBank;
    SetM8(1);
    SetNZ8(kBank);
    dead_scratch_poison(DEAD_BOSS_SETUP);
    Ret_RTL();
}

void anchor(uint16_t anchor_x, uint16_t anchor_y) {
    Boss boss(g_cpu->x);
    boss.anchor_sprites(anchor_x, anchor_y);
    uint16_t dy = uint16_t(anchor_y - boss.y());   // the last subtraction leaves its flags
    g_cpu->a = (dy & 0xFF00) | (dy >> 8);
    SetM8(1);
    SetNZ8(uint8_t(dy >> 8));
    SetFlag(FC, anchor_y >= boss.y());
    SetFlag(FV, ((anchor_y ^ boss.y()) & (anchor_y ^ dy)) & 0x8000);
    Ret_RTL();
}
}  // namespace

namespace {
// C:EA4F / EA76 / EA9D: the spawner object is in [$6A] (kept); the routines leave A = its pointer
// (the last pull), X = the controller when a boss was started, and the carry of the reset's last
// compare then. The copy of the pointer at $7F is dead scratch (DEAD_ALLOC).
void spawn_boss(BossEngine::Kind boss) {
    uint32_t spawner = wram::ptr24(0x6A);
    bool starts = wram::u16(kBossController) == 0;
    BossEngine::start(boss, spawner);
    dead_scratch_poison(DEAD_ALLOC);
    dead_scratch_poison(DEAD_BOSSES);
    dead_scratch_poison(DEAD_BOSS_CHILD);
    if (starts) {
        g_cpu->x = kBossController;
        SetFlag(FC, 1);
    }
    SetM8(0);
    g_cpu->a = uint16_t(spawner);
    SetNZ16(uint16_t(spawner));
    Ret_RTL();
}
}  // namespace

extern "C" {
void BossEngine_SpawnBouncer(void) { spawn_boss(BossEngine::Kind::Bouncer); }
void BossEngine_SpawnRobot(void) { spawn_boss(BossEngine::Kind::Robot); }
void BossEngine_SpawnFinal(void) { spawn_boss(BossEngine::Kind::Final); }
void Boss_InsertChild(void) {   // C:E655
    finish_insert(Boss(g_cpu->x).insert_child(wram::ptr24(0x6A), wram::u8(0x40)));
}
void Boss_SpawnChild(void) {    // C:E64F
    finish_insert(Boss(g_cpu->x).spawn_child(wram::ptr24(0x6A)));
}
void Boss_Defeated(void) {      // C:9C62
    Boss(g_cpu->x).defeated();
    g_cpu->a = 0xFFFF;
    SetM8(0);
    SetNZ16(0xFFFF);
    Ret_RTL();
}
void Boss_KeepAlive(void) {     // C:9C76
    Boss boss(g_cpu->x);
    uint16_t player = wram::u16(wram::addr::Player1);
    boss.keep_alive_while_player_dies();
    SetM8(0);
    if (!(player & kPlayerDying)) {
        g_cpu->a = player;
        SetNZ16(player);
        SetFlag(FZ, 1);
    } else {
        g_cpu->a = boss.hit_points();
        SetNZ16(boss.hit_points());
    }
    Ret_RTL();
}
void Boss_HurtTick2(void) { hurt_tick_adapter(false); }   // C:A6E9
void Boss_HurtTick(void) { hurt_tick_adapter(true); }     // C:A5BC
void Boss_SenseFlames(void) {   // C:A266
    uint16_t record = g_cpu->x;
    Boss boss(record);
    uint16_t timer = boss.hurt_timer();
    Exit e = entry_registers();
    uint32_t points = wram::ptr24(0x70);
    bool ate = boss.sense_flames(points);
    dead_scratch_poison(DEAD_BOSS_FLAME);
    if (timer) {                            // the boss is flashing: nothing is sensed
        e.a = e.flags_of = timer;
        leave(record, e);
        return;
    }
    uint16_t count = 0;
    while (wram::rom16(points + 4 * count) != kSenseEnd) ++count;
    // The last point leaves the overflow flag of its tile lookup (clear) or, when it ate a bomb,
    // that of the bomb routines (still in the registers); the end of the list compares the marker.
    if (count) e.v = ate ? GetFlag(FV) : false;
    e.a = kSenseEnd;
    e.y = uint16_t(4 * count);
    e.flags_of = 0;
    e.c = true;
    leave(record, e);
}
void Boss_SenseThrownBombs(void) {   // C:96D9
    uint16_t record = g_cpu->x;
    Boss boss(record);
    uint16_t timer = boss.hurt_timer();
    Exit e = entry_registers();
    uint32_t box = wram::ptr24(0x6D);
    uint16_t hit_object = boss.sense_thrown_bombs(box);
    dead_scratch_poison(DEAD_BOSS_BOX);
    if (timer) {
        e.a = e.flags_of = timer;
        leave(record, e);
        return;
    }
    if (hit_object) {                       // the bomb is gone; A is its kind flags or the hit mark
        uint16_t kind = wram::u16(kObjectBank << 16 | uint16_t(hit_object + kObjectKind));
        e.y = kObjectKind;
        e.c = GetFlag(FC);                  // (the bomb routine's)
        e.v = GetFlag(FV);
        e.a = e.flags_of = (kind & kKindNoHit) ? kind : kListEnd;
        leave(record, e);
        return;
    }
    // The list ran out: Y and V are those of the last object looked at.
    for (uint32_t list = kObjectList; wram::u16(list) != kListEnd; list += 2) {
        uint16_t pointer = wram::u16(list);
        uint32_t object = uint32_t(pointer) | uint32_t(kObjectBank) << 16;
        switch (boss.sense_thrown_bomb(pointer, box)) {
        case Boss::Thrown::NotABomb: e.y = kObjectType; break;
        case Boss::Thrown::NotFlying: e.y = kObjectKind; break;
        default: {
            BoxExit r = box_exit(boss, box, wram::u16(object + kObjectX), wram::u16(object + kObjectY), kObjectX);
            e.y = r.y;
            e.v = r.v;
        }
        }
    }
    e.a = kListEnd;
    e.flags_of = 0;
    e.c = true;
    leave(record, e);
}
void Boss_MoveXFacing(void) {   // C:E73D
    uint16_t record = g_cpu->x;
    Boss boss(record);
    uint16_t speed = wram::u16(0x40), fraction = wram::u16(record + 0x10);
    boss.move_along_facing(speed);
    if (boss.faces_left()) wram::u16(0x40) = uint16_t(-speed);      // (it negates its argument)
    uint16_t step = wram::u16(0x40);
    uint32_t sum = uint32_t(fraction) + step;
    bool carry = sum > 0xFFFF, moved = (step & 0x8000) ? !carry : carry;
    Exit e = entry_registers();
    e.c = carry;
    e.v = overflow(fraction, step, uint16_t(sum));
    if (moved) {                            // the byte above the fraction followed
        uint8_t high = wram::u8(record + 0x12);
        e.a = uint16_t((sum & 0xFF00) | high);
        e.flags_of = (high & 0x80) ? 0x8000 : (high ? 1 : 0);
    } else {
        e.a = e.flags_of = uint16_t(sum);
    }
    leave(record, e);
}
void Boss_AnchorSprites(void) { anchor(wram::u16(0x40), wram::u16(0x42)); }   // C:E3A1
void Boss_AnchorSpritesDefault(void) { anchor(0x30, 0x30); }                   // C:E36E
void Boss_TouchPlayer(void) {   // C:A538
    uint16_t record = g_cpu->x;
    Boss boss(record);
    Exit e = entry_registers();
    bool marker = !(wram::u16(kBossFrameCount) & 1);
    uint32_t box = boss.touch_player(wram::ptr24(0x6D));
    dead_scratch_poison(DEAD_BOSS_BOX);
    dead_scratch_poison(DEAD_BOSS_CHILD);
    const uint32_t player = wram::addr::Player1;
    uint16_t first_y = marker ? uint16_t(kMarkerBoxField + 1) : e.y;     // (after the marker's stores)
    BoxExit r = box_exit(boss, box, wram::u16(player + kObjectX), wram::u16(player + kObjectY), first_y);
    e.y = r.y;
    e.v = r.v;
    e.c = r.inside;
    e.a = r.inside ? 0xFFFF : r.a;
    e.flags_of = r.inside ? 0xFFFF : r.diff;
    leave(record, e);
}
}
