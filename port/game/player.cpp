// The player: see player.hpp.
#include "player.hpp"

#include "bombs.hpp"
#include "dead_scratch.h"
#include "objects.hpp"
#include "stage.hpp"
#include "sound.hpp"
#include "wram.hpp"
#include "thrown.hpp"
#include "tiles.hpp"

extern "C" {
#include "hook.h"

// The tables in the ROM that only this file reads.
namespace rom {
// What a player does with a bomb it throws: its pose by facing, and the one for picking it up.
inline uint16_t throw_pose(uint16_t facing) { return wram::rom16(0xC5EE41u + facing); }
inline uint16_t lift_pose(uint16_t facing) { return wram::rom16(0xC5EE2Fu + facing); }
}  // namespace rom
}

namespace player {
namespace {

using wram::u16;
using wram::u8;
namespace addr = wram::addr;

constexpr uint32_t kGameMode = 0xB9;              // GameModeFlags (tiles.hpp game_mode::)
constexpr uint32_t kCurrentStage = 0x1A;          // world << 4 | stage - 1
constexpr uint32_t kObjectList = 0x7E2620;        // pointers to the objects, $FFFF-terminated
constexpr uint32_t kObjectCells = 0x7E2720;       // the cell of each object of the list
constexpr uint32_t kRangeCells = 0x7E2FF0;        // {cell, ?} where bombs reach nine cells
constexpr uint32_t kHazardKind = 0x7E5D5A;        // 0 flame, 1 / 2 the stage hazards

constexpr uint16_t kFirstObject = 0x8400;         // objects below this are the players
constexpr uint16_t kObjectKind = 0x7E;
constexpr uint16_t kObjectCarriesBit = 0x0100;    // (a thing a player can stand on a bomb with)
constexpr uint16_t kObjectKindOnBomb = 0x29;
constexpr uint16_t kSpecialRangeStage = 6;
constexpr unsigned kMaxBombsOutside = 9;          // outside battle, only nine bombs at once
constexpr uint8_t kNineCells = 9;
constexpr uint16_t kFuseTicks = 0x48;
constexpr uint16_t kFlashFrames = 0xC0;
constexpr uint16_t kHurtRange = 0x1C;             // animation sets of a hurt / dead player
constexpr uint16_t kDeadRange = 0x1E;
constexpr uint16_t kBombSerialStep = 1;
constexpr uint16_t kAnimHazard = 7;
constexpr uint16_t kAnimLifting = 8;
constexpr uint16_t kModeHazard1 = 0xC8, kModeHazard2 = 0xD0;   // $B9 values of the stage hazards
constexpr uint16_t kHasGlove = 0xFE;
constexpr uint32_t kHazardCell = 0x7E5C0E;        // where the stage hazard last caught a player
constexpr uint32_t kYMask = 0x7E5D3C;             // keeps a y position on screen
constexpr uint16_t kHurtFrames = 4;               // animation / frame numbers of a mount lost
constexpr uint16_t kSpriteHurt = 0x10;
constexpr uint16_t kLouieFreed = 0x0FFF;
constexpr uint16_t kLouieRunsAway = 0x8001;
constexpr uint32_t kObjectIndex = 0x1C;           // the caller's object index (a thrown bomb keeps it)
constexpr uint16_t kAnimClock = 0x0C;
constexpr uint8_t kMinFuseToLift = 4;             // a bomb about to go off cannot be picked up

namespace pad { constexpr uint16_t BombButton = 0x0080, Stop = 0x0040, Detonate = 0x8000; }
namespace kind { constexpr uint8_t Thrower = 2, Counts3 = 3, Counts6 = 6; }
namespace bomb_kind { constexpr uint8_t Power = 0x02; }   // one at a time, reaches nine cells


// A player with the bomb button: the steps only this file needs.
class Bomber : public Player {
public:
    explicit Bomber(const Player &p) : Player(p) {}
    bool new_press(uint16_t button, uint16_t held) const;
    bool rides_a_shuttle() const;
    bool bomb_in_the_way() const;
    bool object_in_the_way() const;
    std::optional<bombs::Bomb> place_bomb() const;
    uint8_t blast_range() const;
};
}  // namespace

// ---------------------------------------------------------------------------------------------
// The buttons

void Player::bomb_buttons() const {
    const Bomber self(*this);
    if (!(u16(off::State) & state::Live) || (u16(off::State) & state::Dying)) return;
    if (u16(off::Status) & status::Stunned) return;
    if ((u16(off::Mode) & mode::Absent) && !self.rides_a_shuttle()) return;
    bomb_button();
    detonate_button();
    stop_button();
}

// C0:2975  On a shuttle platform the player counts as absent, but may still use its bombs.
bool Bomber::rides_a_shuttle() const {
    constexpr uint16_t kShuttle = 0x00DC, kPlatformState = 0xC0, kCarrying = 0x0800;
    const Object platform(u16(off::Louie) | 0x8000);
    return platform.u16(Object::Kind) == kShuttle && (platform.u16(kPlatformState) & kCarrying);
}

// Whether `button` went down this frame; `held` is the Ctrl bit that remembers it.
bool Bomber::new_press(uint16_t button, uint16_t held) const {
    if (!(u16(off::Pad) & button)) {
        u16(off::Ctrl) &= uint16_t(~held);
        return false;
    }
    if (u16(off::Ctrl) & held) return false;
    u16(off::Ctrl) |= held;
    return true;
}

void Player::detonate_button() const {
    const Bomber self(*this);
    constexpr int kMostPlayers = 8;
    if (self.new_press(pad::Detonate, ctrl::DetonateHeld)) bombs::detonate_oldest(uint8_t(number() % kMostPlayers));
}

void Player::stop_button() const {
    const Bomber self(*this);
    if (!self.new_press(pad::Stop, ctrl::StopHeld)) return;
    for (uint32_t entry = kObjectList; wram::u16(entry) != 0xFFFF; entry += 2) {
        if (wram::u16(entry) < kFirstObject) continue;
        const thrown::Thrown bomb{Object(wram::u16(entry))};
        if (bomb.slides() && bomb.u16(thrown::Thrown::Owner) == number() &&
            wram::tile(bomb.u16(Object::Cell)) != tile::BombTicking)
            bomb.land();
    }
}

// ---------------------------------------------------------------------------------------------
// Bombs of a player

namespace {
unsigned bombs_out() {
    unsigned n = 0;
    while (bombs::listed(n)) ++n;
    return n;
}
}  // namespace

Player Player::owner_of(bombs::Bomb b) {
    if (b.state() & bombs::state::AltAnim) return Player(0x8500);     // the special thrower's object
    return numbered(b.owner());
}

void Player::bomb_went_off() const {
    uint8_t out = u8(off::Placed);
    if (out) u8(off::Placed) = --out;
    uint8_t type = u8(off::Kind);
    uint8_t left;
    if (type == kind::Counts3) left = 0;
    else if (type == kind::Counts6) left = out ? 0 : 1;
    else left = uint8_t(u8(off::MaxBombs) - u8(off::Placed));
    u8(off::BombsLeft) = left;
}

// C0:31EB  A bomb already lies under the player (or the tile there does not take one).
bool Bomber::bomb_in_the_way() const {
    uint16_t t = u8(off::Tile) & tile::TypeMask;
    if (t == tile_type::NoBombs) return true;
    if (t == tile::Flame) return false;
    for (int i = 0; auto b = bombs::listed(i); i++)
        if (b->ticking() && b->gfx() == u16(off::Pos)) return true;
    return false;
}

// C0:319A  An object that can sit on a bomb stands on the player's cell.
bool Bomber::object_in_the_way() const {
    for (uint16_t i = 0; wram::u16(kObjectList + i) != 0xFFFF; i += 2) {
        uint16_t o = wram::u16(kObjectList + i);
        if (o < kFirstObject) continue;
        uint16_t what = wram::u16(0x7E0000u + o + kObjectKind);
        if (!(what & kObjectCarriesBit) && (what & tile::TypeMask) != kObjectKindOnBomb) continue;
        if (wram::u16(kObjectCells + i) == u16(off::Cell)) return true;
        if (wram::u16(0x7E0000u + o + off::Cell) == u16(off::Cell)) return true;
    }
    return false;
}

// The bomb's range: the player's, or nine cells on the listed cells (stage 6 and world 1).
uint8_t Bomber::blast_range() const {
    uint16_t stage = wram::u16(kCurrentStage);
    if (stage == kSpecialRangeStage || (stage & 0xF0) == 0x10) {
        for (uint16_t x = 0;; x += 4) {
            uint16_t cell = wram::u16(kRangeCells + x);
            if (cell & 0x8000) break;
            if (cell == u16(off::Cell)) return kNineCells;
        }
    }
    return u8(off::Range);
}

// C0:34C0  Put a bomb of the player's in the first free slot.
std::optional<bombs::Bomb> Bomber::place_bomb() const {
    auto slot = bombs::Bomb::allocate();
    if (!slot) return std::nullopt;
    bombs::Bomb b = *slot;
    uint8_t kind = u8(off::BombKind);
    if ((kind & bomb_kind::Power) && u8(off::Placed)) kind = 0;
    u8(off::LastBombKind) = kind;
    b.state() = uint16_t(kind) | bombs::state::Live;
    b.gfx() = u16(off::Pos);
    b.fuse() = kFuseTicks;
    b.owner() = uint8_t(number());
    b.attr() = uint8_t((number() + 1) << 2);
    b.range() = blast_range();
    uint16_t serial = u16(off::Serial) + kBombSerialStep;
    u16(off::Serial) = serial;
    b.serial() = uint8_t(serial);
    b.timer() = 1;
    b.frame() = 0;
    b.cell() = u16(off::Cell);
    wram::tile(b.cell()) = tile::BombTicking;
    if (b.state() & bomb_kind::Power) b.range() = kNineCells;
    return b;
}

// C0:2CAF  The bomb button of a player in a special move: it throws its bomb.
void Player::special_move() const {
    u16(off::Status) = status::Stunned;
    u16(off::Sprite) = rom::throw_pose(u16(off::Facing));
    u16(off::AnimFrame) = u16(off::Anim) - 1;
    u16(off::Ctrl) = (u16(off::Ctrl) | ctrl::NewAnimation) & ctrl::Mask;
    thrown::Thrown::throw_from(Object(ptr()), wram::u16(kObjectIndex));
}

// C0:3055  A thrower places a bomb on every second press.
bool Player::thrower_places() const {
    u16(off::Ctrl) = u16(off::Ctrl) ^ ctrl::Alternate;
    if (!(u16(off::Ctrl) & ctrl::Alternate)) return false;
    u16(off::Ctrl) = u16(off::Ctrl) & ~ctrl::BombHeld;
    return !(u8(off::Tile) & tile::Occupied);
}

// C0:2F6E  Pick up the bomb on the player's cell: only its own, and not one about to go off.
void Player::pick_up_bomb() const {
    if (u16(off::Status) & (status::OutOfReach | status::Stunned | status::CarriesBomb)) return;
    for (int i = 0; i < bombs::kSlots; i++) {
        bombs::Bomb b = bombs::Bomb::slot(i);
        if (!b.live() || !b.ticking() || b.cell() != u16(off::Cell)) continue;
        if (b.fuse() < kMinFuseToLift) return;
        b.clear_blast_map();
        if ((ptr() & 0x0F00) != uint16_t(b.owner() << 8)) return;
        u16(off::Carried) = b.ptr();
        u8(off::LastBombKind) = uint8_t(b.state() & bombs::state::AnimSet);
        u16(off::Status) = u16(off::Status) | status::Stunned | status::CarriesBomb;
        u16(off::Sprite) = rom::lift_pose(u16(off::Facing));
        u16(off::Anim) = u16(off::Anim) + 1;
        u16(off::AnimFrame) = u16(off::Anim);
        u16(off::Ctrl) = (u16(off::Ctrl) | ctrl::NewAnimation) & ctrl::Mask;
        u16(kAnimClock) = 0;
        b.state() = b.state() | bombs::state::Frozen;
        stage::Map::restore(b.cell(), b.gfx());
        sound::play(sound::Effect::BombLifted);
        return;
    }
}

void Player::bomb_button() const {
    const Bomber self(*this);
    bool force = false;
    if (!(u16(off::Pad) & pad::BombButton)) {
        if (u16(off::Status) & status::SpecialMove) { special_move(); return; }
        if (u8(off::Kind) == kind::Thrower) {
            if (!thrower_places()) return;
            force = true;
        } else {
            u16(off::Ctrl) = u16(off::Ctrl) & ~ctrl::BombHeld;   // released: the next press counts again
            return;
        }
    }
    if (!force) {
        uint16_t c = u16(off::Ctrl);
        if (c & ctrl::BombHeld) return;                        // still the same press
        u16(off::Ctrl) = c | ctrl::BombHeld;
        uint8_t t = u8(off::Tile);
        if (t & tile::Occupied) {                               // a bomb here: maybe pick it up
            if (!u8(kHasGlove)) return;
            if ((t & tile::TypeMask) != tile_type::Bomb) return;
            if (u16(off::Anim) == kAnimLifting) return;
            pick_up_bomb();
            return;
        }
    }
    if (self.bomb_in_the_way() || self.object_in_the_way()) return;
    if (!(wram::u16(kGameMode) & game_mode::Battle) && bombs_out() >= kMaxBombsOutside) return;
    uint8_t left = u8(off::BombsLeft);
    if (!left) return;
    u8(off::BombsLeft) = left - 1;
    auto b = self.place_bomb();
    if (!b) return;
    sound::play(sound::Effect::BombPlaced);
    ++u8(off::Placed);
    wram::u16(addr::BlastHitSpecial) = 0;
    bombs::light_cell(*b);
    for (bombs::Side s : {bombs::Side::Up, bombs::Side::Down, bombs::Side::Left, bombs::Side::Right}) b->extend(s);
    bombs::light_special_cells();
}

// ---------------------------------------------------------------------------------------------
// Getting hurt

void Player::hit_check() const {
    if (u16(off::Mode) & mode::Absent) return;
    if (u16(off::State) & state::Offstage) return;
    if (u16(off::Mode) & mode::Untouchable) return;
    Object(ptr()).update_tile();
    if (u16(off::Flags) & flag::Flashing) return;
    wram::u16(kHazardKind) = 0;
    if ((u8(off::Tile) & tile::TypeMask) != tile::Flame) {
        // not a flame: the two stage-specific hazards
        uint16_t gm = wram::u16(kGameMode);
        if (gm & game_mode::Battle) return;
        if (gm == kModeHazard1) wram::u16(kHazardKind) = 1;
        else if (gm == kModeHazard2) wram::u16(kHazardKind) = 2;
        else return;
        stop_in_cell();                                         // (it hurts itself there)
    } else {
        if (!(wram::u16(kGameMode) & game_mode::Battle) && (u16(off::Mount) & 0x8000)) {
            lose_mount();                                       // the Louie takes the hit
            return;
        }
        uint8_t hearts = u8(off::Hearts);
        if (hearts) {
            if (hearts < 0x80) u8(off::Hearts) = hearts - 1;
            u16(off::Flags) = u16(off::Flags) | flag::Flashing;
            u8(off::FlashTimer) = uint8_t(kFlashFrames);
            return;
        }
    }
    die();
}

void Player::stop_in_cell() const {
    uint16_t cell = u16(off::Cell);
    wram::u16(kHazardCell) = cell;
    stage::CellCentre at = stage::Map::centre(cell);
    u16(Object::X) = at.x;
    u16(Object::Y) = at.y & wram::u16(kYMask);
    Object o(ptr());
    o.stop_x();
    o.stop_y();
    o.update_tile();
}

// C1:29E0, C1:2A3F  The Louie takes the hit for its rider: the player is flashing and standing
// free, the Louie runs off.
void Player::lose_mount() const {
    u16(off::Flags) = u16(off::Flags) | flag::Flashing;
    u8(off::FlashTimer) = uint8_t(kFlashFrames);
    u16(off::Status) = 1;
    u16(off::Sprite) = kSpriteHurt;
    u16(off::Anim) = kHurtFrames;
    u16(off::AnimFrame) = 0;
    u16(off::Ctrl) = (u16(off::Ctrl) | ctrl::NewAnimation) & ctrl::Mask;
    u16(0x0C) = 0;
    u16(off::Pad) = 0;
    u16(off::Mount) = u16(off::Mount) & 0x7FFF;
    Object louie(u16(off::Louie));
    louie.u16(off::Anim) = 0;
    louie.u16(off::Sprite) = kSpriteHurt;
    louie.u16(0x0C) = kLouieFreed;
    louie.u16(0x68) = (louie.u16(0x68) & 0x7FFF) | 3;
    for (uint16_t f : {0x14, 0x16, 0x1C, 0x1E}) louie.u16(f) = 0;
    louie.u16(0xBE) = kLouieRunsAway;
}

void Player::die() const {
    if (u16(off::Status) & status::CarriesBomb) thrown::Thrown::scatter_from(Object(ptr()), wram::u16(kObjectIndex));
    u8(off::Kind) = 0;
    u16(off::Flags) = u16(off::Flags) & ~flag::Armed;
    u16(off::State) = u16(off::State) | state::Dying;
    u16(off::Status) = status::OutOfReach | status::Stunned;
    uint16_t hazard = wram::u16(kHazardKind);
    uint16_t anim = hazard ? kAnimHazard : 0;
    u16(off::Anim) = anim;
    u16(off::AnimFrame) = anim;
    u16(off::Sprite) = hazard == 1 ? kHurtRange : kDeadRange;
    u16(off::Ctrl) = (u16(off::Ctrl) | ctrl::NewAnimation) & ctrl::Mask;
}

void die_registers(const Player &p) {
    Cpu *c = g_cpu;
    uint16_t hazard = wram::u16(0x7E5D5A);
    uint16_t ctrl = p.u16(off::Ctrl);
    c->a = ctrl;
    c->x = hazard == 1 ? 0x1C : 0x1E;
    c->y = off::Ctrl;
    SetNZ16(ctrl);
    SetFlag(FC, hazard >= 1);
    SetM8(0);
}

}  // namespace player

