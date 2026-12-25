#include "objects.hpp"

#include "dead_scratch.h"
#include "wram.hpp"
#include "stage.hpp"
#include "tiles.hpp"

extern "C" {
#include "hook.h"

// The tables in the ROM that only this file reads.
namespace rom {
// An object's animation number: the table of frame pointers it plays from, and the table of
// offsets into it per animation set.
inline uint32_t animation_frames(uint16_t anim) { return wram::rom24(0xC201A5u + anim * 4u); }
inline uint32_t animation_sets(uint16_t anim) { return wram::rom24(0xC201CDu + anim * 4u); }
}  // namespace rom
}

namespace {
constexpr uint16_t kFirstSpawnSlot = 0x8500;
constexpr int kSpawnSlots = 0x1B;
constexpr uint32_t kDefaultAi = 0xC22A00;   // the per-frame code of a fresh object
}  // namespace

std::optional<Object> Object::allocate() {
    for (int i = 0; i < kSpawnSlots; i++) {
        Object o(uint16_t(kFirstSpawnSlot + i * 0x100));
        if (!(o.u16(State) & 0x8000)) {
            return o;
        }
    }
    return std::nullopt;
}

namespace {
constexpr uint16_t kFirstEffectSlot = 0x8400;
constexpr int kEffectSlots = 28;
constexpr uint16_t kCellLow = 0xA8, kPosLow = 0xAA;   // bytes of the cell and position a new slot clears
constexpr uint16_t kFramesPointer = 0x76;               // the 24-bit pointer to the animation's frame table
constexpr uint16_t kAnimSetOffset = 0x6A, kAnimDirection = 0x6E, kFrame = 0x0C, kFrameCode = 0x70;
constexpr uint16_t kTag = 0x0A, kPalette = 0x06, kOwnPalette = 0x2A, kPictureFlags = 0x0E, kShownDirection = 0x6C;
constexpr uint16_t kDirectionBits = 0x0F00;
constexpr uint16_t kNextSetStep = 0x20;               // the table entry of the direction variant
}  // namespace

std::optional<Object> Object::spawn_slot() {
    for (int i = 0; i < kEffectSlots; i++) {
        Object o(uint16_t(kFirstEffectSlot + i * 0x100));
        if (!(o.u16(State) & 0x8000)) {
            o.u8(kCellLow) = 0;
            o.u8(kPosLow) = 0;
            return o;
        }
    }
    return std::nullopt;
}

std::optional<Object> Object::spawn_from(uint32_t record, uint16_t tag) {
    auto o = spawn_slot();
    if (o) o->start_from(record, tag);
    return o;
}

void Object::start_from(uint32_t record, uint16_t tag) const {
    auto word = [record](int i) { return wram::rom16(record + 2 * i); };
    u16(kTag) = tag;
    u16(State) = word(0);
    u16(Flags) = word(1);
    u16(X) = word(2);
    u16(Y) = word(3);
    u16(Kind) = word(4);
    u16(kPalette) = u16(kOwnPalette) = word(5);
    u16(Anim) = word(6);
    for (uint16_t field : {kFrame, kPictureFlags, uint16_t(Status), kShownDirection, kAnimDirection}) u16(field) = 0;
    start_animation();
}

void Object::start_animation() const {
    uint16_t anim = u16(Anim);
    uint32_t frames = rom::animation_frames(anim);
    uint32_t sets = rom::animation_sets(anim);
    for (int i = 0; i < 3; i++) u8(kFramesPointer + i) = uint8_t(frames >> (8 * i));
    uint16_t at = u16(kAnimSetOffset);
    uint16_t step = wram::rom16(sets + at);
    if (u16(kAnimDirection) & kDirectionBits) step = wram::rom16(sets + uint16_t(at + kNextSetStep));
    uint32_t code = (frames & 0xFF0000u) | uint16_t(uint16_t(frames) + step);
    u8(kFrameCode) = wram::rom8(code);
    u8(kFrameCode + 1) = wram::rom8(code + 1);
    u8(kFrameCode + 2) = uint8_t(sets >> 16);
    u16(kFrame) = 0;
    // The original works the frame out in the word where the enemies keep the cell they looked at last,
    // and an enemy that picks a new direction reads it from there (C1:64D6).
    wram::u16(wram::addr::LastCellTested) = step;
}

