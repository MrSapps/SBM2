// The battle arenas' machinery: see battle_arena.hpp.
#include "battle_arena.hpp"

#include "crowd.hpp"
#include "dead_scratch.h"
#include "objects.hpp"
#include "player.hpp"
#include "stage.hpp"
#include "thrown.hpp"
#include "tiles.hpp"
#include "wram.hpp"

namespace battle_arena {
namespace {

namespace addr = wram::addr;

constexpr uint16_t kIdle = 0xFFFF;                // a counter whose animation does not run
constexpr uint32_t kListTag = 0x1C;

bool idle(uint32_t counter) { return wram::u16(counter) & 0x8000; }

// Counts the frames between two steps down; whether this frame makes one, and then the count starts again.
bool step_is_due(uint32_t frames_left, uint16_t frames) {
    if (wram::u16(frames_left) > 1) {
        --wram::u16(frames_left);
        return false;
    }
    wram::u16(frames_left) = frames;
    return true;
}

// The next step of an animation; after the last one it rests.
void advance(uint32_t counter) {
    constexpr uint16_t kSteps = 11;
    const uint16_t next = uint16_t(wram::u16(counter) + 1);
    wram::u16(counter) = next == kSteps ? kIdle : next;
}

// A row of the background's palette goes through its versions in the ROM.
void show_colours(uint32_t versions, uint16_t version, uint16_t row) {
    constexpr uint32_t kPalette = 0x7E2420, kRowSize = 0x20;
    for (uint32_t i = 0; i < kRowSize; i += 2) wram::u16(kPalette + row * kRowSize + i) = wram::rom16(versions + version * kRowSize + i);
}
constexpr uint32_t kColourFrames = 0x7E5CC0, kColourVersion = 0x7E5CC2;

void cycle_colours(uint16_t frames, uint16_t count, uint32_t versions, uint16_t row) {
    if (!step_is_due(kColourFrames, frames)) return;
    const uint16_t version = uint16_t(wram::u16(kColourVersion) + 1) & uint16_t(count - 1);
    wram::u16(kColourVersion) = version;
    show_colours(versions, version, row);
}

// ---------------------------------------------------------------------------------------------
// Tunnels

constexpr uint32_t kTunnelsBusy = 0x7E5D04;
constexpr uint32_t kLeftTraveller = 0x7E5D06, kRightTraveller = 0x7E5D08;
constexpr uint16_t kShut = 0x00FB;                // code of the exits while something is on its way

constexpr Tunnel::End kEnds[] = {
    {0x0108, 0x0788, 0x0808, 0x0001, kLeftTraveller},
    {0x0808, 0x0188, 0x0108, 0x0002, kLeftTraveller},
    {0x0118, 0x0798, 0x0818, 0x0004, kRightTraveller},
    {0x0818, 0x0198, 0x0118, 0x0008, kRightTraveller},
};

struct Pair { uint16_t busy_bits; uint32_t traveller; uint16_t upper_exit, lower_exit; };
constexpr Pair kLeftTunnel{0x0003, kLeftTraveller, 0x0188, 0x0788}, kRightTunnel{0x000C, kRightTraveller, 0x0198, 0x0798};

void set_exit(uint16_t cell, uint16_t code) {
    wram::tile(cell) = code;
    wram::cell_item(cell) = code;
}

// C0:42D9, 427B  Once the traveller has left the tunnel it is open again.
void let_out(const Pair &tunnel) {
    constexpr uint16_t kSlot = 0x0FFF, kTypeCode = 0x00FF;
    if (!(wram::u16(kTunnelsBusy) & tunnel.busy_bits)) return;
    const Object traveller(uint16_t(0x8000 | (wram::u16(tunnel.traveller) & kSlot)));
    if ((wram::cell_item(traveller.u16(Object::Cell)) & kTypeCode) == tile_type::NoBombs) return;
    auto status = traveller.u16(Object::Status);
    if (!(status & player::status::BeingThrown)) status &= uint16_t(~(player::status::OutOfReach | player::status::Stunned));
    wram::u16(kTunnelsBusy) &= uint16_t(~tunnel.busy_bits);
    wram::u16(tunnel.traveller) = 0;
    set_exit(tunnel.upper_exit, tile::Empty);
    set_exit(tunnel.lower_exit, tile::Empty);
}

// ---------------------------------------------------------------------------------------------
// Doors: each has its own pictures, one list of them per step, and its own cells.

struct DoorPictures { uint32_t counter, frames_left, pictures, cells; };
constexpr DoorPictures kDoors[] = {
    {0x7E5CF2, 0x7E5CFA, 0xC33789, 0xC5E4B4},
    {0x7E5CF4, 0x7E5CFC, 0xC337B5, 0xC5E4D0},
    {0x7E5CF6, 0x7E5CFE, 0xC337E1, 0xC5E504},
    {0x7E5CF8, 0x7E5D00, 0xC3380D, 0xC5E4EC},
};

// C0:385D, 38FA, 397F, 3A04
void move_door(const DoorPictures &door) {
    constexpr uint32_t kFramesOfStep = 0xC5E49C, kPictureCodes = 0xC33709;
    if (idle(door.counter)) return;
    const uint16_t step = wram::u16(door.counter);
    if (!step_is_due(door.frames_left, wram::rom16(kFramesOfStep + step * 2u))) return;
    uint32_t picture = wram::rom24(door.pictures + step * 4u);
    for (uint32_t cell = door.cells; !(wram::rom16(cell) & 0x8000); cell += 2, picture += 2)
        wram::tile_gfx(wram::rom16(cell)) = wram::rom16(kPictureCodes + uint16_t(wram::rom16(picture) * 2));
    advance(door.counter);
}

// ---------------------------------------------------------------------------------------------
// Fire out of the floor: two groups of four places, each of which burns as a note is struck (bombs.cpp).

struct Place { uint32_t pictures, cells; };       // pictures: a list per step; cells: {graphics index, cell}
struct FireGroup { uint32_t counter, frames_left, attributes; Place places[4]; };
constexpr FireGroup kFireGroups[] = {
    {0x7E5CDE, 0x7E5CE0, 0x7E5CEE, {{0xC32F79, 0xC5E596}, {0xC32FA5, 0xC5E5CC}, {0xC32FD1, 0xC5E628}, {0xC32FFD, 0xC5E602}}},
    {0x7E5CE2, 0x7E5CE4, 0x7E5CF0, {{0xC33029, 0xC5E64E}, {0xC33055, 0xC5E674}, {0xC33081, 0xC5E6B0}, {0xC330AD, 0xC5E69A}}},
};
constexpr uint16_t kLastFireStep = 10;

// C0:3E8A  A skull in the fire flies off.
void drive_out_skull(uint16_t cell, uint16_t gfx) {
    constexpr uint16_t kPicture = 0x03FF, kSkull = item_picture::Skull & kPicture;
    if (wram::tile(cell) != tile::Item || (wram::tile_gfx(gfx) & kPicture) != kSkull) return;
    thrown::Thrown::debris_of(cell, gfx, wram::u16(kListTag));
}

// C0:3E2B, 3C38
void burn(uint16_t cell, uint16_t gfx, uint16_t picture, bool last, bool second_group) {
    constexpr uint16_t kUnbreakable = 0x00C1, kReached = 0xFFFF;
    if (wram::cell_item(cell) == kUnbreakable) return;
    wram::tile_gfx(gfx) = picture;
    wram::tile(cell) = last ? uint16_t(cell_item::Special) : uint16_t(tile::Flame);
    // (The second group marks its cells with the picture's code instead.)
    wram::blast_map(cell) = last ? uint16_t(0) : second_group ? picture : kReached;
}

// C0:3C85, 3A92
void burn_group(const FireGroup &group) {
    constexpr uint16_t kFrames = 3, kWithoutPalette = 0xE3FF;
    constexpr uint32_t kPictureCodes = 0xC312DC;
    if (idle(group.counter) || !step_is_due(group.frames_left, kFrames)) return;
    const uint16_t step = wram::u16(group.counter);
    for (const Place &place : group.places) {
        uint32_t code = wram::rom24(place.pictures + step * 4u);
        for (uint32_t at = place.cells; !(wram::rom16(at) & 0x8000); at += 4, code += 2) {
            const uint16_t gfx = wram::rom16(at), cell = wram::rom16(at + 2);
            drive_out_skull(cell, gfx);
            const uint16_t picture = wram::rom16(kPictureCodes + uint16_t(wram::rom16(code) * 2));
            burn(cell, gfx, uint16_t((picture & kWithoutPalette) | wram::u16(group.attributes)), step == kLastFireStep, &group == &kFireGroups[1]);
        }
    }
    advance(group.counter);
}

// ---------------------------------------------------------------------------------------------
// Belts

constexpr uint16_t kFast = 0x0001, kReversed = 0x0002;       // ConveyorMode
constexpr uint32_t kBeltsRun = 0x7E5D60;          // bit 15: bombs ride along
constexpr uint32_t kBeltFrames = 0x7E5CB8, kBeltVersion = 0x7E5CBA;

// C0:41A0  The belts' colours run the way the belts do.
void move_belts() {
    constexpr uint16_t kFrames = 8, kFramesIfFast = 4, kRow = 6, kVersions = 4;
    constexpr uint32_t kColours = 0xC1DBFE;
    const uint16_t belts = wram::u16(addr::ConveyorMode);
    if (!step_is_due(kBeltFrames, belts & kFast ? kFramesIfFast : kFrames)) return;
    const uint16_t version = uint16_t(wram::u16(kBeltVersion) + (belts & kReversed ? -1 : 1)) & (kVersions - 1);
    wram::u16(kBeltVersion) = version;
    show_colours(kColours, version, kRow);
}

struct Lever { uint32_t counter, frames_left; uint16_t frames, switches, gfx; uint32_t pictures_on, pictures_off; };
constexpr Lever kDirectionLever{0x7E5CC4, 0x7E5CC8, 4, kReversed, 0x0210, 0xC5E3EC, 0xC5E3F4};
constexpr Lever kSpeedLever{0x7E5CC6, 0x7E5CCA, 5, kFast, 0x0290, 0xC5E3FC, 0xC5E404};

// C0:40EF, 4086  The lever moves over; the belts switch as it starts.
void move_lever(const Lever &lever) {
    if (idle(lever.counter)) return;
    const uint16_t step = wram::u16(lever.counter);
    if (step == 0) wram::u16(addr::ConveyorMode) ^= lever.switches;
    if (!step_is_due(lever.frames_left, lever.frames)) return;
    const bool on = wram::u16(addr::ConveyorMode) & lever.switches;
    const uint16_t picture = wram::rom16((on ? lever.pictures_on : lever.pictures_off) + step * 2u);
    if (picture & 0x8000) {
        wram::u16(lever.counter) = kIdle;
        wram::u16(lever.frames_left) = 0;
        return;
    }
    wram::tile_gfx(lever.gfx) = picture;
    wram::tile_gfx_saved(lever.gfx) = picture;
    wram::u16(lever.counter) = uint16_t(step + 1);
}

// C0:3748
void find_power_spots() {
    constexpr uint32_t kSetUp = 0x7E5D58, kSpots = 0x7E2FF0;   // bit 0
    constexpr uint16_t kPowerSpot = 0x14;
    if (wram::u16(kSetUp) & 1) return;
    stage::Map::find(stage::Layer::Floor, kPowerSpot, kSpots);
    wram::u16(kSetUp) |= 1;
}

}  // namespace

Id current() { return Id(uint16_t(wram::u16(addr::CurrentStage))); }

const Tunnel::End *Tunnel::at(uint16_t cell) {
    for (const End &end : kEnds)
        if (end.mouth == cell) return &end;
    return nullptr;
}

bool Tunnel::is_free(const End &end) {
    constexpr uint16_t kListEnd = 0xFFFF, kLeftBusy = 0x0003;
    if (wram::tile(end.exit) != tile::Empty) return false;
    for (uint32_t i = addr::ObjectList; wram::u16(i) != kListEnd; i += 2) {
        const uint16_t cell = Object(wram::u16(i)).u16(Object::Cell);
        if (cell == end.exit || cell == end.exit_inside) return false;
    }
    return !(wram::u16(kTunnelsBusy) & kLeftBusy);   // (the original asks for the left one at all four ends)
}

void Tunnel::enter(const End &end, uint16_t traveller) {
    set_exit(end.exit, kShut);
    wram::u16(end.traveller) = traveller;
    wram::u16(kTunnelsBusy) |= end.busy_bit;
}

void open(Door door) { wram::u16(kDoors[int(door)].counter) = 0; }
void reverse_belts() { wram::u16(kDirectionLever.counter) = 0; }
void switch_belt_speed() { wram::u16(kSpeedLever.counter) = 0; }

void change_glow() {
    constexpr uint32_t kCalls = 0x7E5E28, kBright = 0x7E5E2A, kTileAnimations = 0x7E2BF0;
    constexpr uint16_t kCallsBetween = 0x0280;
    constexpr uint32_t kDim = 0xC5DCF4, kLit = 0xC5DD14;
    constexpr int kSpots = 4;
    constexpr uint32_t kEntry = 0x20, kSource = 8, kFrames = 0x10;   // sizes; an animation's frames in its entry
    constexpr uint8_t kStarts = 0x10;
    if (++wram::u16(kCalls) < kCallsBetween) return;
    wram::u16(kCalls) = 0;
    wram::u16(kBright) ^= 1;
    const uint32_t records = wram::u16(kBright) & 1 ? kLit : kDim;
    for (int i = 0; i < kSpots; i++) {
        const uint32_t to = kTileAnimations + i * kEntry, from = records + i * kSource;
        for (uint32_t k = 0; k < 3; k++) wram::u8(to + k) = wram::rom8(from + k);
        wram::u8(to + 3) = wram::rom8(from + 2);
        wram::u8(to + 4) = kStarts;
        for (uint32_t k = 0; k < 5; k++) wram::u8(to + kFrames + k) = wram::rom8(from + 3 + k);
    }
    wram::u16(kTileAnimations + kSpots * kEntry) = 0xFFFF;
    wram::u8(kTileAnimations + kSpots * kEntry + 2) = 0;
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
        for (const DoorPictures &door : kDoors) move_door(door);
        break;
    case Id::FloorFire:
        for (const FireGroup &group : kFireGroups) burn_group(group);
        break;
    case Id::PowerSpots:
        find_power_spots();
        break;
    case Id::Belts:
        wram::u16(kBeltsRun) = 0xFFFF;
        move_belts();
        cycle_colours(4, 2, 0xC1DC7E, kLampRow);
        move_lever(kDirectionLever);
        move_lever(kSpeedLever);
        break;
    case Id::Holes:
        cycle_colours(6, 4, 0xC1DB7E, kGlitterRow);
        break;
    default:
        break;
    }
}

// Arena 2 leaves the last player as the current object, bank and all.
static void leave_last_player() {
    constexpr uint32_t kCurrentObject = 0x6A, kLastPlayer = wram::addr::Player1 + 0x300;
    wram::u16(kCurrentObject) = uint16_t(kLastPlayer);
    wram::u8(kCurrentObject + 2) = uint8_t(kLastPlayer >> 16);
}

void update_frame() {
    update();
    if (current() == Id::Tunnels) leave_last_player();
}

}  // namespace battle_arena

// C0:36E6
extern "C" void BattleArena_Update(void) {
    battle_arena::update_frame();
    dead_scratch_poison(DEAD_BATTLE_ARENA);
    if (battle_arena::current() == battle_arena::Id::Tunnels) {
        dead_scratch_poison(DEAD_CROWD);
        battle_arena::leave_last_player();
    }
    SetM8(0);
    Ret_RTL();
}
