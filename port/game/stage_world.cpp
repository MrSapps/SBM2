// The worlds' own machinery: see stage_world.hpp.
#include "stage_world.hpp"

#include "bombs.hpp"
#include "magnet.hpp"
#include "objects.hpp"
#include "player.hpp"
#include "sound.hpp"
#include "stage.hpp"
#include "tiles.hpp"
#include "wram.hpp"

// The tables in the ROM that only this file reads.
namespace rom {
// Stages: the frames the player waits before stage x-7 lets it go, by world; the cell of world 4 where the
// second shuttle appears.
inline uint16_t second_shuttle_cell(uint16_t number) { return wram::rom16(0xC1CEC6u + number * 2u); }
}  // namespace rom

namespace stage_world {
namespace {

namespace addr = wram::addr;

constexpr uint16_t kFirstPlayer = 0x8000;
constexpr uint16_t kListEnd = 0xFFFF;

uint16_t world() { return (wram::u16(addr::CurrentStage) & 0xF0) >> 4; }
uint16_t number_in_world() { return wram::u16(addr::CurrentStage) & 0x0F; }

// Whether this is the first frame of the stage: then the world is set up.
bool first_frame() {
    constexpr uint32_t kSetUp = 0x7E5D58;         // bit 0
    if (wram::u16(kSetUp) & 1) return false;
    wram::u16(kSetUp) |= 1;
    return true;
}

// ---------------------------------------------------------------------------------------------
// The colours of the background: a row of the palette goes through a few versions in the ROM.

struct ColourCycle { uint16_t frames, versions; uint32_t colours; uint16_t row; };
constexpr ColourCycle kFurnaceGlow{0x10, 4, 0xC1DD5C, 2}, kBeltLights{0x0C, 2, 0xC1DDDC, 3}, kWaterGlitter{0x10, 2, 0xC1DE1C, 2},
                      kLightsOff{0x10, 4, 0xC1DE5C, 2}, kLightsOn{0x10, 4, 0xC1DEDC, 2};

// C1:42A5, 42FD, 4355, 43AD, 4410
void cycle(const ColourCycle &c) {
    constexpr uint16_t kBossStage = 7;            // (the boss has the colours)
    constexpr uint32_t kFramesLeft = 0x7E5D54, kVersion = 0x7E5D56, kPalette = 0x7E2420;
    constexpr uint32_t kRowSize = 0x20;
    if (number_in_world() == kBossStage) return;
    if (wram::u16(kFramesLeft) > 1) {
        --wram::u16(kFramesLeft);
        return;
    }
    wram::u16(kFramesLeft) = c.frames;
    uint16_t version = uint16_t(wram::u16(kVersion) + 1);
    if (version == c.versions) version = 0;
    wram::u16(kVersion) = version;
    for (uint32_t i = 0; i < kRowSize; i += 2)
        wram::u16(kPalette + c.row * kRowSize + i) = wram::rom16(c.colours + uint16_t(version * kRowSize) + i);
}

// ---------------------------------------------------------------------------------------------
// Switches of worlds 2 and 4: a cell whose picture shows that it has gone down. Each works once.

constexpr uint32_t kSwitchesDone = 0x7E5E30;
struct FloorSwitch { uint32_t record; uint16_t pressed_picture, done; };
constexpr FloorSwitch kFurnaceButton{addr::W2ButtonList, 0x1CC8, 0x0001}, kShuttleSwitch{0x7E5AC4, 0x0B26, 0x0002};

bool goes_down(const FloorSwitch &s) {
    constexpr uint32_t kGfx = 4;                  // of the record: its graphics index
    if (wram::u16(s.record) & 0x8000) return false;   // (none in this stage)
    if (wram::u16(kSwitchesDone) & s.done) return false;
    if (wram::tile_gfx(wram::u16(s.record + kGfx)) != s.pressed_picture) return false;
    wram::u16(kSwitchesDone) |= s.done;
    sound::play(sound::Effect::SwitchPressed);
    return true;
}

// ---------------------------------------------------------------------------------------------
// World 1

constexpr uint32_t kSpecialCells = 0x7E2FF0;      // {cell, graphics index}: power spots, or the furnace

void update_world1() {
    constexpr uint16_t kPowerSpot = 0x14;
    if (first_frame()) {
        stage::Map::find(stage::Layer::Floor, kPowerSpot, kSpecialCells);
        Magnet::find_all();
    }
    for (int i = 0; i < Magnet::kSlots; i++)
        if (const auto magnet = Magnet::slot(i)) magnet->update();
}

// ---------------------------------------------------------------------------------------------
// World 2: a bomb in the furnace sets the machine going; from then on the fuses are lit again and again.

constexpr uint16_t kMachineRuns = 0x0001;
constexpr uint32_t kFramesToFuses = 0x7E5D5E;

// C1:49D2
bool in_furnace(uint16_t cell) {
    for (uint32_t at = kSpecialCells; !(wram::u16(at) & 0x8000); at += 4)
        if (wram::u16(at) == cell) return true;
    return false;
}

// C1:499B
void start_machine() {
    constexpr uint16_t kGoesOff = 0x4000, kFirstWait = 0x40;   // of a bomb's state
    constexpr uint32_t kListTag = 0x1C;           // (objects made later in the frame take it along)
    if (wram::u16(addr::World2MachineState) & kMachineRuns) return;
    uint16_t i = 0;
    for (; wram::u16(addr::BombList + i) != kListEnd; i += 2) {
        const bombs::Bomb bomb(wram::u16(addr::BombList + i));
        if (!(bomb.state() & kGoesOff) || !in_furnace(bomb.cell())) continue;
        wram::u16(kFramesToFuses) = kFirstWait;
        wram::u16(addr::World2MachineState) |= kMachineRuns;
        break;
    }
    wram::u16(kListTag) = i;
}

// C1:4922
void light_fuses() {
    constexpr uint16_t kFramesBetween = 0x0280;
    constexpr uint32_t kTileAnimations = 0x7E2BF0, kAnimationSize = 0x20;
    constexpr int kFuseAnimations = 3;
    constexpr uint8_t kWaits = 0x02;              // of an animation's flags
    if (!(wram::u16(addr::World2MachineState) & kMachineRuns)) return;
    if (wram::u16(kFramesToFuses) > 1) {
        --wram::u16(kFramesToFuses);
        return;
    }
    wram::u16(kFramesToFuses) = kFramesBetween;
    for (int i = 0; i < kFuseAnimations; i++) wram::u8(kTileAnimations + i * kAnimationSize) &= uint8_t(~kWaits);
    for (uint32_t at = addr::FuseCells; !(wram::u16(at) & 0x8000); at += 4) {
        const uint16_t cell = wram::u16(at), gfx = wram::u16(at + 2);
        wram::tile(cell) = tile::Flame;
        wram::cell_item(cell) = cell_item::Fire;
        wram::tile_gfx(gfx) = wram::tile_gfx_saved(gfx);
    }
    sound::play(sound::Effect::FuseLit);
}

void update_world2() {
    constexpr uint16_t kFurnace = 0xE7, kHiddenPicture = 0x1C0E, kPushBlock = tile::Solid | tile::Occupied | tile_type::PushBlock;
    if (first_frame()) {
        stage::Map::find(stage::Layer::Floor, kFurnace, kSpecialCells);
        stage::Map::find(stage::Layer::Floor, cell_item::Special, addr::FuseCells);
        wram::u16(addr::World2MachineState) = 0;
    }
    cycle(kFurnaceGlow);
    player::Player(kFirstPlayer).fly_off_spring();
    start_machine();
    light_fuses();
    if (goes_down(kFurnaceButton)) {              // C1:4897  the hidden block comes up
        wram::tile(wram::u16(addr::W2HiddenBlockList + 2)) = kPushBlock;
        wram::tile_gfx(wram::u16(addr::W2HiddenBlockList + 4)) = kHiddenPicture;
    }
}

// ---------------------------------------------------------------------------------------------
// World 3

void update_world3() {
    constexpr uint32_t kConveyors = 0x7E5D60;     // bit 15: bombs ride the belts
    const player::Player player(kFirstPlayer);
    wram::u16(kConveyors) = 0xFFFF;
    cycle(kBeltLights);
    player.fly_off_spring();
    player.mind_the_belts();
}

// ---------------------------------------------------------------------------------------------
// World 4

// C1:4AD7  A second shuttle, made after the first.
void add_shuttle() {
    constexpr uint16_t kShuttle = 0xDC, kFirstOther = 5 * 2;
    constexpr uint16_t kState = 0x9002, kFlags = 0x0C00;
    const auto shuttle = Object::allocate();
    if (!shuttle) return;
    shuttle->clear();
    for (uint32_t i = addr::ObjectList + kFirstOther; wram::u16(i) != kListEnd; i += 2) {
        const Object first(wram::u16(i));
        if (first.u16(Object::Kind) != kShuttle) continue;
        shuttle->u8(Object::AiRoutine + 2) = first.u8(Object::AiRoutine + 2);
        for (uint16_t f : {uint16_t(Object::AiRoutine), uint16_t(0x88), uint16_t(0x2A), uint16_t(0x06), uint16_t(0x46), uint16_t(0x48)})
            shuttle->u16(f) = first.u16(f);
        shuttle->u16(Object::State) = kState;
        shuttle->u16(Object::Flags) = kFlags;
        const stage::CellCentre at = stage::Map::centre(rom::second_shuttle_cell(number_in_world()));
        shuttle->u16(Object::X) = at.x;
        shuttle->u16(Object::Y) = at.y;
        shuttle->u16(Object::Kind) = kShuttle;
        return;
    }
}

void update_world4() {
    cycle(kWaterGlitter);
    if (goes_down(kShuttleSwitch)) add_shuttle();
}

// ---------------------------------------------------------------------------------------------
// World 5: lists of cells that wait for the player.

class WaitingCell {
public:
    explicit WaitingCell(uint32_t base) : base_(base) {}
    wram::Ref<uint16_t> state() const { return wram::u16(base_); }
    wram::Ref<uint16_t> cell() const { return wram::u16(base_ + 2); }
    wram::Ref<uint16_t> gfx() const { return wram::u16(base_ + 4); }
    bool is_end() const { return state() == kListEnd; }
    WaitingCell next() const { return WaitingCell(base_ + kSize); }

