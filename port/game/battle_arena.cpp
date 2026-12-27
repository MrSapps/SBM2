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
#include "wram.hpp"
#include "shared_constants.hpp"
#include "data.hpp"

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
    constexpr uint16_t kSteps = 11;
    const uint16_t next = uint16_t(counter.step + 1);
    counter.step = next == kSteps ? kIdle : next;
}

// A row of the background's palette goes through its versions in the ROM.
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

// C0:42D9, 427B  Once the traveller has left the tunnel it is open again.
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
// Doors: each has its own pictures, one list of them per step, and its own cells.

struct DoorPictures { data::Ref pictures, cells; };
constexpr DoorPictures kDoors[] = {
    {data::Name::ArenaDoorSteps1, data::Name::ArenaDoorCells1},
    {data::Name::ArenaDoorSteps2, data::Name::ArenaDoorCells2},
    {data::Name::ArenaDoorSteps3, data::Name::ArenaDoorCells3},
    {data::Name::ArenaDoorSteps4, data::Name::ArenaDoorCells4},
};

// C0:385D, 38FA, 397F, 3A04
void move_door(const DoorPictures &door, StepCounter &counter) {
    constexpr data::Ref kFramesOfStep = data::Name::BattleArenaFramesOfStep, kPictureCodes = data::Name::DoorPictures;
    if (idle(counter)) return;
    const uint16_t step = counter.step;
    if (!step_is_due(counter.frames_left, wram::rom16(kFramesOfStep + step * 2u))) return;
    uint32_t picture = wram::rom24(door.pictures + step * 4u);
    for (uint32_t cell = door.cells; !(wram::rom16(cell) & 0x8000); cell += 2, picture += 2)
        cells::picture(wram::rom16(cell)) = wram::rom16(kPictureCodes + uint16_t(wram::rom16(picture) * 2));
    advance(counter);
}

// ---------------------------------------------------------------------------------------------
// Fire out of the floor: two groups of four places, each of which burns as a note is struck (bombs.cpp).

struct Place { data::Ref pictures, cells; };       // pictures: a list per step; cells: {graphics index, cell}
struct FireGroup { Place places[4]; };
constexpr FireGroup kFireGroups[] = {
    {{{data::Name::ArenaFireSteps1, data::Name::ArenaFireCells1}, {data::Name::ArenaFireSteps2, data::Name::ArenaFireCells2}, {data::Name::ArenaFireSteps3, data::Name::ArenaFireCells3}, {data::Name::ArenaFireSteps4, data::Name::ArenaFireCells4}}},
    {{{data::Name::ArenaFireSteps5, data::Name::ArenaFireCells5}, {data::Name::ArenaFireSteps6, data::Name::ArenaFireCells6}, {data::Name::ArenaFireSteps7, data::Name::ArenaFireCells7}, {data::Name::ArenaFireSteps8, data::Name::ArenaFireCells8}}},
};
constexpr uint16_t kLastFireStep = 10;

// C0:3E8A  A skull in the fire flies off.
void drive_out_skull(uint16_t cell, uint16_t gfx) {
    constexpr uint16_t kPicture = 0x03FF, kSkull = item_picture::Skull & kPicture;
    if (cells::tile(cell) != tile::Item || (cells::picture(gfx) & kPicture) != kSkull) return;
    thrown::Thrown::debris_of(cell, gfx);
}

// C0:3E2B, 3C38
void burn(uint16_t cell, uint16_t gfx, uint16_t picture, bool last, bool second_group) {
    constexpr uint16_t kUnbreakable = 0x00C1, kReached = 0xFFFF;
    if (cells::under(cell) == kUnbreakable) return;
    cells::picture(gfx) = picture;
    cells::tile(cell) = last ? uint16_t(cell_item::Special) : uint16_t(tile::Flame);
    // (The second group marks its cells with the picture's code instead.)
    cells::blast(cell) = last ? uint16_t(0) : second_group ? picture : kReached;
}

