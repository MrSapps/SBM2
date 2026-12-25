// A bomb on the move (thrown.hpp): the per-frame code of the objects that stand for a bomb that flies,
// rolls after a kick or rides a belt, and of what flies off a blown up or knocked over thing.
#include "blocks.hpp"
#include "bombs.hpp"
#include "enemies.hpp"
#include "player.hpp"
#include "rom.hpp"
#include "sound.hpp"
#include "stage.hpp"
#include "thrown.hpp"
#include "tiles.hpp"

#include "dead_scratch.h"

// The tables in the ROM that only this file reads.
namespace rom {
// ... of a bomb that bounces off a player or jumps again, and of an item that flies off.
inline uint32_t bounce_path(uint16_t distance, uint16_t direction) {
    return wram::rom24(wram::rom24(0xC5C9B0u + uint16_t(distance * 4u)) + uint16_t(direction * 2u));
}
inline uint32_t item_path(uint16_t distance, uint16_t direction) {
    return wram::rom24(wram::rom24(0xC5C0B6u + distance * 4u) + direction * 2u);
}
// A random distance for them (by a random even number), and the ways back: of a rolling bomb, off a
// player, off a wall that sends things back.
inline uint16_t flight_distance(uint16_t random) { return wram::rom16(0xC5EE0Fu + random); }
inline uint16_t turned_back(uint16_t direction) { return wram::rom16(0xC5ECBFu + uint16_t(direction * 2u)); }
inline uint16_t opposite(uint16_t direction) { return wram::rom16(0xC5FAB5u + direction); }
inline uint16_t sent_back(uint16_t direction) { return wram::rom16(0xC5EAF7u + direction); }
// The animation of a bomb (by its kind) or an item that falls into a pit.
inline uint16_t falling_bomb(uint8_t kind) { return wram::rom16(0xC5FC4Bu + uint8_t(kind << 1)); }
inline uint16_t falling_item() { return wram::rom16(0xC5FC69u); }
}  // namespace rom

