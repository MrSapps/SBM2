// The lists of the live objects: see object_list.hpp.
#include "object_list.hpp"

#include <initializer_list>

#include "dead_scratch.h"
#include "objects.hpp"
#include "sprites.hpp"
#include "tiles.hpp"
#include "wram.hpp"

namespace object_list {
namespace {

namespace addr = wram::addr;

constexpr uint32_t kObjects = 0x7E2620, kCells = 0x7E26A0, kTargets = 0x7E2720;   // a word an object
constexpr int kListWords = 0x200;                     // the three lists and the ones after them
constexpr uint16_t kListEnd = 0xFFFF;
constexpr uint32_t kRebuilt = 0xB7;                   // cleared as the list is made
constexpr uint32_t kFrameFraction = 0x34;             // (counts with NmiFrames)

// What a stage starts with: a list of record numbers for each stage, and the records.
constexpr uint32_t kRecordBank = 0xC20000;
constexpr uint32_t kBattleStageLists = 0xC20000, kStageLists = 0xC2001E, kRecords = 0xC200E9;
constexpr uint8_t kEndOfStageList = 0x80;

constexpr int kStageSlots = 29, kBattleSlots = 32, kAllSlots = 128;
constexpr int kFirstEnemyEntry = 5;

// Object fields.
constexpr uint16_t kNextCell = 0x4C, kLeaves = 0xBE;
constexpr uint16_t kLive = 0x8000;                    // Object::State
constexpr uint16_t kDormant = 0x8000, kUncounted = 0x2000;   // Object::Flags
// Object::Kind
constexpr uint16_t kPlayer = 0x0100, kNoContact = 0x0400;
constexpr uint16_t kTypeByte = 0x00FF, kItem = 0x0040;
constexpr uint16_t kShellEnemy = 0x90, kFlyingShellEnemy = 0x98, kHelper = 0x96;

constexpr uint16_t kExitShut = 0x8000;                // Exit_Blocked

Object slot(int n) { return Object(uint16_t(addr::Player1 + n * 0x100)); }
wram::Ref<uint16_t> entry(uint32_t list, int i) { return wram::u16(list + 2 * i); }

template <class Visit>
void for_each_listed(int first, Visit visit) {
    for (int i = first; entry(kObjects, i) != kListEnd; i++) visit(i, Object(entry(kObjects, i)));
}

void note_heading(int i, const Object &o) {
    constexpr uint16_t kCellRight = 2, kRowDown = 0x80;
    const uint16_t to = o.heading();
    const uint16_t cell = o.u16(Object::Cell);
    entry(kTargets, i) = !to                   ? 0
                         : to & heading::Right ? cell + kCellRight
                         : to & heading::Left  ? cell - kCellRight
                         : to & heading::Down  ? cell + kRowDown
                                               : cell - kRowDown;
}

bool keeps_exit_shut(const Object &o) {
    const uint16_t kind = o.u16(Object::Kind);
    if (!(kind & kTypeByte) || (kind & kItem) || (o.u16(Object::Flags) & kUncounted)) return false;
    if (kind == kShellEnemy || kind == kFlyingShellEnemy) return !(o.u16(kLeaves) & 0x8000);
    return kind != kHelper;
}

}  // namespace

void reset() {
    sprites::clear();
    for (int n = 0; n < kAllSlots; n++) slot(n).clear();
    wram::u16(addr::NmiFrames) = 0;
    wram::u16(kFrameFraction) = 0;
    for (int i = 0; i < kListWords; i++) entry(kObjects, i) = kListEnd;
}

void create_stage_objects() {
    const bool battle = wram::u16(addr::GameModeFlags) & game_mode::Battle;
    const uint32_t lists = battle ? kBattleStageLists : kStageLists;
    uint32_t at = kRecordBank | wram::rom16(lists + 2 * wram::u16(addr::CurrentStage));
    for (int n = 0;; n++, at++) {
        const uint8_t number = wram::rom8(at);
        if (number & kEndOfStageList) return;
        slot(n).start_from(kRecordBank | wram::rom16(kRecords + 2 * number), number);
    }
}

void rebuild() {
    wram::u16(kRebuilt) = 0;
    int listed = 0;
    entry(kObjects, 0) = kListEnd;
    for (int n = 0; n < kStageSlots; n++) {
        const Object o = slot(n);
        if (!(o.u16(Object::State) & kLive)) continue;
        const bool nowhere = (o.u16(Object::Flags) & kDormant) || o.u16(Object::Kind) == kNoContact;
        entry(kObjects, listed) = o.ptr();
        entry(kCells, listed) = nowhere ? 0 : uint16_t(o.u16(Object::Cell));
        entry(kTargets, listed) = nowhere ? 0 : uint16_t(o.u16(kNextCell));
        listed++;
        for (uint32_t list : {kObjects, kCells, kTargets}) entry(list, listed) = kListEnd;
    }
}

void rebuild_for_battle() {
    wram::u16(kRebuilt) = 0;
    int listed = 0;
    entry(kObjects, 0) = kListEnd;
    for (int n = 0; n < kBattleSlots; n++) {
        const Object o = slot(n);
        if (!(o.u16(Object::State) & kLive)) continue;
        entry(kObjects, listed) = o.ptr();
        entry(kCells, listed) = o.u16(Object::Cell);
        listed++;
        for (uint32_t list : {kObjects, kCells}) entry(list, listed) = kListEnd;
    }
}

void note_player_headings() {
    for_each_listed(0, [](int i, const Object &o) {
        if (o.u16(Object::Kind) & kPlayer) note_heading(i, o);
    });
}

void note_all_headings() { for_each_listed(0, note_heading); }

void note_first_player_heading() { note_heading(0, slot(0)); }

void update_exit_blocked() {
    auto exit = wram::u16(addr::Exit_Blocked);
    exit &= uint16_t(~kExitShut);
    for_each_listed(kFirstEnemyEntry, [&](int, const Object &o) {
        if (keeps_exit_shut(o)) exit |= kExitShut;
    });
}

}  // namespace object_list

// ---- hook adapters: the callers load their own registers next ----

namespace {
void leave() {
    dead_scratch_poison(DEAD_OBJECT_LIST);
    SetM8(0);
    SetX8(0);
    Ret_RTL();
}
}  // namespace

extern "C" void ObjectList_Reset(void) { object_list::reset(); leave(); }                             // C0:1EB1
extern "C" void ObjectList_CreateStageObjects(void) {   // C0:1D91
    object_list::create_stage_objects();
    dead_scratch_poison(DEAD_STAGE_OBJECTS);
    leave();
}
extern "C" void ObjectList_Rebuild(void) { object_list::rebuild(); leave(); }                         // C1:540F
extern "C" void ObjectList_RebuildForBattle(void) { object_list::rebuild_for_battle(); leave(); }     // C0:28F6
extern "C" void ObjectList_NotePlayerHeadings(void) {   // C1:0592
    object_list::note_player_headings();
    // The end of the list stays in $1C: an object the player's update starts gets it as its tag.
    int listed = 0;
    object_list::for_each_listed(0, [&](int, const Object &) { listed++; });
    wram::u16(0x1C) = uint16_t(2 * listed);
    leave();
}
extern "C" void ObjectList_NoteAllHeadings(void) { object_list::note_all_headings(); leave(); }       // C1:05F7
extern "C" void ObjectList_NoteFirstPlayerHeading(void) {   // C1:0652: the caller goes on with player 1 in [$6A]
    object_list::note_first_player_heading();
    leave();
    wram::u16(0x6A) = uint16_t(wram::addr::Player1);
}
