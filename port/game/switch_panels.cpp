// The switch panels: see switch_panels.hpp.
#include "switch_panels.hpp"

#include "stage.hpp"
#include "wram.hpp"

extern "C" {
#include "hook.h"
}

namespace stage {
namespace {

// The list of panels ($7E5AD4): 8-byte entries, state word first (bit 15: lit), cell word second, ended by
// $FFFF. The first entry's state also holds bit 14: every panel was lit.
constexpr uint32_t kPanels = 0x7E5AD4;
constexpr uint16_t kEntryBytes = 8, kEnd = 0xFFFF, kLit = 0x8000, kAllLit = 0x4000, kLitTile = 0x6F;
enum Entry : uint32_t { State = 0, Cell = 2 };

// The objects' list ($7E2620, word pointers into bank $7E, ended by $FFFF); the first five are the players.
constexpr uint32_t kObjects = 0x7E2620;
constexpr uint16_t kFirstEnemy = 0x0A;
constexpr uint32_t kKindOffset = 0x7E, kHitPointsOffset = 0x43;
constexpr uint16_t kPanelKind = 0x8F;
constexpr uint32_t kCurrentObject = 0x6A, kObjectBank = 0x6C, kLoopIndex = 0x40;   // (the callees read the first two)
constexpr uint8_t kObjectBankValue = 0x7E;
constexpr uint32_t kEnemyHurt = 0xC15110, kEnemyDying = 0xC150EE;

}  // namespace

void SwitchPanels::check_lit() {
    const uint16_t first = wram::u16(kPanels + State);
    if (first == kEnd || (first & kAllLit)) return;
    for (uint32_t entry = kPanels; wram::u16(entry + State) != kEnd; entry += kEntryBytes) {
        if (wram::u16(entry + State) & kLit) continue;
        if (wram::tile(wram::u16(entry + Cell)) == kLitTile) wram::u16(entry + State) |= kLit;
    }
    finish_when_all_lit();
}

void SwitchPanels::finish_when_all_lit() {
    for (uint32_t entry = kPanels; wram::u16(entry + State) != kEnd; entry += kEntryBytes)
        if (!(wram::u16(entry + State) & kLit)) return;
    wram::u16(kPanels + State) |= kAllLit;
    strike_all();
}

void SwitchPanels::strike_all() {
    SetM8(0);
    wram::u8(kObjectBank) = kObjectBankValue;
    // (the loop's index lives in $40, which the callees may touch: it is read back each time round)
    for (wram::u16(kLoopIndex) = kFirstEnemy;; wram::u16(kLoopIndex) = uint16_t(wram::u16(kLoopIndex) + 2)) {
        const uint16_t object = wram::u16(kObjects + wram::u16(kLoopIndex));
        if (object == kEnd) return;
        wram::u16(kCurrentObject) = object;
        if (wram::u16(0x7E0000u + object + kKindOffset) != kPanelKind) continue;
        wram::u8(0x7E0000u + object + kHitPointsOffset) = 0;
        SetM8(0);
        CallLong(kEnemyHurt);
        CallLong(kEnemyDying);
    }
}

void SwitchPanels::check() {
    check_lit();
    Exit::check_gold_panels();
}

}  // namespace stage

extern "C" {
void SwitchPanels_Check(void) { stage::SwitchPanels::check(); Ret_RTL(); }
void SwitchPanels_CheckLit(void) { stage::SwitchPanels::check_lit(); Ret_RTL(); }
void SwitchPanels_Finish(void) { stage::SwitchPanels::finish_when_all_lit(); Ret_RTL(); }
void SwitchPanels_StrikeAll(void) { stage::SwitchPanels::strike_all(); Ret_RTL(); }
}
