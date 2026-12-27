#include "special_cells.hpp"

#include <cstdint>

#include "stage.hpp"
#include "wram.hpp"
#include "wram_names.hpp"

namespace stage {
namespace {

constexpr uint16_t kNone = 0xFFFF;

enum class Tile : uint16_t {
    LightSwitch = 0x64, LightSwitchOn = 0x6E, TrapFloor = 0x68, GoldPanel = 0x69, DarkGoldPanel = 0x74,
    Button = 0x6B, ButtonBlock = 0xF5, World4Switch = 0x6A,
};

// C1:2675  The cells with that tile; whether there are any.
template <int N>
bool list(SpecialCell (&cells)[N], Tile tile) {
    CellPlaces found;
    Map::find(Layer::Tile, uint16_t(tile), found);
    int n = 0;
    for (const CellPlace &place : found)
        if (n < N - 1) cells[n++] = {0, place.cell, place.picture, 0};
    cells[n].state = kNone;
    return n != 0;
}

// C1:2558
void find_gold_panels() {
    auto &panels = g_state->field.gold_panels;
    g_state->exit.panels = list(panels, Tile::GoldPanel) ? 0 : list(panels, Tile::DarkGoldPanel) ? 1 : kNone;
}

}  // namespace

void find_light_switch() {
    auto &light_switch = g_state->field.light_switch;
    if (!list(light_switch, Tile::LightSwitch)) list(light_switch, Tile::LightSwitchOn);
}

void find_special_cells() {
    constexpr uint16_t kWorlds2And3 = 0x20, kWorlds4And5 = 0x40;
    const uint16_t stage = g_state->stage.number;
    FieldState &field = g_state->field;
    find_light_switch();
    list(field.switch_panels, Tile::TrapFloor);
    find_gold_panels();
    if (stage & kWorlds2And3) {
        list(field.button_block, Tile::ButtonBlock);
        list(field.button, Tile::Button);
    }
    if (stage & kWorlds4And5) list(field.shuttle_switch, Tile::World4Switch);
}

void clear_blast_map() {
    for (uint16_t &blast : cells::maps().blasts) blast = 0;
}

}  // namespace stage
