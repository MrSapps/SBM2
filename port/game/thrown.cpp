// Thrown bombs: see thrown.hpp.
#include "thrown.hpp"
#include "sound.hpp"

#include "dead_scratch.h"
#include "rom.hpp"
#include "stage.hpp"
#include "tiles.hpp"

extern "C" {
#include "hook.h"
}

namespace thrown {
namespace {

constexpr uint32_t kYMask = 0x7E5D3C;             // keeps a y position on screen
constexpr uint32_t kFrameRandom = 0x0400;         // this frame's random word
constexpr uint32_t kObjectCells = 0x7E26A0;       // the cell each object of the list stands on
constexpr uint16_t kFirstObjectEntry = 5;         // the players and the first effect are not looked at
constexpr uint32_t kCellLeftBehind = 0x7E5C0E;    // C0:DF87 leaves the belt bomb's cell here
constexpr uint32_t kBeltLoopWord = 0x52;          // a direct page word C0:DF87 copies along
constexpr uint32_t kCurrentStage = 0x1A;

constexpr uint16_t kThrowerOwner = 0x2A;
constexpr uint16_t kLiftedY = 0x10;               // a thrown bomb starts this far above its thrower
constexpr uint16_t kFlying = 0x10;                // its +$52
constexpr uint16_t kSlidingState = 0x9400, kSlidingMode = 0x0200;
constexpr uint16_t kSlidingOwnerCopy = 0xE0, kSlidingCell = 0xA8, kSlidingWord = 0x46;
constexpr uint16_t kDefaultDistance = 3, kScatterDistance = 1, kLastDistance = 5;
constexpr uint16_t kBattleFirst = 2, kStageFirst = 3;   // the nearest cell the search looks at
constexpr uint16_t kStepAcross = 2, kStepDown = 0x80;   // cell offsets of a step right / down
constexpr uint16_t kUpFromStage = 6;              // in stages from this one on a bomb thrown at nothing goes up
constexpr uint16_t kFacingMask = 0x1F, kRandomMask = 0x1E;
constexpr uint16_t kBeltOwnerMask = 0x0F;
constexpr uint32_t kRollingCounter = 0x7E5C12;    // steps through the frame's random table (also the burn counter)
constexpr uint16_t kDebrisRaise = 0x0E;           // debris starts this far above the cell's centre
constexpr uint16_t kDebrisCode = 0x160A;
constexpr uint16_t kDebrisDistance = 3;
constexpr uint16_t kDebrisFacingRight = 0, kDebrisFacingLeft = 4, kDebrisFacingOther = 2;

bool player_on(uint16_t cell) {
    for (uint16_t p = 0x8000; p < 0x8400; p += 0x100)
        if (Object(p).u16(Object::Cell) == cell) return true;
    return false;
}

bool object_on(uint16_t cell) {
    for (uint16_t i = kFirstObjectEntry * 2u;; i = uint16_t(i + 2)) {
        uint16_t c = wram::u16(kObjectCells + i);
        if (c == 0xFFFF) return false;
        if (c == cell) return true;
    }
}

// C0:2DCF (battle) / C1:2015 (stage)  How far the thrower's bomb flies: the number of cells to
// the first player (battle) or object (stage) in its way, looking from the second (battle) or
// third (stage) cell to the fifth; three if none is there or the thrower faces nowhere.
uint16_t landing_distance(Object thrower, bool battle) {
    uint16_t step;
    switch (thrower.u16(Thrown::Facing)) {
    case Right: step = kStepAcross; break;
    case Left:  step = uint16_t(-kStepAcross); break;
    case Down:  step = kStepDown; break;
    case Up:    step = uint16_t(-kStepDown); break;
    default:    return kDefaultDistance;
    }
    uint16_t cell = thrower.u16(Object::Cell);
    for (uint16_t n = battle ? kBattleFirst : kStageFirst; n <= kLastDistance; n++) {
        uint16_t at = uint16_t(cell + n * step);
        if (battle ? player_on(at) : object_on(at)) return n;
    }
    return kDefaultDistance;
}

bool in_battle() { return wram::u16(wram::addr::GameModeFlags) & game_mode::Battle; }

}  // namespace

// What the throw and the scatter share: the bomb starts over the thrower, a little above it.
void Thrown::start_over(Object thrower) {
    u16(Bomb) = thrower.u16(Bomb);
    u16(X) = thrower.u16(X);
    u16(Y) = uint16_t(thrower.u16(Y) - kLiftedY) & wram::u16(kYMask);
    u16(Status) = kFlying;
    stop_x();
    stop_y();
    u8(BombKind) = thrower.u8(BombKind);
}

// The direction (it goes into the state too) and the path, which depends on it and the distance.
void Thrown::aim(uint16_t direction, uint16_t distance) {
    u16(Facing) = direction;
    u16(State) = u16(State) | rom::flight_flags(direction);
    uint32_t path = rom::throw_path(distance, direction);
    for (int i = 0; i < 3; i++) u8(Path + i) = uint8_t(path >> (8 * i));
}

// A thrown bomb: aimed, with the distance kept and the bomb's own sprite.
void Thrown::fly(uint16_t direction, uint16_t distance) {
    aim(direction, distance);
    u16(Distance) = distance;
    u16(Sprite) = rom::bomb_sprite(u8(BombKind));
}

std::optional<Thrown> Thrown::throw_from(Object thrower, uint16_t tag) {
    auto spawned = Object::spawn_from(rom::kThrownRecord, tag);
    if (!spawned) return std::nullopt;
    Thrown t(*spawned);
    t.start_over(thrower);
    t.u16(Owner) = thrower.u16(kThrowerOwner);
    t.u16(Mode) = 0;
    uint16_t direction = thrower.u16(Facing) & kFacingMask;
    if (!direction)
        direction = (!in_battle() && (wram::u16(kCurrentStage) & 0x0F) >= kUpFromStage) ? Up : Down;
    t.fly(direction, landing_distance(thrower, in_battle()));
    t.u16(Timer) = 1;
    sound::play(sound::Effect::BombThrown);
    return t;
}

std::optional<Thrown> Thrown::scatter_from(Object dying, uint16_t tag) {
    auto spawned = Object::spawn_from(rom::kThrownRecord, tag);
    if (!spawned) return std::nullopt;
    Thrown t(*spawned);
    t.start_over(dying);
    t.u16(Owner) = dying.u16(Owner);
    t.fly(rom::scatter_direction(wram::u16(kFrameRandom) & kRandomMask), kScatterDistance);
    return t;
}

std::optional<Thrown> Thrown::slide_from(bombs::Bomb on_belt, uint16_t tag) {
    on_belt.state() = on_belt.state() | bombs::state::Frozen;
    wram::u16(kCellLeftBehind) = on_belt.cell();
    auto spawned = Object::spawn_from(rom::kThrownRecord, tag);
    if (!spawned) return std::nullopt;
    Thrown t(*spawned);
    t.u16(kSlidingWord) = wram::u16(kBeltLoopWord);
    t.u16(kSlidingCell) = on_belt.cell();
    stage::CellCentre c = stage::Map::centre(on_belt.cell());
    t.u16(X) = c.x;
    t.u16(Y) = c.y & wram::u16(kYMask);
    t.u16(Bomb) = on_belt.ptr();
    uint8_t owner = on_belt.owner() & kBeltOwnerMask;
    t.u16(Owner) = owner;
    t.u8(kSlidingOwnerCopy) = owner;
    t.u16(Mode) = kSlidingMode;
    t.u16(State) = kSlidingState;
    t.stop_x();
    t.stop_y();
    uint8_t set = on_belt.state() & bombs::state::AnimSet;
    t.u8(BombKind) = set;
    t.u16(Sprite) = rom::bomb_sprite(set);
    t.u16(Timer) = 0;
    stage::Map::restore(on_belt.cell(), on_belt.gfx());
    return t;
}

std::optional<Thrown> Thrown::debris_of(uint16_t cell, uint16_t gfx, uint16_t tag) {
    auto spawned = Object::spawn_from(rom::kDebrisRecord, tag);
    if (!spawned) return std::nullopt;
    Thrown t(*spawned);
    stage::CellCentre c = stage::Map::centre(cell);
    t.u16(X) = c.x;
    t.u16(Y) = uint16_t(c.y - kDebrisRaise);
    t.u16(DebrisCode) = kDebrisCode;
    t.stop_x();
    t.stop_y();
    uint16_t roll = (wram::u16(kRollingCounter) + 2) & kRandomMask;
    wram::u16(kRollingCounter) = roll;
    uint16_t direction = rom::scatter_direction(wram::u16(kFrameRandom + roll) & kRandomMask);
    t.aim(direction, kDebrisDistance);
    t.u16(Sprite) = (direction & Right) ? kDebrisFacingRight : (direction & Left) ? kDebrisFacingLeft : kDebrisFacingOther;
    stage::Map::restore(cell, gfx);
    return t;
}

}  // namespace thrown

// ---------------------------------------------------------------------------------------------
// The hook adapter (game.c). The callers (the enemy and hazard routines) restore [$6A] and jump
// on; they ignore registers and flags.

extern "C" void Thrown_Scatter(void) {
    thrown::Thrown::scatter_from(Object(wram::u16(0x6A)), wram::u16(0x1C));
    dead_scratch_poison(DEAD_THROWN);
    SetM8(0);
    Ret_RTL();
}

// C0:EE71: the callers (the bomb and enemy routines) keep their own [$6A] and ignore registers.
extern "C" void Thrown_Debris(void) {
    thrown::Thrown::debris_of(wram::u16(0x7E5C0E), wram::u16(0x7E5C10), wram::u16(0x1C));
    dead_scratch_poison(DEAD_THROWN);
    SetM8(0);
    Ret_RTL();
}