void Object::clear() const {
    for (uint16_t o = 0; o < 0x100; o += 2) u16(o) = 0;
}

void Object::init_fields() const {
    for (uint16_t o : {0x50, 0x0C, 0x0E, 0x52, 0x14, 0x16, 0x1E, 0x08, 0x6A, 0x68, 0x88, 0x2A, 0x06, 0xC0})
        u16(uint16_t(o)) = 0;
    use_default_ai();
    for (uint16_t o = 0xC0; o < 0xD0; o += 2) u16(o) = 0;
}

void Object::use_default_ai() const { set_ai(kDefaultAi); }

void Object::set_ai(uint32_t code) const {
    u8(AiRoutine) = uint8_t(code);
    u8(AiRoutine + 1) = uint8_t(code >> 8);
    u8(AiRoutine + 2) = uint8_t(code >> 16);
}

void Object::stop_x() const {
    for (uint16_t f : {uint16_t(XSpeed), uint16_t(XSpeedFrac), uint16_t(0x24), uint16_t(0x26)}) u16(f) = 0;
}

void Object::stop_y() const {
    for (uint16_t f : {uint16_t(YSpeed), uint16_t(YSpeedFrac), uint16_t(0x2C), uint16_t(0x2E)}) u16(f) = 0;
}

namespace {
constexpr uint16_t kXAccel = 0x24, kYAccel = 0x2C;      // whole word, then the fraction
constexpr uint16_t kXLimit = 0x34, kYLimit = 0x3C;
constexpr uint16_t kXBrakes = 0x0004, kYBrakes = 0x0008;
constexpr uint16_t kXLimited = 0x0040, kYLimited = 0x0080;
}  // namespace

void Object::accelerate() const {
    auto axis = [this](uint16_t speed, uint16_t accel, uint16_t brakes, uint16_t back) {
        uint32_t change = uint32_t(u16(accel)) << 16 | u16(accel + 2);
        if (!change) return;
        uint32_t now = uint32_t(u16(speed)) << 16 | u16(speed + 2);
        bool turns = false;
        if (!(u16(State) & brakes)) now += change;
        else if (now >= change) now -= change;
        else now = 0, turns = true;
        u16(speed) = uint16_t(now >> 16);
        u16(speed + 2) = uint16_t(now);
        if (turns) u16(State) ^= brakes | back;
    };
    axis(XSpeed, kXAccel, kXBrakes, RunsLeft);
    axis(YSpeed, kYAccel, kYBrakes, RunsUp);
}

void Object::limit_speed() const {
    auto axis = [this](uint16_t speed, uint16_t limit, uint16_t limited, uint16_t brakes) {
        if (!(u16(State) & limited)) return;
        // (With the fraction reached only the same whole speed counts, not a higher one.)
        bool reached = u16(speed + 2) >= u16(limit + 2) ? u16(speed) == u16(limit) : u16(speed) > u16(limit);
        if (reached) u16(State) = uint16_t((u16(State) ^ brakes) & ~limited);
    };
    axis(XSpeed, kXLimit, kXLimited, kXBrakes);
    axis(YSpeed, kYLimit, kYLimited, kYBrakes);
}

void Object::clear_fractions() const {
    u16(XFrac) = 0;
    u16(YFrac) = 0;
}

void Object::stop_at_cell_centre() const {
    stage::CellCentre at = stage::Map::centre(u16(Cell));
    u16(X) = at.x;
    u16(Y) = at.y;
    stop_y();
    stop_x();
    clear_fractions();
}

bool Object::near_cell_centre(uint16_t tolerance) const {
    stage::CellCentre at = stage::Map::centre(u16(Cell));
    auto distance = [](uint16_t a, uint16_t b) {
        uint16_t d = uint16_t(a - b);
        return (d & 0x8000) ? uint16_t(-d) : d;
    };
    return distance(u16(X), at.x) < tolerance && distance(u16(Y), at.y) < tolerance;
}

namespace {
constexpr uint16_t kSoftBlock = 0xC2;         // a soft block as the map holds it
constexpr uint16_t kSoftBlockOpened = 0x40;   // what it reads as once opened
constexpr uint16_t kBossTouchTile = 0x41;     // every cell reads as this while the boss touches
constexpr uint32_t kBossTouch = 0x7E1C78;
}  // namespace

