// A player on a cell that has turned solid is thrown off it: it flies on, cell by cell, until it comes
// down on one it can stand on (player.hpp).
#include "objects.hpp"
#include "player.hpp"
#include "wram.hpp"
#include "sound.hpp"
#include "thrown.hpp"
#include "tiles.hpp"
#include "data.hpp"

// The tables in the ROM that only this file reads.
namespace rom {
// A player thrown off its cell: the animation set of a direction (2 right, 4 left, 8 down, $10 up), the
// speeds and their signs, and where a corner turns it.
struct FlyingOff { uint16_t signs; uint8_t speed_x, speed_y; };
inline uint16_t facing_sprite(uint16_t direction) { return wram::rom16(data::at(data::Name::PlayerPushedOffFacingSprite) + direction); }
inline uint16_t turned_in_flight(uint16_t direction) { return wram::rom16(data::at(data::Name::OppositeDirections) + direction); }
inline FlyingOff flying_off(uint16_t direction) {
    const uint32_t entry = data::at(data::Name::PushedOffSpeeds) + uint16_t(direction * 4u);
    const uint16_t first = wram::rom16(entry);
    return {uint16_t(first >> 8 & 3), uint8_t(first), wram::rom8(entry + 2)};
}
}  // namespace rom

namespace player {
namespace {

constexpr uint16_t kStunned = 0x0001, kCarriesBomb = 0x0002, kPushedOff = 0x0008, kOutOfReach = 0x0800;   // Status
constexpr uint16_t kTurnedAtCorner = 0x1000;      // Mode: it has been turned round once on this flight
constexpr uint16_t kFacesAway = 0x0100;           // Flags: the other half of the animation
constexpr uint16_t kFacesAwayFrame = 2, kFlyingAnim = 4;
constexpr uint16_t kTurnBits = 0x3000, kTurnMask = 0x3FFF;   // Ctrl: the animation starts anew
constexpr uint16_t kPlanMask = 0x3FFF;         // (of a computer player)
constexpr uint16_t kSignBits = Object::RunsLeft | Object::RunsUp;

constexpr uint8_t kNudges = 0xFB, kBurning = 0xC1, kTurnsRound = 0xC6, kDeadlyA = 0xC8, kDeadlyB = 0xD0;   // tiles
constexpr uint16_t kNudge = 8, kScreenMiddle = 0x80;
constexpr uint8_t kBurnFrames = 0xC0, kEndlessHearts = 0x80;

// A battle's field on the screen: nobody is thrown off over its border.
constexpr uint16_t kTopRows = 0x28, kBottomRows = 0xD7, kLeftColumns = 0x19, kRightColumns = 0xE7;
constexpr uint16_t kUpDown = thrown::Up | thrown::Down, kAcross = thrown::Left | thrown::Right;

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
    const uint16_t sent_to = uint8_t(r_->sent_to);
    uint16_t way = sent_to ? sent_to : r_->facing;
    if (arena == Arena::Stage) return way;
    if (!way) way = thrown::Down;
    const uint16_t x = r_->x, y = r_->y;
    if (y >= kBottomRows || y < kTopRows) {
        if (!(way & kUpDown)) way = y >= kBottomRows ? thrown::Up : thrown::Down;
    } else if (x < kLeftColumns || x >= kRightColumns) {
        if (!(way & kAcross)) way = x < kLeftColumns ? thrown::Right : thrown::Left;
    }
    return way;
}

void InFlight::face(uint16_t direction) const {
    r_->facing = direction;
    r_->animation_set = rom::facing_sprite(direction);
}

void InFlight::fly_off(uint16_t direction) const {
    const rom::FlyingOff flight = rom::flying_off(direction);
    r_->state = uint16_t((r_->state & ~kSignBits) | flight.signs);
    r_->x_speed = flight.speed_x;
    r_->y_speed = flight.speed_y;
    r_->animation = kFlyingAnim;
    r_->animation_frame = r_->flags & kFacesAway ? kFacesAwayFrame : 0;
    r_->control = (r_->control | kTurnBits) & kTurnMask;
    r_->timer = 0;
    r_->pad = 0;
    r_->plan &= kPlanMask;
}

void Player::push_off() const {
    const InFlight self(*this);
    stop_in_cell();
    if (r_->status & kCarriesBomb) thrown::Thrown::scatter_from(Object(ptr()));
    r_->status = kOutOfReach | kPushedOff | kStunned;
    const Arena arena = g_state->mode.flags & game_mode::Battle ? Arena::Battle : Arena::Stage;
    const uint16_t way = self.way_off(arena);
    self.face(way);
    self.fly_off(way);
}

// C0:8302  Fire on the cell it flies over.
void InFlight::burn_in_flight() const {
    if (r_->tile != kBurning) return;
    if ((r_->flags & flag::Flashing) && r_->flash_time != 1) return;
    if (!r_->kit.hearts) {
        die();
        return;
    }
    --r_->kit.hearts;
    r_->flash_time = kBurnFrames;
    r_->flags |= flag::Flashing;
}

// C1:3F4F  A corner turns it, once.
void InFlight::turn_in_flight() const {
    if ((r_->mode & kTurnedAtCorner) || r_->tile != kTurnsRound) return;
    r_->mode |= kTurnedAtCorner;
    const uint16_t direction = rom::turned_in_flight(r_->facing);
    face(direction);
    fly_off(direction);
}

// C1:3F07  Some cells are the end of it.
void InFlight::fly_into_hazard() const {
    if (r_->kit.hearts & kEndlessHearts) return;
    const uint8_t tile = r_->tile;
    if (tile != kDeadlyA && tile != kDeadlyB) return;
    if (tile == kDeadlyB) sound::play(sound::Effect::HazardHit);
    g_state->player.hazard = tile == kDeadlyA ? 1 : 2;
    stop_in_cell();
    die();
}

// C0:82D0, C1:3DDD  Down on its feet, unless there is a bomb or something solid.
void InFlight::come_down() const {
    const uint8_t tile = r_->tile;
    if ((tile & tile::Solid) || tile == tile::BombTicking) return;
    stop_in_cell();
    r_->animation_set = r_->facing;
    r_->animation = r_->animation_frame;
    r_->status = 0;
    r_->control = (r_->control | kTurnBits) & kTurnMask;
}

void Player::leave_solid_cell(Arena arena) const {
    const InFlight self(*this);
    const bool stage = arena == Arena::Stage;
    const bool here = !stage || !(r_->mode & mode::Absent);
    bool flies = here && (r_->status & kPushedOff);
    if (here && !flies) {
        const uint8_t tile = r_->tile;
        if (!stage && tile == kNudges) {          // C1:043F
            const uint16_t y = r_->y;
            r_->y = uint16_t(y < kScreenMiddle ? y + kNudge : y - kNudge);
            return;
        }
        if ((tile & tile::Solid) && !(r_->status & kStunned)) {
            push_off();
            flies = true;
        }
    }
    if (!flies) {
        if (stage) r_->mode &= uint16_t(~kTurnedAtCorner);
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