// C0:3C85, 3A92
void burn_group(int number) {
    const FireGroup &group = kFireGroups[number];
    StepCounter &counter = g_state->arena.fires[number];
    constexpr uint16_t kFrames = 3, kWithoutPalette = 0xE3FF;
    constexpr data::Ref kPictureCodes = data::Name::BurningPictures;
    if (idle(counter) || !step_is_due(counter.frames_left, kFrames)) return;
    const uint16_t step = counter.step;
    for (const Place &place : group.places) {
        uint32_t code = wram::rom24(place.pictures + step * 4u);
        for (uint32_t at = place.cells; !(wram::rom16(at) & 0x8000); at += 4, code += 2) {
            const uint16_t gfx = wram::rom16(at), cell = wram::rom16(at + 2);
            drive_out_skull(cell, gfx);
            const uint16_t picture = wram::rom16(kPictureCodes + uint16_t(wram::rom16(code) * 2));
            burn(cell, gfx, uint16_t((picture & kWithoutPalette) | g_state->arena.fire_colours[number]), step == kLastFireStep, number == 1);
        }
    }
    advance(counter);
}

// ---------------------------------------------------------------------------------------------
// Belts

constexpr uint16_t kFast = 0x0001, kReversed = 0x0002;       // ConveyorMode

// C0:41A0  The belts' colours run the way the belts do.
void move_belts() {
    constexpr uint16_t kFrames = 8, kFramesIfFast = 4, kRow = 6, kVersions = 4;
    constexpr data::Ref kColours = data::Name::BattleArenaColours;
    const uint16_t belts = g_state->arena.belts;
    if (!step_is_due(g_state->arena.belt_frames, belts & kFast ? kFramesIfFast : kFrames)) return;
    const uint16_t version = uint16_t(g_state->arena.belt_version + (belts & kReversed ? -1 : 1)) & (kVersions - 1);
    g_state->arena.belt_version = version;
    show_colours(kColours, version, kRow);
}

struct Lever { uint16_t frames, switches, gfx; data::Ref pictures_on, pictures_off; };
constexpr Lever kDirectionLever{4, kReversed, 0x0210, data::Name::DirectionLeverOn, data::Name::DirectionLeverOff};
constexpr Lever kSpeedLever{5, kFast, 0x0290, data::Name::SpeedLeverOn, data::Name::SpeedLeverOff};

// C0:40EF, 4086  The lever moves over; the belts switch as it starts.
void move_lever(const Lever &lever, StepCounter &counter) {
    if (idle(counter)) return;
    const uint16_t step = counter.step;
    if (step == 0) g_state->arena.belts ^= lever.switches;
    if (!step_is_due(counter.frames_left, lever.frames)) return;
    const bool on = g_state->arena.belts & lever.switches;
    const uint16_t picture = wram::rom16((on ? lever.pictures_on : lever.pictures_off) + step * 2u);
    if (picture & 0x8000) {
        counter.step = kIdle;
        counter.frames_left = 0;
        return;
    }
    cells::picture(lever.gfx) = picture;
    cells::first_picture(lever.gfx) = picture;
    counter.step = uint16_t(step + 1);
}

// C0:3748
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
    constexpr data::Ref kDim = data::Name::BattleArenaDim, kLit = data::Name::BattleArenaLit;
    constexpr int kSpots = 4;
    constexpr uint32_t kSource = 8;
    if (++g_state->arena.lights_calls < kCallsBetween) return;
    g_state->arena.lights_calls = 0;
    g_state->arena.lights_bright ^= 1;
    const uint32_t records = g_state->arena.lights_bright & 1 ? kLit : kDim;
    for (int i = 0; i < kSpots; i++) {
        const uint32_t from = records + i * kSource;
        AnimatedTile &tile = g_state->graphics.animated[i];
        tile = {wram::rom8(from), wram::rom8(from + 1), wram::rom8(from + 2), wram::rom8(from + 2)};
        for (uint32_t k = 0; k < 5; k++) tile.pictures[k] = wram::rom8(from + 3 + k);
    }
    g_state->graphics.animated[kSpots].flags = AnimatedTile::kEnd;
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
        for (int i = 0; i < 4; i++) move_door(kDoors[i], g_state->arena.doors[i]);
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
        move_lever(kDirectionLever, g_state->arena.belt_lever);
        move_lever(kSpeedLever, g_state->arena.speed_lever);
        break;
    case Id::Holes:
        cycle_colours(6, 4, data::at(data::Name::GlitterColours), kGlitterRow);
        break;
    default:
        break;
    }
}

}  // namespace battle_arena

// C0:36E6
