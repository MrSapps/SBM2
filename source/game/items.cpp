#include "items.hpp"

#include "blocks.hpp"
#include "bombs.hpp"
#include "object_list.hpp"
#include "objects.hpp"
#include "stage.hpp"
#include "thrown.hpp"
#include "tiles.hpp"
#include "cells.hpp"
#include "data.hpp"

// The tables that only this file reads.
namespace tables {
// One of the four directions (pad bits), by a random number 0-3.
inline uint16_t ember_data(uint16_t i) { return data::words(data::Name::ItemsEmberData)[i]; }
}  // namespace tables

namespace items {
namespace {

// --- panels ---

constexpr uint16_t kSwitchOn = 0x106E, kSwitchOff = 0x106C;

constexpr uint16_t kGoldOn = 0x1248, kGoldOff = 0x1246;

// --- push blocks ---

constexpr uint16_t kPushBlockKind = 0xE2;
constexpr data::Ref kPushBlockAnimation = data::Name::PushBlockAnimation;     // its per-frame code
namespace pushed {                                // fields of the sliding block's object
}

// The cell beyond may take the block: a hole (it fills it) or an empty cell that nothing stands
// on, and where no block grows back.
bool push_target_free(uint16_t target) {
    uint16_t t = cells::tile(target);
    if (t == tile::Hole) return true;
    if (t != 0) return false;
    for (const CellPlace *place = g_state->field.grow_places; place->cell; place++)
        if (place->cell == target) return false;
    for (const object_list::Listed &o : object_list::all())
        if (o.cell() == target) return false;
    return true;
}

void toggle_switch_panel(uint16_t cell) {
    SpecialCell &panel = g_state->field.light_switch[0];
    if (panel.is_none() || panel.cell != cell) return;
    const uint16_t picture = (panel.state & 1) ? kSwitchOn : kSwitchOff;
    cells::picture(panel.picture) = picture;
    panel.drawn = picture;
    panel.state ^= 1;
}

void toggle_gold_panels(uint16_t cell) {
    if (g_state->field.gold_panels[0].is_none()) return;           // none on this stage
    const uint16_t mode = g_state->exit.panels;
    if ((mode & 0x8000) || !(mode & 1)) return;
    const uint16_t t = cells::tile(cell);
    if (t != tile::GoldPanel && t != tile::GoldPanelUp) return;
    for (SpecialCell *panel = g_state->field.gold_panels; !panel->is_end(); panel++) {
        if (panel->cell != cell) continue;
        const uint16_t picture = (panel->state & 1) ? kGoldOn : kGoldOff;
        cells::picture(panel->picture) = picture;
        cells::first_picture(panel->picture) = picture;
        panel->state ^= 1;
    }
}

// --- burning cells ---

constexpr uint16_t kTrapBurnGfx = 0x1808;        // what a burnt trap's cell looks like afterwards
constexpr uint16_t kDissolvingBlock = 0x020A;    // graphics code of the block that dissolves

// The ember object: the fields it starts with.
namespace ember {
constexpr uint16_t Owner = 0x06, OwnerCopy = 0x2A, Timer = 0x08, Script = 0x40, ScriptLow = 0x46,
                   ScriptHigh = 0x48, Heat = 0x88, FramePointer = 0xA5;
}
constexpr uint16_t kEmberState = 0x9000, kEmberFlags = 0x0C00, kEmberOwner = 5, kEmberKind = 0xDE;
constexpr data::Ref kEmberFrames = data::Name::ObjectPictures, kEmberAnimation = data::Name::EmberAnimation;

}  // namespace

void push_block(uint16_t cell, uint16_t dir, uint16_t step) {
    constexpr uint16_t kPushedState = 0x9000, kPushedFlags = 0x0C00;
    if (!push_target_free(uint16_t(cell + step))) return;
    auto o = Object::allocate();
    if (!o) return;
    o->clear();
    (*o)->state = kPushedState;
    (*o)->flags = kPushedFlags;
    (*o)->push_side = dir;
    (*o)->push_step = step;
    (*o)->cell = cell;
    stage::CellCentre at = stage::Map::centre(cell);
    (*o)->x = at.x;
    (*o)->y = at.y;
    (*o)->own_palette = g_state->stage.push_block_palette;
    (*o)->palette = g_state->stage.push_block_palette;
    (*o)->kind = kPushBlockKind;
    (*o)->base_tile = g_state->stage.push_block_first;
    o->set_animation(kPushBlockAnimation);
}

void flame_over_ember(uint16_t cell) {
    if (cells::tile(cell) != tile::Ember) return;
    auto o = Object::allocate();
    if (!o) return;
    o->clear();
    (*o)->state = kEmberState;
    (*o)->flags = kEmberFlags;
    stage::CellCentre at = stage::Map::centre(cell);
    (*o)->x = at.x;
    (*o)->y = at.y;
    (*o)->owner = kEmberOwner;
    (*o)->own_palette = kEmberOwner;
    (*o)->kind = kEmberKind;
    (*o)->base_tile = g_state->stage.ember_first;
    (*o)->started = 1;
    (*o)->animations[7] = kEmberFrames;
    o->set_animation(kEmberAnimation);
    (*o)->tile_set = uint8_t(tables::ember_data(0));
    (*o)->burst_sound = uint8_t(tables::ember_data(0) >> 8);
    (*o)->palette_id = uint8_t(tables::ember_data(1));
    (*o)->hit_points = uint8_t(tables::ember_data(1) >> 8);
    (*o)->kind_index = tables::ember_data(2);
    (*o)->speed = tables::ember_data(3) & 0x00FF;
    (*o)->speed_fraction = tables::ember_data(3) & 0xFF00;
}

void flame_left_cell(uint16_t cell) {
    toggle_switch_panel(cell);
    toggle_gold_panels(cell);
}

void flame_meets_bomb(uint16_t gfx, bombs::Side opposite) {
    for (int i = 0; i < bombs::kSlots; i++) {
        bombs::Bomb b = bombs::Bomb::slot(i);
        if (!b.state() || !b.ticking() || b.gfx() != gfx) continue;
        b.state() |= bombs::state::TicksAlways | bombs::state::TicksInPause;
        b.fuse() = 2;
        b.flame(opposite)->cut();
        return;
    }
}

void flame_meets_item(uint16_t type, uint16_t cell, uint16_t gfx, bombs::Bomb source) {
    if (type == tile_type::Trap) {
        type = tile_type::Item;
        cells::first_picture(gfx) = kTrapBurnGfx;
        cells::under(cell) = 0;
    }
    if (type == tile_type::Item && (cells::picture(gfx) & 0x03FF) == kDissolvingBlock) {
        g_state->player.hazard_cell = cell;
        thrown::Thrown::debris_of(cell, gfx);
        return;
    }
    blocks::DissolvingBlock::burn(type, cell, gfx, uint8_t(source.attributes()));
}

}  // namespace items