// ---------------------------------------------------------------------------------------------
// The hook adapters: the player is in [$6A]. Their callers ignore the registers and flags; only
// the register widths are the original's (16 bits).

extern "C" void Player_BombButtons(void) {
    player::Player(wram::u16(0x6A)).bomb_buttons();
    dead_scratch_poison(DEAD_BOMB_BUTTONS);
    dead_scratch_poison(DEAD_PLAYER);
    dead_scratch_poison(DEAD_THROWN);
    SetM8(0);
    Ret_RTL();
}

extern "C" void Player_BombReturned(void) {
    player::Player(wram::u16(0x70)).bomb_went_off();
    SetM8(0);
    Ret_RTL();
}

extern "C" void Player_HitCheck(void) {
    player::Player(wram::u16(0x6A)).hit_check();
    dead_scratch_poison(DEAD_PLAYER);
    dead_scratch_poison(DEAD_OBJECTS);
    SetM8(0);
    Ret_RTL();
}

// C0:A675 is also entered by a jump from other routines (its RTL returns to theirs), so its
// registers are the original's.
extern "C" void Player_Die(void) {
    player::Player p(wram::u16(0x6A));
    p.die();
    player::die_registers(p);
    dead_scratch_poison(DEAD_THROWN);
    Ret_RTL();
}
