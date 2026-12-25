// A player on a cell that has turned solid is thrown off it: it flies on, cell by cell, until it comes
// down on one it can stand on (player.hpp).
#include "dead_scratch.h"
#include "objects.hpp"
#include "player.hpp"
#include "wram.hpp"
#include "sound.hpp"
#include "thrown.hpp"
#include "tiles.hpp"

// The tables in the ROM that only this file reads.
namespace rom {
// A player thrown off its cell: the animation set of a direction (2 right, 4 left, 8 down, $10 up), the
// speeds and their signs, and where a corner turns it.
struct FlyingOff { uint16_t signs; uint8_t speed_x, speed_y; };
inline uint16_t facing_sprite(uint16_t direction) { return wram::rom16(0xC5EAE5u + direction); }
inline uint16_t turned_in_flight(uint16_t direction) { return wram::rom16(0xC5EAF7u + direction); }
inline FlyingOff flying_off(uint16_t direction) {
    const uint32_t entry = 0xC5EB09u + uint16_t(direction * 4u);
    const uint16_t first = wram::rom16(entry);
    return {uint16_t(first >> 8 & 3), uint8_t(first), wram::rom8(entry + 2)};
}
}  // namespace rom

namespace player {
namespace {

namespace addr = wram::addr;

constexpr uint16_t kStunned = 0x0001, kCarriesBomb = 0x0002, kPushedOff = 0x0008, kOutOfReach = 0x0800;   // Status
constexpr uint16_t kTurnedAtCorner = 0x1000;      // Mode: it has been turned round once on this flight
constexpr uint16_t kFacesAway = 0x0100;           // Flags: the other half of the animation
constexpr uint16_t kFacesAwayFrame = 2, kFlyingAnim = 4;
constexpr uint16_t kTurnBits = 0x3000, kTurnMask = 0x3FFF;   // Ctrl: the animation starts anew
constexpr uint16_t kPlan = 0xBE, kPlanMask = 0x3FFF;         // (of a computer player)
constexpr uint16_t kSentTo = 0xC2;                // byte: the direction it is sent to, whatever it faces
constexpr uint16_t kSignBits = Object::RunsLeft | Object::RunsUp;

constexpr uint8_t kNudges = 0xFB, kBurning = 0xC1, kTurnsRound = 0xC6, kDeadlyA = 0xC8, kDeadlyB = 0xD0;   // tiles
constexpr uint16_t kNudge = 8, kScreenMiddle = 0x80;
constexpr uint8_t kBurnFrames = 0xC0, kEndlessHearts = 0x80;

// A battle's field on the screen: nobody is thrown off over its border.
constexpr uint16_t kTopRows = 0x28, kBottomRows = 0xD7, kLeftColumns = 0x19, kRightColumns = 0xE7;
constexpr uint16_t kUpDown = thrown::Up | thrown::Down, kAcross = thrown::Left | thrown::Right;

constexpr uint32_t kHazardKind = 0x7E5D5A;
constexpr uint32_t kListTag = 0x1C;


// A player thrown off its cell: the steps only this file needs.
class InFlight : public Player {
public:
    explicit InFlight(const Player &p) : Player(p) {}
    uint16_t way_off(Arena arena) const;
    void face(uint16_t direction) const;
    void fly_off(uint16_t direction) const;       // C0:83C2
    void burn_in_flight() const;
    void turn_in_flight() const;
    void fly_into_hazard() const;
    void come_down() const;
};
}  // namespace

// C0:843E, C1:3322
uint16_t InFlight::way_off(Arena arena) const {
    const uint16_t sent_to = u8(kSentTo);
    uint16_t way = sent_to ? sent_to : uint16_t(u16(off::Facing));
    if (arena == Arena::Stage) return way;
    if (!way) way = thrown::Down;
    const uint16_t x = u16(Object::X), y = u16(Object::Y);
    if (y >= kBottomRows || y < kTopRows) {
        if (!(way & kUpDown)) way = y >= kBottomRows ? thrown::Up : thrown::Down;
    } else if (x < kLeftColumns || x >= kRightColumns) {
        if (!(way & kAcross)) way = x < kLeftColumns ? thrown::Right : thrown::Left;
    }
    return way;
}

void InFlight::face(uint16_t direction) const {
    u16(off::Facing) = direction;
    u16(off::Sprite) = rom::facing_sprite(direction);
}

void InFlight::fly_off(uint16_t direction) const {
    const rom::FlyingOff flight = rom::flying_off(direction);
    u16(off::State) = uint16_t((u16(off::State) & ~kSignBits) | flight.signs);
    u16(Object::XSpeed) = flight.speed_x;
    u16(Object::YSpeed) = flight.speed_y;
    u16(off::Anim) = kFlyingAnim;
    u16(off::AnimFrame) = u16(off::Flags) & kFacesAway ? kFacesAwayFrame : 0;
    u16(off::Ctrl) = (u16(off::Ctrl) | kTurnBits) & kTurnMask;
    u16(Object::Timer) = 0;
    u16(off::Pad) = 0;
    u16(kPlan) &= kPlanMask;
}

void Player::push_off() const {
    const InFlight self(*this);
    stop_in_cell();
    if (u16(off::Status) & kCarriesBomb) thrown::Thrown::scatter_from(Object(ptr()), wram::u16(kListTag));
    u16(off::Status) = kOutOfReach | kPushedOff | kStunned;
    const Arena arena = wram::u16(addr::GameModeFlags) & game_mode::Battle ? Arena::Battle : Arena::Stage;
    const uint16_t way = self.way_off(arena);
    self.face(way);
    self.fly_off(way);
}

// C0:8302  Fire on the cell it flies over.
void InFlight::burn_in_flight() const {
    if (u8(off::Tile) != kBurning) return;
    if ((u16(off::Flags) & flag::Flashing) && u8(off::FlashTimer) != 1) return;
    if (!u8(off::Hearts)) {
        die();
        return;
    }
    --u8(off::Hearts);
    u8(off::FlashTimer) = kBurnFrames;
    u16(off::Flags) |= flag::Flashing;
}

// C1:3F4F  A corner turns it, once.
void InFlight::turn_in_flight() const {
    if ((u16(off::Mode) & kTurnedAtCorner) || u8(off::Tile) != kTurnsRound) return;
    u16(off::Mode) |= kTurnedAtCorner;
    const uint16_t direction = rom::turned_in_flight(u16(off::Facing));
    face(direction);
    fly_off(direction);
}

// C1:3F07  Some cells are the end of it.
void InFlight::fly_into_hazard() const {
    if (u8(off::Hearts) & kEndlessHearts) return;
    const uint8_t tile = u8(off::Tile);
    if (tile != kDeadlyA && tile != kDeadlyB) return;
    if (tile == kDeadlyB) sound::play(sound::Effect::HazardHit);
    wram::u16(kHazardKind) = tile == kDeadlyA ? 1 : 2;
    stop_in_cell();
    die();
}

// C0:82D0, C1:3DDD  Down on its feet, unless there is a bomb or something solid.
void InFlight::come_down() const {
    const uint8_t tile = u8(off::Tile);
    if ((tile & tile::Solid) || tile == tile::BombTicking) return;
    stop_in_cell();
    u16(off::Sprite) = u16(off::Facing);
    u16(off::Anim) = u16(off::AnimFrame);
    u16(off::Status) = 0;
    u16(off::Ctrl) = (u16(off::Ctrl) | kTurnBits) & kTurnMask;
}

void Player::leave_solid_cell(Arena arena) const {
    const InFlight self(*this);
    const bool stage = arena == Arena::Stage;
    const bool here = !stage || !(u16(off::Mode) & mode::Absent);
    bool flies = here && (u16(off::Status) & kPushedOff);
    if (here && !flies) {
        const uint8_t tile = u8(off::Tile);
        if (!stage && tile == kNudges) {          // C1:043F
            const uint16_t y = u16(Object::Y);
            u16(Object::Y) = uint16_t(y < kScreenMiddle ? y + kNudge : y - kNudge);
            return;
        }
        if ((tile & tile::Solid) && !(u16(off::Status) & kStunned)) {
            push_off();
            flies = true;
        }
    }
    if (!flies) {
        if (stage) u16(off::Mode) &= uint16_t(~kTurnedAtCorner);
        return;
    }
    if (stage) {
        self.turn_in_flight();
        self.fly_into_hazard();
    } else {
        thrown::Thrown(Object(ptr())).skip_missing_floor();
        self.burn_in_flight();
    }
    self.come_down();
}

}  // namespace player

// ---------------------------------------------------------------------------------------------
// The hook adapters, for the stages' own code: the player is in [$6A]; registers do not matter.

namespace {
player::Player current() { return player::Player(wram::u16(0x6A)); }
void leave() {
    dead_scratch_poison(DEAD_PUSHED_OFF);
    SetM8(0);
    Ret_RTL();
}
}  // namespace

extern "C" void Player_StopInCell(void) { current().stop_in_cell(); leave(); }     // C0:456D
extern "C" void Player_PushOff(void) { current().push_off(); leave(); }            // C0:838C
extern "C" void Player_LeaveSolidCell(void) {                                      // C1:3D83
    if (current().u16(player::off::State) & player::state::Live) current().leave_solid_cell(player::Arena::Stage);
    leave();
}
