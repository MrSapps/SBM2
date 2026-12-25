// The switch panels: see switch_panels.hpp.
#include "switch_panels.hpp"

#include "enemies.hpp"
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
constexpr uint16_t kHitPoints = 0x43;
constexpr uint16_t kPanelKind = 0x8F;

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
    for (uint32_t at = kObjects + kFirstEnemy; wram::u16(at) != kEnd; at += 2) {
        const enemy::Enemy e(wram::u16(at));
        if (e.u16(Object::Kind) != kPanelKind) continue;
        e.u8(kHitPoints) = 0;
        e.hurt();
        e.start_dying();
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
