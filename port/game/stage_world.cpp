// The worlds' own machinery: see stage_world.hpp.
#include "stage_world.hpp"

#include "bombs.hpp"
#include "magnet.hpp"
#include "object_list.hpp"
#include "objects.hpp"
#include "player.hpp"
#include "sound.hpp"
#include "stage.hpp"
#include "tiles.hpp"
#include "palette.hpp"
#include "wram.hpp"
#include "shared_constants.hpp"
#include "data.hpp"

// The tables in the ROM that only this file reads.
namespace rom {
// The cell of world 4 where the second shuttle appears.
inline uint16_t second_shuttle_cell(uint16_t number) { return wram::rom16(data::at(data::Name::StageWorldSecondShuttleCell) + number * 2u); }
}  // namespace rom

namespace stage_world {
namespace {

constexpr uint16_t kFirstPlayer = 0x8000;

uint16_t world() { return (g_state->stage.number & 0xF0) >> 4; }
uint16_t number_in_world() { return g_state->stage.number & 0x0F; }

// Whether this is the first frame of the stage: then the world is set up.
bool first_frame() {
    if (g_state->stage.machine_set_up & 1) return false;
    g_state->stage.machine_set_up |= 1;
    return true;
}

// ---------------------------------------------------------------------------------------------
// The colours of the background: a row of the palette goes through a few versions in the ROM.

struct ColourCycle { uint16_t frames, versions; data::Ref colours; uint16_t row; };
constexpr ColourCycle kFurnaceGlow{0x10, 4, data::Name::FurnaceGlowColours, 2}, kBeltLights{0x0C, 2, data::Name::BeltLightColours, 3}, kWaterGlitter{0x10, 2, data::Name::WaterGlitterColours, 2},
                      kLightsOff{0x10, 4, data::Name::LightsOffColours, 2}, kLightsOn{0x10, 4, data::Name::LightsOnColours, 2};

// C1:42A5, 42FD, 4355, 43AD, 4410
void cycle(const ColourCycle &c) {
    constexpr uint16_t kBossStage = 7;            // (the boss has the colours)
    constexpr uint32_t kRowBytes = 0x20;
    if (number_in_world() == kBossStage) return;
    if (g_state->stage.machine_frames > 1) {
        --g_state->stage.machine_frames;
        return;
    }
    g_state->stage.machine_frames = c.frames;
    uint16_t version = uint16_t(g_state->stage.machine_version + 1);
    if (version == c.versions) version = 0;
    g_state->stage.machine_version = version;
    core::Palette::set_row(c.row, c.colours + version * kRowBytes);
}

// ---------------------------------------------------------------------------------------------
// Switches of worlds 2 and 4: a cell whose picture shows that it has gone down. Each works once.

struct FloorSwitch { SpecialCell (FieldState::*cell)[2]; uint16_t pressed_picture, done; };
constexpr FloorSwitch kFurnaceButton{&FieldState::button, 0x1CC8, 0x0001}, kShuttleSwitch{&FieldState::shuttle_switch, 0x0B26, 0x0002};

bool goes_down(const FloorSwitch &s) {
    const SpecialCell &cell = (g_state->field.*s.cell)[0];
    if (cell.state & 0x8000) return false;   // (none in this stage)
    if (g_state->stage.switches_done & s.done) return false;
    if (cells::picture(cell.picture) != s.pressed_picture) return false;
    g_state->stage.switches_done |= s.done;
    sound::play(sound::Effect::SwitchPressed);
    return true;
}

// ---------------------------------------------------------------------------------------------
// World 1

void update_world1() {
    constexpr uint16_t kPowerSpot = 0x14;
    if (first_frame()) {
        stage::Map::find(stage::Layer::Floor, kPowerSpot, g_state->field.special);
        Magnet::find_all();
    }
    for (int i = 0; i < Magnet::kSlots; i++)
        if (const auto magnet = Magnet::slot(i)) magnet->update();
}

// ---------------------------------------------------------------------------------------------
// World 2: a bomb in the furnace sets the machine going; from then on the fuses are lit again and again.

constexpr uint16_t kMachineRuns = 0x0001;

// C1:49D2
bool in_furnace(uint16_t cell) {
    for (const CellPlace &place : g_state->field.special)
        if (place.cell == cell) return true;
    return false;
}

// C1:499B
void start_machine() {
    constexpr uint16_t kGoesOff = 0x4000, kFirstWait = 0x40;   // of a bomb's state
    if (g_state->stage.furnace & kMachineRuns) return;
    for (int i = 0; const auto bomb = bombs::listed(i); i++) {
        if (!(bomb->state() & kGoesOff) || !in_furnace(bomb->cell())) continue;
        g_state->stage.furnace_time = kFirstWait;
        g_state->stage.furnace |= kMachineRuns;
        break;
    }
}

// C1:4922
void light_fuses() {
    constexpr uint16_t kFramesBetween = 0x0280;
    constexpr int kFuseAnimations = 3;
    constexpr uint8_t kWaits = 0x02;              // of an animation's flags
    if (!(g_state->stage.furnace & kMachineRuns)) return;
    if (g_state->stage.furnace_time > 1) {
        --g_state->stage.furnace_time;
        return;
    }
    g_state->stage.furnace_time = kFramesBetween;
    for (int i = 0; i < kFuseAnimations; i++) g_state->graphics.animated[i].flags &= uint8_t(~kWaits);
    for (const auto &[cell, gfx] : g_state->field.fuses) {
        cells::tile(cell) = tile::Flame;
        cells::under(cell) = cell_item::Fire;
        cells::picture(gfx) = cells::first_picture(gfx);
    }
    sound::play(sound::Effect::FuseLit);
}

void update_world2() {
    constexpr uint16_t kFurnace = 0xE7, kHiddenPicture = 0x1C0E, kPushBlock = tile::Solid | tile::Occupied | tile_type::PushBlock;
    if (first_frame()) {
        stage::Map::find(stage::Layer::Floor, kFurnace, g_state->field.special);
        stage::Map::find(stage::Layer::Floor, cell_item::Special, g_state->field.fuses);
        g_state->stage.furnace = 0;
    }
    cycle(kFurnaceGlow);
    player::Player(kFirstPlayer).fly_off_spring();
    start_machine();
    light_fuses();
    if (goes_down(kFurnaceButton)) {              // C1:4897  the hidden block comes up
        cells::tile(g_state->field.button_block[0].cell) = kPushBlock;
        cells::picture(g_state->field.button_block[0].picture) = kHiddenPicture;
    }
}

// ---------------------------------------------------------------------------------------------
// World 3

void update_world3() {
    const player::Player player(kFirstPlayer);
    g_state->stage.belts_run = 0xFFFF;
    cycle(kBeltLights);
    player.fly_off_spring();
    player.mind_the_belts();
}

// ---------------------------------------------------------------------------------------------
// World 4

// C1:4AD7  A second shuttle, made after the first.
void add_shuttle() {
    constexpr uint16_t kShuttle = 0xDC, kFirstOther = 5;
    constexpr uint16_t kState = 0x9002, kFlags = 0x0C00;
    const auto shuttle = Object::allocate();
    if (!shuttle) return;
    shuttle->clear();
    for (const Object &first : object_list::from(kFirstOther)) {
        if (first->kind != kShuttle) continue;
        (*shuttle)->animations[0] = first->animations[0];
        (*shuttle)->base_tile = first->base_tile;
        (*shuttle)->own_palette = first->own_palette;
        (*shuttle)->palette = first->palette;
        (*shuttle)->speed = first->speed;
        (*shuttle)->speed_fraction = first->speed_fraction;
        (*shuttle)->state = kState;
        (*shuttle)->flags = kFlags;
        const stage::CellCentre at = stage::Map::centre(rom::second_shuttle_cell(number_in_world()));
        (*shuttle)->x = at.x;
        (*shuttle)->y = at.y;
        (*shuttle)->kind = kShuttle;
        return;
    }
}

void update_world4() {
    cycle(kWaterGlitter);
    if (goes_down(kShuttleSwitch)) add_shuttle();
}

// ---------------------------------------------------------------------------------------------
// World 5: lists of cells that wait for the player.

// C1:4BED, 4D5E  Every cell of the map with `code`.
template <int N>
void list(SpecialCell (&cells)[N], uint16_t code) {
    CellPlaces found;
    stage::Map::find(stage::Layer::Tile, code, found);
    int n = 0;
    for (const CellPlace &place : found)
        if (n < N - 1) cells[n++] = {0, place.cell, place.picture, 0};
    cells[n].state = SpecialCell::kEnd;
}

constexpr uint16_t kDone = 0x0001, kPlayerNear = 0x8000;   // state of both
constexpr uint16_t kCracked = 0x4000;             // of crumbling floor
constexpr uint16_t kTrapCell = 0x63, kCrumblingCell = 0x25;

void show(uint16_t gfx, uint16_t picture) {
    cells::picture(gfx) = picture;
    cells::first_picture(gfx) = picture;
}
void put(uint16_t cell, uint16_t code) {
    cells::tile(cell) = code;
    cells::under(cell) = code;
}

// C1:4CAB  Which traps are next to the player.
void look_for_player() {
    for (SpecialCell *t = g_state->field.traps; !t->is_end(); t++) t->state &= uint16_t(~kPlayerNear);
    const Object player(kFirstPlayer);
    player.update_tile();
    const uint16_t at = player->cell;
    for (SpecialCell *t = g_state->field.traps; !t->is_end(); t++) {
        if (t->state & kDone) continue;
        const uint16_t cell = t->cell;
        if (cells::tile(cell) != kTrapCell) {
            t->state |= kDone;
            continue;
        }
        for (uint16_t step : {uint16_t(2), uint16_t(-2), uint16_t(-0x80), uint16_t(0x80)})
            if (cell == uint16_t(at + step)) t->state |= kPlayerNear;
    }
}

// C1:4C4A  A trap looks like plain floor, and blinks when the player is next to it.
void update_traps() {
    constexpr uint16_t kHidden = 0x1808, kBlinkA = 0x1B8E, kBlinkB = 0x1BA0, kBlinkFrames = 0x02;
    look_for_player();
    for (SpecialCell *t = g_state->field.traps; !t->is_end(); t++) {
        if (t->state & kDone) continue;
        const bool second = g_state->frame.shown & kBlinkFrames;
        cells::picture(t->picture) = !(t->state & kPlayerNear) ? kHidden : second ? kBlinkB : kBlinkA;
    }
}

// C1:4B43  Floor the player has stepped off cracks, and the second time it is a hole.
void update_crumbling_floor() {
    constexpr uint16_t kCrackedPicture = 0x1828, kHolePicture = 0x1826;
    const uint16_t player_cell = g_state->objects.records[0].cell;
    for (SpecialCell *c = g_state->field.crumbling; !c->is_end(); c++) {
        if ((c->state & kDone) || !(c->state & kPlayerNear) || c->cell == player_cell) continue;
        if ((cells::tile(c->cell) & tile::TypeMask) != kCrumblingCell) continue;
        c->state &= uint16_t(~kPlayerNear);
        if (!(c->state & kCracked)) {
            c->state |= kCracked;
            show(c->picture, kCrackedPicture);
            put(c->cell, cells::tile(c->cell) | tile::Occupied);
        } else {
            c->state |= kDone;
            show(c->picture, kHolePicture);
            put(c->cell, tile::Hole);
        }
    }
}

void update_world5() {
    if (first_frame()) {
        list(g_state->field.traps, kTrapCell);
        list(g_state->field.crumbling, kCrumblingCell);
    }
    cycle(g_state->field.light_switch[0].state & 1 ? kLightsOff : kLightsOn);   // (no switch at all: $FFFF)
    update_traps();
    update_crumbling_floor();
}

}  // namespace

void step_on_crumbling_floor(uint16_t cell) {
    for (SpecialCell *c = g_state->field.crumbling; !c->is_end(); c++)
        if (c->cell == cell) {
            c->state |= kPlayerNear;
            return;
        }
}

void trap_has_sprung(uint16_t cell) {
    for (SpecialCell *t = g_state->field.traps; !t->is_end(); t++)
        if (t->cell == cell) {
            t->state |= kDone;
            return;
        }
}

void update() {
    switch (world()) {
    case 1: update_world1(); break;
    case 2: update_world2(); break;
    case 3: update_world3(); break;
    case 4: update_world4(); break;
    case 5: update_world5(); break;
    default: break;
    }
}

}  // namespace stage_world
