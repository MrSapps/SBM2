// The lists of the live objects: see object_list.hpp.
#include "object_list.hpp"

#include <algorithm>
#include <iterator>

#include "objects.hpp"
#include "sprites.hpp"
#include "tiles.hpp"
#include "wram.hpp"
#include "shared_constants.hpp"
#include "data.hpp"

namespace object_list {
namespace {

// What a stage starts with: a list of record numbers for each stage, and the records.
constexpr data::Ref kRecordBank = data::Name::BattleStageObjectLists;
constexpr data::Ref kBattleStageLists = data::Name::BattleStageObjectLists, kStageLists = data::Name::ObjectListStageLists, kRecords = data::Name::ObjectListRecords;
constexpr uint8_t kEndOfStageList = 0x80;

constexpr int kStageSlots = 29, kBattleSlots = 32, kAllSlots = 32;
constexpr int kFirstEnemyEntry = 5;

// Object fields.
constexpr uint16_t kLive = 0x8000;                    // Object::State
constexpr uint16_t kDormant = 0x8000, kUncounted = 0x2000;   // Object::Flags
// Object::Kind
constexpr uint16_t kPlayer = 0x0100, kNoContact = 0x0400;
constexpr uint16_t kTypeByte = 0x00FF, kItem = 0x0040;
constexpr uint16_t kShellEnemy = 0x90, kFlyingShellEnemy = 0x98, kHelper = 0x96;

constexpr uint16_t kExitShut = 0x8000;                // Exit_Blocked

Object slot(int n) { return Object(uint16_t(0x8000 + n * 0x100)); }

void note_heading(const Listed &o) {
    constexpr uint16_t kCellRight = 2, kRowDown = 0x80;
    const uint16_t to = o.heading();
    const uint16_t cell = o->cell;
    o.target() = !to                   ? 0
                 : to & heading::Right ? cell + kCellRight
                 : to & heading::Left  ? cell - kCellRight
                 : to & heading::Down  ? cell + kRowDown
                                       : cell - kRowDown;
}

bool keeps_exit_shut(const Object &o) {
    const uint16_t kind = o->kind;
    if (!(kind & kTypeByte) || (kind & kItem) || (o->flags & kUncounted)) return false;
    if (kind == kShellEnemy || kind == kFlyingShellEnemy) return !(o->leaves & 0x8000);
    return kind != kHelper;
}

}  // namespace

void reset() {
    sprites::clear();
    for (int n = 0; n < kAllSlots; n++) slot(n).clear();
    g_state->frame.shown = 0;
    g_state->frame.shown_high = 0;
    auto &objects = g_state->objects;
    for (ObjectRecord &extra : objects.extra) extra = {};
    for (auto *list : {&objects.list, &objects.cells, &objects.targets}) std::fill(std::begin(*list), std::end(*list), kListEnd);
    std::fill(std::begin(g_state->bombs.list), std::end(g_state->bombs.list), kListEnd);
}

void create_stage_objects() {
    const bool battle = g_state->mode.flags & game_mode::Battle;
    const uint32_t lists = battle ? kBattleStageLists : kStageLists;
    uint32_t at = kRecordBank | wram::rom16(lists + 2 * g_state->stage.number);
    for (int n = 0;; n++, at++) {
        const uint8_t number = wram::rom8(at);
        if (number & kEndOfStageList) return;
        slot(n).start_from(kRecordBank | wram::rom16(kRecords + 2 * number));
    }
}

void rebuild() {
    auto &objects = g_state->objects;
    objects.rebuilt = 0;
    int listed = 0;
    objects.list[0] = kListEnd;
    for (int n = 0; n < kStageSlots; n++) {
        const Object o = slot(n);
        if (!(o->state & kLive)) continue;
        const bool nowhere = (o->flags & kDormant) || o->kind == kNoContact;
        objects.list[listed] = o.ptr();
        objects.cells[listed] = nowhere ? 0 : o->cell;
        objects.targets[listed] = nowhere ? 0 : o->target;
        listed++;
        objects.list[listed] = objects.cells[listed] = objects.targets[listed] = kListEnd;
    }
}

void rebuild_for_battle() {
    auto &objects = g_state->objects;
    objects.rebuilt = 0;
    int listed = 0;
    objects.list[0] = kListEnd;
    for (int n = 0; n < kBattleSlots; n++) {
        const Object o = slot(n);
        if (!(o->state & kLive)) continue;
        objects.list[listed] = o.ptr();
        objects.cells[listed] = o->cell;
        listed++;
        objects.list[listed] = objects.cells[listed] = kListEnd;
    }
}

void note_player_headings() {
    for (const Listed &o : all())
        if (o->kind & kPlayer) note_heading(o);
}

void note_all_headings() {
    for (const Listed &o : all()) note_heading(o);
}

void note_first_player_heading() { note_heading(Listed(0)); }

void update_exit_blocked() {
    auto &exit = g_state->exit.blocked;
    exit &= uint16_t(~kExitShut);
    for (const Object &o : from(kFirstEnemyEntry))
        if (keeps_exit_shut(o)) exit |= kExitShut;
}

}  // namespace object_list
