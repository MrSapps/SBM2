#include "special_cells.hpp"

#include <cstdint>

#include "dead_scratch.h"
#include "stage.hpp"
#include "wram.hpp"
#include "wram_names.hpp"

namespace addr = wram::addr;

namespace stage {
namespace {

constexpr uint16_t kNone = 0xFFFF;

enum class Tile : uint16_t {
    LightSwitch = 0x64, LightSwitchOn = 0x6E, TrapFloor = 0x68, GoldPanel = 0x69, DarkGoldPanel = 0x74,
    Button = 0x6B, ButtonBlock = 0xF5, World4Switch = 0x6A,
};

// C1:2675  A list of 8-byte entries {state, cell, graphics cell}, $FFFF after the last. (The lists lie close to
// each other: the end of a full one is the start of the next.)
class CellList {
public:
    explicit CellList(uint32_t at) : at_(at) {}
    // Returns whether there are any.
    bool fill(Tile tile) const {
        constexpr uint32_t kFound = 0x7F6000;         // {cell, graphics cell}
        constexpr uint32_t kEntry = 8;
        Map::find(Layer::Tile, uint16_t(tile), kFound);
        uint32_t entry = at_, found = kFound;
        for (; !(wram::u16(found) & 0x8000); entry += kEntry, found += 4) {
            wram::u16(entry) = 0;
            wram::u16(entry + 2) = wram::u16(found);
            wram::u16(entry + 4) = wram::u16(found + 2);
        }
        wram::u16(entry) = kNone;
        return entry != at_;
    }

private:
    uint32_t at_;
};

// C1:2558
void find_gold_panels() {
    const CellList panels(addr::GoldPanels);
    auto state = wram::u16(addr::Exit_PanelState);
    if (panels.fill(Tile::GoldPanel)) state = 0;
    else state = panels.fill(Tile::DarkGoldPanel) ? 1 : kNone;
}

}  // namespace

void find_light_switch() {
    const CellList light_switch(addr::SwitchState);
    if (!light_switch.fill(Tile::LightSwitch)) light_switch.fill(Tile::LightSwitchOn);
}

void find_special_cells() {
    constexpr uint32_t kTrapFloors = 0x7E5AD4, kWorld4Switches = 0x7E5AC4;
    constexpr uint16_t kWorlds2And3 = 0x20, kWorlds4And5 = 0x40;
    const uint16_t stage = wram::u16(addr::CurrentStage);
    find_light_switch();
    CellList(kTrapFloors).fill(Tile::TrapFloor);
    find_gold_panels();
    if (stage & kWorlds2And3) {
        CellList(addr::W2HiddenBlockList).fill(Tile::ButtonBlock);
        CellList(addr::W2ButtonList).fill(Tile::Button);
    }
    if (stage & kWorlds4And5) CellList(kWorld4Switches).fill(Tile::World4Switch);
}

void clear_blast_map() {
    constexpr uint32_t kBytes = 0x2000;
    for (uint32_t at = 0; at < kBytes; at += 2) wram::u16(addr::BlastMap + at) = 0;
}

}  // namespace stage

extern "C" void Stage_FindSpecialCells(void) {   // C1:2451
    stage::find_special_cells();
    dead_scratch_poison(DEAD_STAGE_SPAWN);
    SetM8(0);
    Ret_RTL();
}
extern "C" void Stage_ClearBlastMap(void) { stage::clear_blast_map(); SetM8(0); Ret_RTL(); }   // C1:226F