namespace thrown {
namespace {

namespace addr = wram::addr;

constexpr uint32_t kYMask = 0x7E5D3C;             // keeps a y position on screen
constexpr uint32_t kFrameRandom = 0x0400;         // this frame's random words
constexpr uint32_t kThirdRandom = kFrameRandom + 4, kFifthRandom = kFrameRandom + 8;
constexpr uint16_t kRandomMask = 0x1E;
constexpr uint32_t kListTag = 0x1C;               // the update loop's list position
constexpr uint32_t kBeltLoopWord = 0x52;          // (a bomb a belt takes along copies this word: slide_from)
constexpr uint16_t kListEnd = 0xFFFF;
constexpr uint16_t kFirstNonPlayer = 0x8400;
constexpr uint16_t kPlayers = 4;

// Mode.
constexpr uint16_t kOnBelt = 0x0200;              // it rides a belt
constexpr uint16_t kParked = 0x0400;              // a rolling bomb that does nothing for now
constexpr uint16_t kTurnedRound = 0x1000;         // it has come off a wall that sends things back
constexpr uint16_t kFalls = 0x2000;               // it fell into a pit
// Status.
constexpr uint16_t kFlying = 0x0010, kRolling = 0x0020;
constexpr uint16_t kOutOfReach = 0x0800;          // (a player's:) dead
// Flags.
constexpr uint16_t kAbsent = 0x8000, kInvisible = 0x0040;
// BombKind.
constexpr uint8_t kPowerBomb = 0x02;              // knocks over whom it rolls into
constexpr uint8_t kJellyBomb = 0x08;              // bounces off what is in its way
constexpr uint16_t kKindMask = 0x1F;

constexpr uint16_t kGfxCell = 0xAA;
constexpr uint16_t kCellStep = 0x46;              // what a roll adds to the cell
constexpr uint16_t kArrowState = 0xC0;            // bit 0: turned by the arrow it is on; bit 15: arrows do nothing
constexpr uint16_t kTurnedByArrow = 0x0001, kIgnoresArrows = 0x8000;
constexpr uint16_t kPadHeld = 0x6E, kControl = 0x0E;
constexpr uint16_t kAnimationOver = 0x0FFF;
constexpr uint16_t kClassMask = 0x0F00, kIntangible = 0x0400;   // Kind: things a bomb rolls through
constexpr uint16_t kDebris = 0x0200;              // Kind of an item that flies
constexpr uint16_t kFlightState = 0x000F, kSigns = 0x0003;      // State bits a flight sets

// Tiles.
constexpr uint16_t kBeltRight = 0x17, kBeltLeft = 0x18, kBeltUp = 0x19, kBeltDown = 0x1A, kBeltsEnd = 0x1B;
constexpr uint16_t kNoLanding = 0x11, kPitEdgeA = 0x12, kPitEdgeB = 0x13;
constexpr uint16_t kSoftBlockPicture = 0x1C02, kGoneX = 0x1FF, kGoneY = 0xF0;
constexpr uint16_t kWalkableOccupied = 0x50, kBouncer = 0xC0;
constexpr uint16_t kSendsBack = 0xCA, kPit = 0xC8;
constexpr uint16_t kArrowUp = 0x3C, kArrowDown = 0x3D, kArrowRight = 0x3E, kArrowLeft = 0x3F;
constexpr uint16_t kPictureMask = 0x03FF;         // TileGfxMap: 0 = no floor there

constexpr uint16_t kRollTolerance = 4, kArrowTolerance = 6, kBeltTolerance = 2;
constexpr uint16_t kRollSpeed = 2;
constexpr uint16_t kHopLift = 0x0E;               // how far above the floor a hop starts
constexpr uint16_t kItemLift = 0x10;
constexpr uint16_t kReach = 8, kCellSize = 0x10;
constexpr uint16_t kXyMask = 0x01FF;

// The position the object had before this frame's move (C1:0143): what it goes back to.
constexpr uint32_t kSavedXFrac = 0x7E5C2A, kSavedX = 0x7E5C2C, kSavedYFrac = 0x7E5C2E, kSavedY = 0x7E5C30;

// A belt's pull (the player's fields of the same name, player::off::Wanted).
constexpr uint16_t kPullX = 0x20, kPullXFrac = 0x22, kPullY = 0x30, kPullYFrac = 0x32, kPulledTo = 0x28;
constexpr uint16_t kBeltFast = 0x0001, kBeltReversed = 0x0002;  // ConveyorMode
constexpr uint16_t kSlowPullFrac = 0x8FFF, kFastPull = 2, kFastPullFrac = 0x4FFF;

// Where C1:0000 looks for the kind of a bomb that hops over another: a pointer nothing sets up for it,
// so what it finds there is whatever bomb or player the last user of the pointer looked at.
constexpr uint32_t kStrayPointer = 0x82;

// Enemies a landing bomb hits (C1:1F95).
constexpr uint16_t kFirstEnemyEntry = 5 * 2;
constexpr uint16_t kUntouched = 0x0800;           // State
constexpr uint16_t kPulledBombKind = 0xE9, kGadgetBit = 0x0040;
constexpr uint16_t kBounceOnly = 0x1000;          // +$C0: a bomb comes off it, and that is all
constexpr uint16_t kFirstHardType = 0x1A, kBlasterFirst = 0x24, kBlasterEnd = 0x29;

bool in_battle() { return wram::u16(addr::GameModeFlags) & game_mode::Battle; }

uint16_t step_along(uint16_t direction) {         // (anything but the first three counts as up)
    switch (direction) {
    case Right: return 2;
    case Left:  return uint16_t(-2);
    case Down:  return 0x80;
    default:    return uint16_t(-0x80);
    }
}

uint16_t cell_ahead(uint16_t cell, uint16_t to) { // (two directions at once: nowhere)
    switch (to) {
    case heading::Right: return uint16_t(cell + 2);
    case heading::Left:  return uint16_t(cell - 2);
    case heading::Down:  return uint16_t(cell + 0x80);
    case heading::Up:    return uint16_t(cell - 0x80);
    default:             return cell;
    }
}

uint16_t distance(uint16_t a, uint16_t b) {
    uint16_t d = uint16_t(a - b);
    return d & 0x8000 ? uint16_t(-d) : d;
}

// The nearest multiple of 16 on the first screen.
uint16_t to_grid(uint16_t v) { return uint16_t((v & 0xF0) + ((v & 0x0F) >= 8 ? 0x10 : 0)); }

// `visit` each listed object until it says true; whether one did.
template <class Visit>
bool any_listed(uint16_t first, Visit visit) {
    for (uint16_t i = first;; i = uint16_t(i + 2)) {
        uint16_t p = wram::u16(addr::ObjectList + i);
        if (p == kListEnd) return false;
        if (visit(Object(p), i)) return true;
    }
}

}  // namespace

// ---------------------------------------------------------------------------------------------
// The flight path

void Thrown::set_path(uint32_t path) const {
    for (int i = 0; i < 3; i++) u8(Path + i) = uint8_t(path >> (8 * i));
}

// One frame of it: {state bits, x speed, y speed}. False: the path is over.
bool Thrown::follow_path() const {
    constexpr uint16_t kPathEnd = 0xFFFF, kPathEntry = 6;
    uint32_t path = wram::ptr24(base() + Path);
    uint16_t bits = wram::rom16(path);
    if (bits == kPathEnd) return false;
    u16(State) = uint16_t((u16(State) & ~kFlightState) | bits);
    u16(XSpeed) = wram::rom16(path + 2);
    u16(YSpeed) = wram::rom16(path + 4);
    u16(Path) += kPathEntry;
    return true;
}

// ---------------------------------------------------------------------------------------------
// The end of a bomb's way

// C1:3E86  It falls; when it is out of sight the bomb is gone and its owner may place another.
void Thrown::fall() const {
    if (u16(Object::Timer) != kAnimationOver) return;     // (not Thrown::Timer)
    enemy::Enemy(ptr()).vanish_off_screen();
    if (u16(Kind) == kDebris) return;
    bombs::Bomb bomb(u16(Bomb));
    player::Player::numbered(bomb.owner()).bomb_went_off();
    bomb.state() = 0;
}

// The item it runs over is gone.
void Thrown::clear_item() const {
    const uint16_t cell = u16(Cell), gfx = u16(kGfxCell);
    if (wram::tile_gfx(gfx) == item_picture::Skull) debris_of(cell, gfx, wram::u16(kListTag));   // (it is not that easy to get rid of)
    else stage::Map::restore(cell, gfx);
}

// C0:8A09, C0:87FC, C1:328C  In a flame, over an item (which that is the end of), and its fuse:
// whether it has to go off now.
bool Thrown::goes_off() const {
    bombs::Bomb bomb(u16(Bomb));
    uint16_t cell = u16(Cell), type = wram::tile(cell) & tile::TypeMask;
    if (type == tile::Flame) {
        bomb.fuse() = 1;
        return true;
    }
    if (type == tile_type::Item) clear_item();
    return !bomb.held() && bomb.fuse() == 1;
}

// The fuse of a bomb on the move burns every other frame; a remote bomb's once it has been set off.
void Thrown::burn_fuse() const {
    constexpr uint8_t kSetOff = 4;                // a remote bomb with less has been set off
    if (!(wram::u16(addr::NmiFrames) & 1) || (wram::u16(addr::GameModeFlags) & game_mode::BombsWait)) return;
    bombs::Bomb bomb(u16(Bomb));
    uint8_t left = bomb.fuse();
    if ((bomb.state() & bombs::state::Held) && left >= kSetOff) return;   // (TicksAlways makes no difference here)
    if (left != 1) bomb.fuse() = uint8_t(left - 1);
}

// ---------------------------------------------------------------------------------------------
// On a belt

// C0:86B4-87A8  Somebody closer than a cell away on the side it is heading for (it does not mind who).
bool Thrown::somebody_ahead(uint16_t to) const {
    bool along_x = to == heading::Right || to == heading::Left;
    bool forth = to == heading::Right || to == heading::Down;
    uint16_t along = along_x ? X : Y, across = along_x ? Y : X;
    return any_listed(0, [&](Object o, uint16_t) {
        if (o.u16(Flags) & kAbsent) return false;
        if (distance(o.u16(across), u16(across)) >= kReach) return false;
        uint16_t gap = forth ? uint16_t(o.u16(along) - u16(along)) : uint16_t(u16(along) - o.u16(along));
        return gap != 0 && gap < kCellSize;
    });
}

// C0:865F, 88C2  In a battle the belts move everything alike; this one stops before what is in its way.
void Thrown::mind_the_way() const {
    uint16_t to = heading();
    if (to && !somebody_ahead(to)) {
        uint16_t off_grid = (u16(X) | u16(Y)) & 0x0F;
        if (off_grid >= 4 && off_grid < 12) return;          // between two cells
        uint16_t next = cell_ahead(u16(Cell), to);
        uint16_t tile = wram::tile(next) & 0xFF;
        if (!(tile & tile::Occupied) || tile == tile::Item || !wram::cell_item(next)) return;
        wram::u16(kSavedX) = to_grid(u16(X));
        wram::u16(kSavedXFrac) = 0;
        wram::u16(kSavedY) = to_grid(u16(Y));
        wram::u16(kSavedYFrac) = 0;
    }
    u16(XFrac) = wram::u16(kSavedXFrac);
    u16(X) = wram::u16(kSavedX);
    u16(YFrac) = wram::u16(kSavedYFrac);
    u16(Y) = wram::u16(kSavedY);
}

// C1:3114, 3177, 31DA, 323F  The belt goes on, or the next cell is free, or it is not at the end of this
// one yet; else it is put there.
bool Thrown::stopped_at_belts_end(uint16_t to) const {
    uint16_t cell = u16(Cell);
    uint16_t tile = wram::tile(cell_ahead(cell, to)) & 0xFF;
    if (tile & tile::Occupied ? tile == tile::Item : tile >= kBeltRight && tile < kBeltsEnd) return false;
    stage::CellCentre centre = stage::Map::centre(cell);
    bool along_x = to == heading::Right || to == heading::Left;
    uint16_t along = along_x ? X : Y, middle = along_x ? centre.x : centre.y;
    if (distance(u16(along), middle) >= kBeltTolerance) return false;
    u16(along) = middle;
    return true;
}

// C1:30B2  In a stage: the belt it lies on pulls it along the belt's middle.
void Thrown::be_pulled() const {
    uint16_t to, reversed;
    switch (u8(Tile)) {
    case kBeltRight: to = heading::Right, reversed = heading::Left; break;
    case kBeltLeft:  to = heading::Left, reversed = heading::Right; break;
    case kBeltUp:    to = heading::Up, reversed = heading::Down; break;
    case kBeltDown:  to = heading::Down, reversed = heading::Up; break;
    default: return;
    }
    bool along_x = to == heading::Right || to == heading::Left;
    stage::CellCentre centre = stage::Map::centre(u16(Cell));
    if (along_x) u16(Y) = centre.y;
    else u16(X) = centre.x;
    for (uint16_t f : {kPullX, kPullXFrac, kPullY, kPullYFrac, kPulledTo}) u16(f) = 0;
    if (somebody_ahead(to) || stopped_at_belts_end(to)) return;
    uint16_t belts = wram::u16(addr::ConveyorMode);
    bool fast = belts & kBeltFast;
    u16(along_x ? kPullX : kPullY) = fast ? kFastPull : 0;
    u16(along_x ? kPullXFrac : kPullYFrac) = fast ? kFastPullFrac : kSlowPullFrac;
    u16(kPulledTo) = belts & kBeltReversed ? reversed : to;
}

bool Thrown::rides_belt() const { return u16(Mode) & kOnBelt; }

void Thrown::roll_off_belt(uint16_t cell, uint16_t direction) const {
    constexpr uint16_t kStateKept = 0xFF00, kRollingState = 0x0400;
    u16(Mode) = 0;
    u16(kCellStep) = step_along(direction);
    u16(Status) = kRolling;
    const stage::CellCentre centre = stage::Map::centre(cell);
    u16(X) = centre.x;
    u16(Y) = centre.y & wram::u16(kYMask);
    clear_fractions();
    stop_x();
    stop_y();
    for (uint16_t f : {kPullX, kPullXFrac, kPullY, kPullYFrac, kPulledTo}) u16(f) = 0;
    u16(State) = (u16(State) & kStateKept) | rom::flight_flags(direction) | kRollingState;
    u16(Facing) = direction;
    u16(direction == Right || direction == Left ? XSpeed : YSpeed) = kRollSpeed;
}

void Thrown::ride_belt() const {
    if (in_battle()) {
        if (goes_off()) land();
        else mind_the_way();
    } else {
        be_pulled();
        if (goes_off()) land();
    }
}

// ---------------------------------------------------------------------------------------------
// Rolling after a kick

// C1:050E  Somebody else is heading for `cell`: the bomb no longer counts as being anywhere.
bool Thrown::someone_heads_for(uint16_t cell) const {
    bool taken = any_listed(0, [&](Object o, uint16_t i) {
        return o.ptr() != ptr() && (o.u16(State) & 0x8000) && wram::u16(addr::ObjectTargetCells + i) == cell;
    });
    if (taken)
        any_listed(0, [&](Object o, uint16_t i) {
            if (o.ptr() != ptr()) return false;
            wram::u16(addr::ObjectCells + i) = 0;
            wram::u16(addr::ObjectTargetCells + i) = 0;
            return true;
        });
    return taken;
}

// C0:8537  Whether nobody is in its way. A power bomb knocks over the player it rolls into.
bool Thrown::way_is_clear(uint16_t next) const {
    constexpr uint16_t kNotInTheWay = kOutOfReach | kFlying;
    const uint16_t cell = u16(Cell);
    const bool power = u8(BombKind) & kPowerBomb;
    std::optional<Object> knocked;
    bool blocked = any_listed(0, [&](Object o, uint16_t) {
        if (o.ptr() == ptr() || (o.u16(Flags) & kAbsent)) return false;
        if ((o.u16(Kind) & kClassMask) == kIntangible || (o.u16(Status) & kNotInTheWay)) return false;
        if (power && o.ptr() < kFirstNonPlayer) {
            if (o.u16(Cell) == cell) knocked = o;
            return knocked.has_value();
        }
        return someone_heads_for(next) || o.u16(Cell) == next;
    });
    if (!knocked) return !blocked;
    player::Player who(knocked->ptr());
    if (who.lifts_bomb()) scatter_from(*knocked, wram::u16(kListTag));
    who.knock_down();
    return true;
}

// C0:8613  Back the way it came, from the middle of its cell.
void Thrown::turn_back() const {
    stage::CellCentre centre = stage::Map::centre(u16(Cell));
    u16(X) = centre.x;
    u16(Y) = centre.y;
    u16(State) ^= kFlightState;
    uint16_t direction = rom::turned_back(u16(Facing));
    u16(Facing) = direction;
    if (direction == Right) wram::u16(kBeltLoopWord) = 2;
    u16(kCellStep) = step_along(direction);
}

// C1:0000  Over the bomb on its cell and on.
void Thrown::hop_over() const {
    u16(Status) = kFlying;
    u16(Y) -= kHopLift;
    stop_x();
    stop_y();
    set_path(rom::throw_path(1, u16(Facing)));
    uint8_t kind = ReadLong8(wram::ptr24(kStrayPointer)) & kKindMask;
    u8(BombKind) = kind;
    u16(Sprite) = rom::bomb_sprite(kind);
}

// C1:0F81  An arrow on the floor turns it, once.
void Thrown::follow_arrow() const {
    uint16_t tile = wram::tile(u16(Cell));
    if ((tile & tile::TypeMask) < kArrowUp) {
        u16(kArrowState) = 0;
        return;
    }
    if (u16(kArrowState) & (kIgnoresArrows | kTurnedByArrow)) return;
    wram::u16(kBeltLoopWord) = kArrowTolerance;
    if (!near_cell_centre(kArrowTolerance)) return;
    u16(kArrowState) |= kTurnedByArrow;
    stop_at_cell_centre();
    switch (tile) {
    case kArrowUp:    roll_towards(Up); break;
    case kArrowDown:  roll_towards(Down); break;
    case kArrowRight: roll_towards(Right); break;
    case kArrowLeft:  roll_towards(Left); break;
    }
}

void Thrown::roll_towards(Direction direction) const {
    bool along_x = direction == Right || direction == Left;
    bool back = direction == Left || direction == Up;
    uint16_t sign = along_x ? RunsLeft : RunsUp;
    u16(State) = uint16_t((u16(State) & ~sign) | (back ? sign : 0));
    u16(along_x ? XSpeed : YSpeed) = kRollSpeed;
    u16(kCellStep) = step_along(direction);
    u16(Facing) = direction;
}

void Thrown::roll() const {
    if (u16(Mode) & kParked) return;
    if (goes_off()) {
        land();
        return;
    }
    auto bump = [this] { u8(BombKind) & kJellyBomb ? turn_back() : land(); };
    const uint16_t next = uint16_t(u16(Cell) + u16(kCellStep));
    if (!way_is_clear(next)) {
        bump();
        return;
    }
    wram::u16(kBeltLoopWord) = kRollTolerance;
    if (near_cell_centre(kRollTolerance)) {
        uint16_t tile = wram::tile(next) & 0xFF;
        if ((tile & tile::Occupied) && tile != tile::Item && tile != kWalkableOccupied) {
            if (tile == kBouncer) turn_back();
            else if (wram::tile(u16(Cell)) == tile::BombTicking) hop_over();
            else bump();
            return;
        }
    }
    follow_arrow();
}

// ---------------------------------------------------------------------------------------------
// Coming down

// C1:3ECD  A wall that sends things back turns it round, once.
void Thrown::turn_at_wall() const {
    if ((u16(Mode) & kTurnedRound) || u8(Tile) != kSendsBack) return;
    u16(Mode) |= kTurnedRound;
    u16(Facing) = rom::sent_back(u16(Facing));
    u16(State) ^= kSigns;
}

// C1:3E11  Over a pit it falls.
void Thrown::fall_into_pit() const {
    if ((u16(Mode) & kFalls) || u8(Tile) != kPit) return;
    u16(Mode) |= kFalls;
    uint16_t animation = u16(Kind) == kDebris ? rom::falling_item() : rom::falling_bomb(u8(BombKind));
    u16(Sprite) = animation;
    u16(kPadHeld) = animation;
    u16(kControl) = uint16_t((u16(kControl) | 0x2000) & 0x3FFF);
    u16(Object::Timer) = 0;
    u16(Flags) &= uint16_t(~kInvisible);
    stop_x();
    stop_y();
}

// C1:2F6C  Over a place without floor it goes on to the next cell that has some (round the stage if need be).
void Thrown::skip_missing_floor() const {
    if (u8(BombKind) & kJellyBomb) return;
    if (wram::tile_gfx(u16(kGfxCell)) & kPictureMask) return;
    if (u16(Mode) & kFalls) return;
    uint16_t direction = u16(Facing);
    uint16_t dx = 0, dy = 0;
    if (direction & Right) dx = kCellSize;
    else if (direction & Left) dx = uint16_t(-kCellSize);
    else if (direction & Down) dy = kCellSize;
    else if (direction & Up) dy = uint16_t(-kCellSize);
    else return;
    uint16_t x = u16(X), y = u16(Y);
    for (;;) {
        uint16_t gfx = stage::Map::gfx_index_at(x, y);
        wram::u16(addr::LastCellTested) = gfx;
        if (wram::tile_gfx(gfx) & kPictureMask) {
            u16(kGfxCell) = gfx;
            break;
        }
        if (dx) x = uint16_t(x + dx) & kXyMask;
        else y = uint16_t(y + dy) & kXyMask;
    }
    if (dx) u16(X) = x;
    else u16(Y) = y;
    update_tile();
}

// C0:93D1  One more hop the way it goes.
void Thrown::hop_on() const {
    stop_x();
    stop_y();
    u16(Distance) = 0;
    set_path(rom::throw_path(0, u16(Facing)));
    if (!in_battle()) {
        turn_at_wall();
        fall_into_pit();
    }
    skip_missing_floor();
}

void Thrown::face_anywhere() const {
    uint16_t direction = rom::scatter_direction(wram::u16(kFifthRandom) & kRandomMask);
    u16(Facing) = direction;
    u16(State) = uint16_t((u16(State) & 0xFF00) | rom::flight_flags(direction));
}

// C0:93A2  Somebody or something is where it comes down.
void Thrown::bounce() const {
    if (u8(BombKind) & kJellyBomb) face_anywhere();
    hop_on();
}

// C0:92FB  A jelly bomb does not stay down.
void Thrown::jump_again() const {
    face_anywhere();
    stop_x();
    stop_y();
    set_path(rom::bounce_path(rom::flight_distance(wram::u16(kThirdRandom) & kRandomMask), u16(Facing)));
    stage::CellCentre centre = stage::Map::centre(u16(Cell));
    u16(X) = centre.x;
    u16(Y) = centre.y & wram::u16(kYMask);
}

// C0:8E0A  Off the head of a player who holds a bomb up, back to where it came from.
void Thrown::bounce_off_player(Object who) const {
    u16(X) = who.u16(X);
    u16(Y) = who.u16(Y);
    stop_x();
    stop_y();
    uint16_t direction = u16(Facing);
    set_path(rom::bounce_path(u16(Distance), direction));
    u16(Facing) = rom::opposite(direction);
}

// C0:8D6A  The players on its cell.
bool Thrown::hits_players() const {
    bool hit = false;
    for (uint16_t n = 0; n < kPlayers; n++) {
        player::Player who = player::Player::numbered(uint8_t(n));
        Object o(who.ptr());
        if ((o.u16(State) & player::state::Dying) || (o.u16(Status) & kOutOfReach)) continue;
        if (o.u16(Cell) != u16(Cell)) continue;
        if (who.lifts_bomb()) {
            bool holds_power = o.u8(BombKind) & kPowerBomb;
            if (!(u8(BombKind) & kPowerBomb) || holds_power) {
                bounce_off_player(o);
                hit = true;
                continue;
            }
            scatter_from(o, wram::u16(kListTag));          // the heavier one: it loses its bomb
        }
        if (who.shielded()) continue;
        bounce();
        who.knock_down();
        hit = true;
    }
    return hit;
}

// C1:1F95  The enemies on its cell.
bool Thrown::hits_enemy() const {
    bool struck = false;
    any_listed(kFirstEnemyEntry, [&](Object o, uint16_t) {
        if (o.ptr() == ptr() || o.u16(Cell) != u16(Cell) || (o.u16(State) & kUntouched)) return false;
        uint16_t kind = o.u16(Kind);
        if (kind != kPulledBombKind && (kind & (kGadgetBit | 0xFF00))) return false;
        bounce();
        if ((o.u16(kArrowState) & kBounceOnly) || kind == kPulledBombKind) return true;
        uint16_t type = kind & 0x3F;
        if (type >= kFirstHardType && (type < kBlasterFirst || type >= kBlasterEnd)) return false;
        enemy::Enemy(o.ptr()).struck();
        struck = true;
        return true;
    });
    return struck;
}

// C0:8C6F  Something rides the belt on its cell.
bool Thrown::belt_is_taken() const {
    return any_listed(0, [&](Object o, uint16_t) {
        return o.u16(Cell) == u16(Cell) && (o.u16(Mode) & kOnBelt);
    });
}

// C1:04A0  In a battle: another bomb or thing is on its cell, or heading for it.
bool Thrown::cell_is_taken() const {
    if (!in_battle()) return false;
    const uint16_t cell = u16(Cell);
    return any_listed(kPlayers * 2, [&](Object o, uint16_t i) {
        if (o.ptr() == ptr() || !(o.u16(State) & 0x8000) || (o.u16(Status) & kFlying)) return false;
        return wram::u16(addr::ObjectTargetCells + i) == cell || o.u16(Cell) == cell;
    });
}

void Thrown::come_down() const {
    sound::play(sound::Effect::BombLands);
    u16(Flags) |= kInvisible;
    const uint16_t under = wram::u16(kTileUnderMovingBomb);
    bool on_belt = under >= kBeltRight && under < kBeltsEnd;
    if ((on_belt && belt_is_taken()) || cell_is_taken() || under == kNoLanding || (under & tile::Occupied)) {
        bounce();
        return;
    }
    if (!in_battle() && hits_enemy()) return;
    if (hits_players()) return;
    if ((u8(BombKind) & kJellyBomb) && bombs::Bomb(u16(Bomb)).fuse() != 1) jump_again();
    else land();
}

void Thrown::fly() const {
    u16(Flags) &= uint16_t(~kInvisible);
    if (!follow_path()) come_down();
}

// ---------------------------------------------------------------------------------------------

void Thrown::update() const {
    wram::u16(kTileUnderMovingBomb) = wram::tile(u16(Cell));
    if (u16(Mode) & kFalls) {
        fall();
        return;
    }
    burn_fuse();
    uint16_t status = u16(Status);
    if (status & kFlying) fly();
    else if (status & kRolling) roll();
    else if (u16(Mode) & kOnBelt) ride_belt();
}

// C0:9543  The block lies on the cell it has got to, and the object is gone.
void Thrown::settle_block() const {
    u16(State) = 0;
    stop_x();
    stop_y();
    u16(X) = kGoneX;
    u16(Y) = kGoneY;
    wram::tile(u16(Cell)) = tile::SoftBlock;
    wram::tile_gfx(u16(kGfxCell)) = kSoftBlockPicture;
}

void Thrown::slide_block() const {
    const uint16_t cell = u16(Cell), type = wram::tile(cell) & tile::TypeMask;
    if (type == tile::Flame) {
        const uint16_t x = u16(X);
        settle_block();
        blocks::DissolvingBlock::start_pushed(cell, u16(kGfxCell), x);
        return;
    }
    if (type == tile_type::Item) clear_item();
    const uint16_t next = uint16_t(cell + u16(kCellStep));
    const bool taken = any_listed(0, [&](Object o, uint16_t) {
        return !(o.u16(Status) & (kOutOfReach | kFlying)) && (someone_heads_for(next) || o.u16(Cell) == next);
    });
    const uint8_t ahead = uint8_t(wram::tile(next));
    if (taken || ((ahead & tile::Occupied) && ahead != tile::Item)) settle_block();
}

void Thrown::update_debris() const {
    if (u16(Mode) & kFalls) {
        fall();
        return;
    }
    if (follow_path()) return;
    sound::play(sound::Effect::ItemLands);
    const uint16_t cell = u16(Cell), tile = wram::tile(cell);
    if (tile == kPitEdgeA || tile == kPitEdgeB || tile == kNoLanding || (tile & tile::Occupied) || tile == tile::Flame) {
        hop_on();
        return;
    }
    wram::tile_gfx(u16(kGfxCell)) = u16(DebrisCode);
    wram::tile(cell) = tile::Item;
    enemy::Enemy(ptr()).vanish_off_screen();
}

std::optional<Thrown> Thrown::item_from(Object loser, uint16_t picture, uint16_t count) {
    auto spawned = Object::spawn_from(rom::kDebrisRecord, wram::u16(kListTag));
    if (!spawned) return std::nullopt;
    Thrown t(*spawned);
    t.u16(X) = loser.u16(X);
    t.u16(Y) = uint16_t(loser.u16(Y) - kItemLift) & wram::u16(kYMask);
    t.u16(DebrisCode) = picture;
    uint16_t y_fraction = t.u16(YSpeedFrac);      // (the original clears the whole speed twice instead)
    t.stop_x();
    t.stop_y();
    t.u16(YSpeedFrac) = y_fraction;
    uint16_t random = wram::u16(kFrameRandom + count * 2u) & kRandomMask;
    uint16_t direction = rom::scatter_direction(random);
    t.u16(Facing) = direction;
    t.u16(State) |= rom::flight_flags(direction);
    t.set_path(rom::item_path(rom::flight_distance(random), direction));
    t.u16(Sprite) = spin(direction);
    return t;
}

}  // namespace thrown

// ---------------------------------------------------------------------------------------------
// The hook adapters: the object is in [$6A]. The dispatcher (C0:8230) and the update loops after it
// load registers of their own.

namespace {
void leave_moving_bomb() {
    dead_scratch_poison(DEAD_MOVING_BOMB);
    SetM8(0);
    Ret_RTL();
}
}  // namespace

extern "C" void Thrown_Update(void) {
    thrown::Thrown(Object(wram::u16(0x6A))).update();
    leave_moving_bomb();
}

extern "C" void Thrown_UpdateDebris(void) {
    thrown::Thrown(Object(wram::u16(0x6A))).update_debris();
    leave_moving_bomb();
}

extern "C" void Thrown_SkipMissingFloor(void) {
    thrown::Thrown(Object(wram::u16(0x6A))).skip_missing_floor();
    dead_scratch_poison(DEAD_OBJECTS);
    SetM8(0);
    Ret_RTL();
}