uint16_t Object::update_tile() const {
    uint16_t cell = stage::Map::cell_at(u16(X), u16(Y));
    uint16_t tile = wram::tile(cell);
    if (tile == kSoftBlock && u8(SoftBlockOpened)) tile = kSoftBlockOpened;
    u8(Tile) = uint8_t(tile);
    if (wram::u16(kBossTouch)) u8(Tile) = kBossTouchTile;
    if (cell != u16(Cell)) u16(PreviousCell) = u16(Cell);
    u16(Cell) = cell;
    return cell;
}

// ---------------------------------------------------------------------------------------------
// Hook adapters (game.c); the object is in [$6A].

void leave_tile_update_registers(uint16_t before, uint16_t cell) {
    Cpu *c = g_cpu;
    c->a = cell;
    c->x = cell;
    c->y = Object::Cell;
    SetNZ16(Object::Cell);
    SetFlag(FC, cell >= before);
    SetFlag(FV, false);
    SetM8(0);
}

extern "C" void Object_TileUpdate(void) {
    Object o(wram::u16(0x6A));
    uint16_t before = o.u16(Object::Cell);
    uint16_t cell = o.update_tile();
    dead_scratch_poison(DEAD_OBJECTS);
    leave_tile_update_registers(before, cell);
    Ret_RTL();
}

extern "C" void Object_StartFrom(void) {   // C0:2196: the record's address in [$70]
    Object(wram::u16(0x6A)).start_from(wram::ptr24(0x70), wram::u16(0x1C));
    dead_scratch_poison(DEAD_START_ANIMATION);
    SetM8(0);
    Ret_RTL();
}

extern "C" void Object_StopX(void) {
    Object(wram::u16(0x6A)).stop_x();
    g_cpu->a = 0;
    g_cpu->y = 0x26;
    SetNZ16(0x26);
    Ret_RTL();
}

extern "C" void Object_StopY(void) {
    Object(wram::u16(0x6A)).stop_y();
    g_cpu->a = 0;
    g_cpu->y = 0x2E;
    SetNZ16(0x2E);
    Ret_RTL();
}

void leave_near_centre_registers(const Object &o, uint16_t tolerance) {
    Cpu *c = g_cpu;
    stage::CellCentre at = stage::Map::centre(o.u16(Object::Cell));
    for (uint16_t field : {Object::X, Object::Y}) {
        uint16_t position = o.u16(field), centre = field == Object::X ? at.x : at.y;
        uint16_t d = uint16_t(position - centre);
        SetFlag(FV, ((position ^ centre) & (position ^ d) & 0x8000) != 0);
        if (d & 0x8000) d = uint16_t(-d);
        c->a = d;
        c->y = field;
        SetNZ16(uint16_t(d - tolerance));
        if (d >= tolerance) {
            SetFlag(FC, 0);
            return;
        }
    }
    SetFlag(FC, 1);
}

extern "C" void Object_NearCellCentre(void) {
    // (The answer is the carry: near_cell_centre() with the registers the original left.)
    Object o(wram::u16(0x6A));
    // (The asm callers may read the cell centre the original left in $40-$45.)
    uint16_t cell = o.u16(Object::Cell);
    stage::CellCentre at = stage::Map::centre(cell);
    wram::u16(0x40) = cell;
    wram::u16(0x42) = at.x;
    wram::u16(0x44) = at.y;
    // (C1:9BFB only reads the tolerance in $52: its callers keep their own $52 and $5E across it.)
    leave_near_centre_registers(o, wram::u16(0x52));
    Ret_RTL();
}

// C1:C6D6 / C1:C6CE for the belts and the falls: the position is its cell's centre / it stops there.
extern "C" void Object_SnapToCell(void) {
    Object o(wram::u16(0x6A));
    uint16_t cell = o.u16(Object::Cell);
    stage::CellCentre at = stage::Map::centre(cell);
    wram::u16(0x40) = cell;
    wram::u16(0x42) = at.x;
    wram::u16(0x44) = at.y;
    o.u16(Object::X) = at.x;
    o.u16(Object::Y) = at.y;
    g_cpu->a = at.y;
    g_cpu->y = Object::Y;
    SetNZ16(at.y);
    Ret_RTL();
}

extern "C" void Object_StopOnCell(void) {
    Object o(wram::u16(0x6A));
    o.stop_y();
    o.stop_x();
    Object_SnapToCell();
}
