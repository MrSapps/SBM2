// The battle arenas' machinery: see battle_arena.hpp.
#include "battle_arena.hpp"

#include "crowd.hpp"
#include "object_list.hpp"
#include "objects.hpp"
#include "player.hpp"
#include "stage.hpp"
#include "thrown.hpp"
#include "tiles.hpp"
#include "palette.hpp"
#include "cells.hpp"
#include "shared_constants.hpp"
#include "arena_tables.hpp"
#include "data.hpp"
#include "tile_animation.hpp"

namespace battle_arena {
namespace {

constexpr uint16_t kIdle = 0xFFFF;                // a counter whose animation does not run

bool idle(const StepCounter &counter) { return counter.step & 0x8000; }

// Counts the frames between two steps down; whether this frame makes one, and then the count starts again.
bool step_is_due(uint16_t &frames_left, uint16_t frames) {
    if (frames_left > 1) {
        --frames_left;
        return false;
    }
    frames_left = frames;
    return true;
}

// The next step of an animation; after the last one it rests.
void advance(StepCounter &counter) {
    const uint16_t next = uint16_t(counter.step + 1);
    counter.step = next == arena_tables::kSteps ? kIdle : next;
}

// A row of the background's palette goes through its versions in the data.
void show_colours(uint32_t versions, uint16_t version, uint16_t row) {
    constexpr uint32_t kRowBytes = 0x20;
    core::Palette::set_row(row, versions + version * kRowBytes);
}

void cycle_colours(uint16_t frames, uint16_t count, uint32_t versions, uint16_t row) {
    if (!step_is_due(g_state->arena.colour_frames, frames)) return;
    const uint16_t version = uint16_t(g_state->arena.colour_version + 1) & uint16_t(count - 1);
    g_state->arena.colour_version = version;
    show_colours(versions, version, row);
}

// ---------------------------------------------------------------------------------------------
// Tunnels

enum { kLeftTraveller, kRightTraveller };
constexpr uint16_t kShut = 0x00FB;                // code of the exits while something is on its way

constexpr Tunnel::End kEnds[] = {
    {0x0108, 0x0788, 0x0808, 0x0001, kLeftTraveller},
    {0x0808, 0x0188, 0x0108, 0x0002, kLeftTraveller},
    {0x0118, 0x0798, 0x0818, 0x0004, kRightTraveller},
    {0x0818, 0x0198, 0x0118, 0x0008, kRightTraveller},
};

struct Pair { uint16_t busy_bits; int traveller; uint16_t upper_exit, lower_exit; };
constexpr Pair kLeftTunnel{0x0003, kLeftTraveller, 0x0188, 0x0788}, kRightTunnel{0x000C, kRightTraveller, 0x0198, 0x0798};

void set_exit(uint16_t cell, uint16_t code) {
    cells::tile(cell) = code;
    cells::under(cell) = code;
}

// Once the traveller has left the tunnel it is open again.
void let_out(const Pair &tunnel) {
    constexpr uint16_t kSlot = 0x0FFF, kTypeCode = 0x00FF;
    if (!(g_state->arena.tunnels_busy & tunnel.busy_bits)) return;
    const Object traveller(uint16_t(0x8000 | (g_state->arena.travellers[tunnel.traveller] & kSlot)));
    if ((cells::under(traveller->cell) & kTypeCode) == tile_type::NoBombs) return;
    uint16_t &status = traveller->status;
    if (!(status & player::status::BeingThrown)) status &= uint16_t(~(player::status::OutOfReach | player::status::Stunned));
    g_state->arena.tunnels_busy &= uint16_t(~tunnel.busy_bits);
    g_state->arena.travellers[tunnel.traveller] = 0;
    set_exit(tunnel.upper_exit, tile::Empty);
    set_exit(tunnel.lower_exit, tile::Empty);
}

// ---------------------------------------------------------------------------------------------
// Doors

void move_door(const arena_tables::Door &door, StepCounter &counter) {
    if (idle(counter)) return;
    const uint16_t step = counter.step;
    if (!step_is_due(counter.frames_left, arena_tables::all().door_frames[step])) return;
    for (size_t n = 0; n < door.places.size(); n++) cells::picture(door.places[n]) = door.steps[step][n];
    advance(counter);
}

// ---------------------------------------------------------------------------------------------
// Fire out of the floor: two groups of four, each of which burns as a note is struck (bombs.cpp).

constexpr uint16_t kLastFireStep = arena_tables::kSteps - 1;

// A skull in the fire flies off.
void drive_out_skull(uint16_t cell, uint16_t gfx) {
    constexpr uint16_t kPicture = 0x03FF, kSkull = item_picture::Skull & kPicture;
    if (cells::tile(cell) != tile::Item || (cells::picture(gfx) & kPicture) != kSkull) return;
    thrown::Thrown::debris_of(cell, gfx);
}

void burn(uint16_t cell, uint16_t gfx, uint16_t picture, bool last, bool second_group) {
    constexpr uint16_t kUnbreakable = 0x00C1, kReached = 0xFFFF;
    if (cells::under(cell) == kUnbreakable) return;
    cells::picture(gfx) = picture;
    cells::tile(cell) = last ? uint16_t(cell_item::Special) : uint16_t(tile::Flame);
    // (The second group marks its cells with the picture's code instead.)
    cells::blast(cell) = last ? uint16_t(0) : second_group ? picture : kReached;
}

void burn_group(int number) {
    StepCounter &counter = g_state->arena.fires[number];
    constexpr uint16_t kFrames = 3, kWithoutPalette = 0xE3FF;
    if (idle(counter) || !step_is_due(counter.frames_left, kFrames)) return;
    const uint16_t step = counter.step;
    for (const arena_tables::Fire &fire : arena_tables::all().fires[size_t(number)]) {
        for (size_t n = 0; n < fire.places.size(); n++) {
            const auto [gfx, cell] = fire.places[n];
            drive_out_skull(cell, gfx);
            burn(cell, gfx, uint16_t((fire.steps[step][n] & kWithoutPalette) | g_state->arena.fire_colours[number]), step == kLastFireStep, number == 1);
        }
    }
    advance(counter);
}

// ---------------------------------------------------------------------------------------------
// Belts

constexpr uint16_t kFast = 0x0001, kReversed = 0x0002;       // ConveyorMode

// The belts' colours run the way the belts do.
void move_belts() {
    constexpr uint16_t kFrames = 8, kFramesIfFast = 4, kRow = 6, kVersions = 4;
    constexpr data::Ref kColours = data::Name::BattleArenaColours;
    const uint16_t belts = g_state->arena.belts;
    if (!step_is_due(g_state->arena.belt_frames, belts & kFast ? kFramesIfFast : kFrames)) return;
    const uint16_t version = uint16_t(g_state->arena.belt_version + (belts & kReversed ? -1 : 1)) & (kVersions - 1);
    g_state->arena.belt_version = version;
    show_colours(kColours, version, kRow);
}

struct Lever { uint16_t frames, switches, gfx; };
constexpr Lever kDirectionLever{4, kReversed, 0x0210}, kSpeedLever{5, kFast, 0x0290};

// The lever moves over; the belts switch as it starts.
void move_lever(const Lever &lever, const arena_tables::Lever &looks, StepCounter &counter) {
    if (idle(counter)) return;
    const uint16_t step = counter.step;
    if (step == 0) g_state->arena.belts ^= lever.switches;
    if (!step_is_due(counter.frames_left, lever.frames)) return;
    const auto &pictures = g_state->arena.belts & lever.switches ? looks.on : looks.off;
    if (step >= pictures.size()) {
        counter.step = kIdle;
        counter.frames_left = 0;
        return;
    }
    cells::picture(lever.gfx) = pictures[step];
    cells::first_picture(lever.gfx) = pictures[step];
    counter.step = uint16_t(step + 1);
}

void find_power_spots() {
    constexpr uint16_t kPowerSpot = 0x14;
    if (g_state->stage.machine_set_up & 1) return;
    stage::Map::find(stage::Layer::Floor, kPowerSpot, g_state->field.special);
    g_state->stage.machine_set_up |= 1;
}

}  // namespace

Id current() { return Id(uint16_t(g_state->stage.number)); }

const Tunnel::End *Tunnel::at(uint16_t cell) {
    for (const End &end : kEnds)
        if (end.mouth == cell) return &end;
    return nullptr;
}

bool Tunnel::is_free(const End &end) {
    constexpr uint16_t kLeftBusy = 0x0003;
    if (cells::tile(end.exit) != tile::Empty) return false;
    for (const Object &o : object_list::all())
        if (o->cell == end.exit || o->cell == end.exit_inside) return false;
    return !(g_state->arena.tunnels_busy & kLeftBusy);   // (the original asks for the left one at all four ends)
}

void Tunnel::enter(const End &end, uint16_t traveller) {
    set_exit(end.exit, kShut);
    g_state->arena.travellers[end.traveller] = traveller;
    g_state->arena.tunnels_busy |= end.busy_bit;
}

void open(Door door) { g_state->arena.doors[int(door)].step = 0; }
void reverse_belts() { g_state->arena.belt_lever.step = 0; }
void switch_belt_speed() { g_state->arena.speed_lever.step = 0; }

void change_glow() {
    constexpr uint16_t kCallsBetween = 0x0280;
    if (++g_state->arena.lights_calls < kCallsBetween) return;
    g_state->arena.lights_calls = 0;
    g_state->arena.lights_bright ^= 1;
    const arena_tables::Tables &t = arena_tables::all();
    AnimatedTile *tile = g_state->graphics.animated;
    for (const stage_tables::MovingTile &spot : g_state->arena.lights_bright & 1 ? t.lit_floor : t.dim_floor) {
        *tile = stage::TileAnimation::start(spot);
        tile->wait = tile->period;
        tile++;
    }
    tile->flags = AnimatedTile::kEnd;
}

void update() {
    constexpr uint16_t kGlitterRow = 6, kLampRow = 7;
    switch (current()) {
    case Id::Tunnels:
        let_out(kLeftTunnel);
        let_out(kRightTunnel);
        crowd::move_players();
        break;
    case Id::Doors:
        for (int i = 0; i < 4; i++) move_door(arena_tables::all().doors[size_t(i)], g_state->arena.doors[i]);
        break;
    case Id::FloorFire:
        for (int i = 0; i < 2; i++) burn_group(i);
        break;
    case Id::PowerSpots:
        find_power_spots();
        break;
    case Id::Belts:
        g_state->stage.belts_run = 0xFFFF;
        move_belts();
        cycle_colours(4, 2, data::at(data::Name::LampColours), kLampRow);
        move_lever(kDirectionLever, arena_tables::all().direction_lever, g_state->arena.belt_lever);
        move_lever(kSpeedLever, arena_tables::all().speed_lever, g_state->arena.speed_lever);
        break;
    case Id::Holes:
        cycle_colours(6, 4, data::at(data::Name::GlitterColours), kGlitterRow);
        break;
    default:
        break;
    }
}

}  // namespace battle_arena