    // C1:4BED, 4D5E  Every cell of the map with `code`.
    static void list(uint16_t code, uint32_t to) {
        stage::Map::find(stage::Layer::Tile, code, addr::Scratch6000);
        WaitingCell entry(to);
        for (uint32_t found = addr::Scratch6000; !(wram::u16(found) & 0x8000); found += 4) {
            entry.state() = 0;
            entry.cell() = wram::u16(found);
            entry.gfx() = wram::u16(found + 2);
            entry = entry.next();
        }
        entry.state() = kListEnd;
    }

private:
    static constexpr uint32_t kSize = 8;
    uint32_t base_;
};

constexpr uint16_t kDone = 0x0001, kPlayerNear = 0x8000;   // state of both
constexpr uint16_t kCracked = 0x4000;             // of crumbling floor
constexpr uint16_t kTrapCell = 0x63, kCrumblingCell = 0x25;
constexpr int kMostTraps = 16;

WaitingCell first_trap() { return WaitingCell(addr::TrapList); }
WaitingCell first_crumbling() { return WaitingCell(addr::CrumbleList); }

void show(uint16_t gfx, uint16_t picture) {
    wram::tile_gfx(gfx) = picture;
    wram::tile_gfx_saved(gfx) = picture;
}
void put(uint16_t cell, uint16_t code) {
    wram::tile(cell) = code;
    wram::cell_item(cell) = code;
}

// C1:4CAB  Which traps are next to the player.
void look_for_player() {
    for (WaitingCell t = first_trap(); !t.is_end(); t = t.next()) t.state() &= uint16_t(~kPlayerNear);
    const Object player(kFirstPlayer);
    player.update_tile();
    const uint16_t at = player.u16(Object::Cell);
    WaitingCell t = first_trap();
    for (int n = 0; n < kMostTraps && !t.is_end(); n++, t = t.next()) {
        if (t.state() & kDone) continue;
        const uint16_t cell = t.cell();
        if (wram::tile(cell) != kTrapCell) {
            t.state() |= kDone;
            continue;
        }
        for (uint16_t step : {uint16_t(2), uint16_t(-2), uint16_t(-0x80), uint16_t(0x80)})
            if (cell == uint16_t(at + step)) t.state() |= kPlayerNear;
    }
}

// C1:4C4A  A trap looks like plain floor, and blinks when the player is next to it.
void update_traps() {
    constexpr uint16_t kHidden = 0x1808, kBlinkA = 0x1B8E, kBlinkB = 0x1BA0, kBlinkFrames = 0x02;
    look_for_player();
    for (WaitingCell t = first_trap(); !t.is_end(); t = t.next()) {
        if (t.state() & kDone) continue;
        const bool second = wram::u16(addr::NmiFrames) & kBlinkFrames;
        wram::tile_gfx(t.gfx()) = !(t.state() & kPlayerNear) ? kHidden : second ? kBlinkB : kBlinkA;
    }
}

// C1:4B43  Floor the player has stepped off cracks, and the second time it is a hole.
void update_crumbling_floor() {
    constexpr uint16_t kCrackedPicture = 0x1828, kHolePicture = 0x1826;
    const uint16_t player_cell = wram::u16(addr::Player1_Cell);
    for (WaitingCell c = first_crumbling(); !c.is_end(); c = c.next()) {
        if ((c.state() & kDone) || !(c.state() & kPlayerNear) || c.cell() == player_cell) continue;
        if ((wram::tile(c.cell()) & tile::TypeMask) != kCrumblingCell) continue;
        c.state() &= uint16_t(~kPlayerNear);
        if (!(c.state() & kCracked)) {
            c.state() |= kCracked;
            show(c.gfx(), kCrackedPicture);
            put(c.cell(), wram::tile(c.cell()) | tile::Occupied);
        } else {
            c.state() |= kDone;
            show(c.gfx(), kHolePicture);
            put(c.cell(), tile::Hole);
        }
    }
}

void update_world5() {
    if (first_frame()) {
        WaitingCell::list(kTrapCell, addr::TrapList);
        WaitingCell::list(kCrumblingCell, addr::CrumbleList);
    }
    cycle(wram::u16(addr::SwitchState) & 1 ? kLightsOff : kLightsOn);   // (no switch at all: $FFFF)
    update_traps();
    update_crumbling_floor();
}

}  // namespace

void step_on_crumbling_floor(uint16_t cell) {
    // (The original looks for the end in the cells, not in the states.)
    for (WaitingCell c = first_crumbling(); c.cell() != kListEnd; c = c.next())
        if (c.cell() == cell) {
            c.state() |= kPlayerNear;
            return;
        }
}

void trap_has_sprung(uint16_t cell) {
    WaitingCell t = first_trap();
    for (int n = 0; n < kMostTraps; n++, t = t.next())
        if (t.cell() == cell) {
            t.state() |= kDone;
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
