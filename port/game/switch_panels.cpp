// The switch panels: see switch_panels.hpp.
#include "switch_panels.hpp"

#include "enemies.hpp"
#include "object_list.hpp"
#include "stage.hpp"
#include "wram.hpp"

namespace stage {
namespace {

// Bit 15 of a panel's state: it is lit. The first one's also holds bit 14: every panel was lit.
constexpr uint16_t kLit = 0x8000, kAllLit = 0x4000, kLitTile = 0x6F;

// The objects' list ($7E2620, word pointers into bank $7E, ended by $FFFF); the first five are the players.
constexpr uint16_t kFirstEnemy = 5;
constexpr uint16_t kPanelKind = 0x8F;

}  // namespace

void SwitchPanels::check_lit() {
    auto &panels = g_state->field.switch_panels;
    if (panels[0].is_end() || (panels[0].state & kAllLit)) return;
    for (SpecialCell *panel = panels; !panel->is_end(); panel++)
        if (cells::tile(panel->cell) == kLitTile) panel->state |= kLit;
    finish_when_all_lit();
}

void SwitchPanels::finish_when_all_lit() {
    auto &panels = g_state->field.switch_panels;
    for (const SpecialCell *panel = panels; !panel->is_end(); panel++)
        if (!(panel->state & kLit)) return;
    panels[0].state |= kAllLit;
    strike_all();
}

void SwitchPanels::strike_all() {
    for (const Object &o : object_list::from(kFirstEnemy)) {
        const enemy::Enemy e(o.ptr());
        if (e->kind != kPanelKind) continue;
        e->hit_points = 0;
        e.hurt();
        e.start_dying();
    }
}

void SwitchPanels::check() {
    check_lit();
    Exit::check_gold_panels();
}

}  // namespace stage
