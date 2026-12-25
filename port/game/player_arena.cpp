// What a battle arena does to the things on its floor (player.hpp): pipes that run under the arena, tunnels,
// doors in the walls, teleports, floor that changes the speed, holes, belts round corners; and the jump.
// The update loop hands these every live object: a bomb or an item on the move takes part in some of it.
//
// Replaces C0:4337 with 4386-4623, 4C66-5344, 538B, 55E1-5740 and C0:5741 with 5763-5A59, 5F97-62E6,
// 6307-6321, 6567, 65A4; the jump C0:65F1-68B6.
#include "battle_arena.hpp"
#include "crowd.hpp"
#include "blocks.hpp"
#include "dead_scratch.h"
#include "objects.hpp"
#include "player.hpp"
#include "wram.hpp"
#include "sound.hpp"
#include "stage.hpp"
#include "thrown.hpp"
#include "tiles.hpp"

// The tables in the ROM that only this file reads.
namespace rom {
// The arenas: the way a pipe's junction sends a player by a random even number, and the way it came from by
// the one it faces (2 right, 4 left, 8 down, $10 up; so everywhere here).
inline uint16_t pipe_direction(uint16_t random) { return wram::rom16(0xC5EB4Du + random); }
inline uint16_t way_back(uint16_t facing) { return wram::rom16(0xC5EB6Du + facing); }
// ... how a door flings it out: the pad it seems to hold, its pictures, its speeds and brakes, their signs and
// the way it faces then.
struct FlungOut { uint16_t speed_x, brake_x, speed_y, brake_y; };
inline uint16_t flung_out_facing(uint16_t facing) { return wram::rom16(0xC5E40Cu + facing); }
inline uint16_t flung_out_pad(uint16_t facing) { return wram::rom16(0xC5E41Eu + facing); }
inline uint16_t flung_out_sprite(uint16_t facing) { return wram::rom16(0xC5E430u + facing); }
inline uint16_t flung_out_flags(uint16_t facing) { return wram::rom16(0xC5E48Au + facing); }
inline FlungOut flung_out(uint16_t facing) {
    const uint32_t entry = 0xC5E442u + facing * 4u;
    return {wram::rom16(entry), wram::rom16(entry + 2), wram::rom16(entry + 4), wram::rom16(entry + 6)};
}
// ... the teleports: graphics index and the cell one arrives on. The holes' cells by a random even number.
inline uint16_t teleport_gfx(int i) { return wram::rom16(0xC5E881u + i * 2u); }
inline uint16_t teleport_cell(int i) { return wram::rom16(0xC5E8B1u + i * 2u); }
inline uint16_t hole_cell(uint16_t random) { return wram::rom16(0xC5E6C6u + random); }
// ... the speed floor: the speed level each picture stands for (8: it holds the player), and the next picture.
inline uint16_t speed_of_picture(uint16_t picture) {
    uint32_t entry = 0xC5E859;
    while (wram::rom16(entry) != picture) entry += 4;
    return wram::rom16(entry + 2);
}
inline uint16_t speed_floor_picture(uint16_t random) { return wram::rom16(0xC5E871u + random); }
inline uint16_t jumping_sprite(uint16_t facing) { return wram::rom16(0xC5E817u + facing); }
}  // namespace rom

namespace player {
namespace {

namespace addr = wram::addr;
using battle_arena::Door;
using ArenaId = battle_arena::Id;

constexpr uint16_t kFirstNonPlayer = 0x8400, kListEnd = 0xFFFF;
constexpr uint32_t kListTag = 0x1C, kFrameRandom = 0x0400, kPipeRandom = 0x0406;
constexpr uint32_t kBouncesOff = 0x7E5D02;        // it came down on a bomb
constexpr uint32_t kYMask = 0x7E5D3C;
constexpr uint16_t kAnimationOver = 0x0FFF;
constexpr uint16_t kGroup = 0x0F00;               // Kind: 0 = a player
constexpr uint16_t kHurtAnim = 4, kSpecialAnim = 7;          // Anim

constexpr uint16_t kAccelX = 0x24, kAccelXFrac = 0x26, kAccelY = 0x2C, kAccelYFrac = 0x2E;
constexpr uint16_t kBrakesY = 0x0008, kMotionFlags = 0x000F;   // State

// Floor codes of the arenas (`code & TypeMask`).
constexpr uint16_t kPipe = 0x08, kPipeMouth = 0x09, kPipeJunction = 0x0A;
constexpr uint16_t kTrap = 0x0B, kSpring = 0x0C, kSpeedFloor = 0x0F, kTeleport = 0x10, kTunnel = 0x11;
constexpr uint16_t kDirectionLever = 0x12, kSpeedLever = 0x13, kHole = 0x15, kSpikes = 0x16;
constexpr uint16_t kBeltRight = 0x17, kBeltLeft = 0x18, kBeltUp = 0x19, kBeltDown = 0x1A, kFirstCorner = 0x1B, kLastCorner = 0x1E;
// ... and the whole codes the arena asks for once the player has left such a cell.
constexpr uint16_t kTeleportTile = 0x50, kHoleTile = 0x55;

constexpr uint16_t kRow = 0x80, kColumn = 2;
uint16_t floor_type(uint16_t cell) { return wram::cell_item(cell) & tile::TypeMask; }

// How it is moving: an even number, 2 right, 4 left, 8 down, $10 up.
uint16_t step_towards(uint16_t way) {
    switch (way) {
    case thrown::Right: return kColumn;
    case thrown::Left:  return uint16_t(-kColumn);
    case thrown::Down:  return kRow;
    default:            return uint16_t(-kRow);
    }
}


// A player on what an arena does to it: the steps only this file needs.
class OnArenaFloor : public Player {
public:
    explicit OnArenaFloor(const Player &p) : Player(p) {}
    void drop_carried_bomb() const;
    bool lies_about() const;
    bool acts_on_cell() const;
    void use_pipe_mouth() const;
    void climb_into_pipe() const;
    void start_in_pipe() const;
    void run_in_pipe(uint16_t way) const;
    void follow_pipe() const;
    void turn_at_junction() const;
    void leave_pipe() const;
    void travel_pipe() const;
    void enter_tunnel() const;
    void turn_back(bool down) const;
    void use_doors() const;
    void push_door(bool at_wall, uint16_t sprite, battle_arena::Door door) const;
    void go_through_door() const;
    void fling_out() const;
    void use_teleport() const;
    void arrive_at(uint16_t cell) const;
    bool a_bomb_jumps_onto(uint16_t cell) const;
    void step_on_speed_floor() const;
    void leave_speed_floor() const;
    void pull_lever(void (*pull)()) const;
    void fall_into_hole() const;
    void come_out_of_hole() const;
    void step_on_spikes() const;
    void spring_arena_trap() const;
    void ride_belt(uint16_t to) const;
    void ride_belt_corner(uint16_t corner) const;
    void start_jump() const;
    void fly_and_land() const;
    void steer_jump() const;
};
}  // namespace

// ---------------------------------------------------------------------------------------------
// What several of them share

// A bomb held up flies off.
void OnArenaFloor::drop_carried_bomb() const {
    if (u16(off::Status) & status::CarriesBomb) thrown::Thrown::scatter_from(Object(ptr()), wram::u16(kListTag));
}

// Things that lie or roll about take no part; those that are being thrown do.
bool OnArenaFloor::lies_about() const { return ptr() >= kFirstNonPlayer && !(u16(off::Status) & status::BeingThrown); }

// Thrown things come down on some cells like players step on them.
bool OnArenaFloor::acts_on_cell() const {
    if (u16(Object::Kind) & kGroup) return u16(off::Status) & status::BeingThrown;
    return !(u16(off::Status) & (status::Stunned | status::Waits)) && !(u16(off::State) & state::Dying);
}

// ---------------------------------------------------------------------------------------------
// Pipes (arena 1): in at one mouth, along the pipe under the floor, any way at a junction, out at the next mouth.

// C0:4468
void OnArenaFloor::use_pipe_mouth() const {
    constexpr uint32_t kClosingArena = 0x7E5D0E;
    constexpr uint16_t kIsClosing = 0x0001;
    if (ptr() >= kFirstNonPlayer || (u16(off::State) & state::Dying)) return;
    if (!(u16(off::Mode) & mode::InPipe) && (wram::u16(kClosingArena) & kIsClosing)) return;
    if (!(u16(off::Status) & status::OutOfReach)) climb_into_pipe();
    if (u16(off::Status) & status::RunsInPipe) {
        leave_pipe();
        return;
    }
    if (!(u16(off::Status) & status::ClimbedIn)) {
        if (u16(Object::Timer) != kAnimationOver) return;
        u16(off::Status) |= status::ClimbedIn;
    }
    if (!(u16(off::Status) & status::Hidden)) {   // C0:4540
        constexpr uint16_t kHiddenSprite = 2;
        u16(off::Status) |= status::Hidden;
        u16(off::Sprite) = kHiddenSprite;
        restart_animation();
    }
    start_in_pipe();
}

// C0:4599
void OnArenaFloor::climb_into_pipe() const {
    stop_in_cell();
    drop_carried_bomb();
    pose(status::OutOfReach | status::Stunned, kHurtAnim);
    u16(off::Mode) = mode::InPipe;
    u16(off::Sprite) = 0;
    restart_animation();
    sound::play(sound::Effect::PipeEntered);
}

// C0:44E3  From a mouth in the lower half it runs up, from the others down.
void OnArenaFloor::start_in_pipe() const {
    constexpr uint16_t kLowerHalf = 0x0480, kPixelsIn = 8;
    u16(off::Status) |= status::RunsInPipe;
    const bool up = u16(off::Cell) >= kLowerHalf;
    run_in_pipe(up ? thrown::Up : thrown::Down);
    u16(Object::Y) += uint16_t(up ? -kPixelsIn : kPixelsIn);
    Object(ptr()).update_tile();
}

// C0:59F3, 5A0B, 5A26, 5A41
void OnArenaFloor::run_in_pipe(uint16_t way) const {
    constexpr uint16_t kSpeed = 2;
    const bool along_x = way == thrown::Right || way == thrown::Left;
    u16(along_x ? Object::XSpeed : Object::YSpeed) = kSpeed;
    u16(off::Facing) = way;
    const uint16_t sign = way == thrown::Left ? Object::RunsLeft : way == thrown::Up ? Object::RunsUp : uint16_t(0);
    u16(off::State) = (u16(off::State) & ~(Object::RunsLeft | Object::RunsUp)) | sign;
}

// C0:5841  Where the pipe turns a corner, so does the player.
void OnArenaFloor::follow_pipe() const {
    const uint16_t way = u16(off::Facing);
    if (way != thrown::Right && way != thrown::Left && way != thrown::Down && way != thrown::Up) return;
    const uint16_t ahead = floor_type(uint16_t(u16(off::Cell) + step_towards(way)));
    if (ahead == kPipe || ahead == kPipeMouth || ahead == kPipeJunction) return;
    stop_in_cell();
    const uint16_t cell = u16(off::Cell);
    if (way == thrown::Right || way == thrown::Left)
        run_in_pipe(floor_type(uint16_t(cell + kRow)) == kPipe ? thrown::Down : thrown::Up);
    else
        run_in_pipe(floor_type(uint16_t(cell + kColumn)) == kPipe ? thrown::Right : thrown::Left);
}

// C0:5977  At a junction it goes any way but back, once. (The way taken instead of back goes by the facing, not by chance.)
void OnArenaFloor::turn_at_junction() const {
    constexpr uint16_t kRandomMask = 0x1E;
    if (wram::cell_item(u16(off::Cell)) != kPipeJunction) {
        u16(off::Status) &= uint16_t(~status::AtJunction);
        return;
    }
    if (u16(off::Status) & status::AtJunction) return;
    u16(off::Status) |= status::AtJunction;
    stop_in_cell();
    const uint16_t facing = u16(off::Facing);
    uint16_t way = rom::pipe_direction(wram::u16(kPipeRandom) & kRandomMask);
    if (way == rom::way_back(facing)) way = rom::pipe_direction(facing + 2);
    run_in_pipe(way == thrown::Left || way == thrown::Down || way == thrown::Up ? way : uint16_t(thrown::Right));
}

// C0:4386  Up it goes, and comes down beside the mouth: below it, or above if there is no room.
void OnArenaFloor::leave_pipe() const {
    constexpr uint16_t kThrust = 8, kGravity = 0x8000, kShadowSpeedFrac = 0x4000, kLeavingSprite = 4;
    if (u16(off::Status) & status::ThrownUp) return;
    stop_in_cell();
    u16(off::State) |= Object::RunsUp | kBrakesY;
    u16(Object::YSpeed) = kThrust;
    u16(kAccelYFrac) = kGravity;

    const uint16_t below = uint16_t(u16(off::Cell) + kRow);
    const bool upwards = wram::tile(below) & (tile::Solid | tile::Occupied);
    const Object shadow = cast_shadow();
    shadow.stop_x();
    shadow.stop_y();
    shadow.u16(Object::YSpeedFrac) = kShadowSpeedFrac;
    shadow.u16(Object::State) &= uint16_t(~kMotionFlags);
    if (upwards) shadow.u16(Object::State) |= Object::RunsUp;

    u16(off::LandingCell) = upwards ? uint16_t(u16(off::Cell) - kRow) : below;
    u16(off::Facing) = thrown::Down;
    u16(off::Status) = (u16(off::Status) & ~status::ComesDown) | status::ThrownUp;
    u16(off::Sprite) = kLeavingSprite;
    restart_animation();
}

// C0:5763  In the pipe, and in the air after it.
void OnArenaFloor::travel_pipe() const {
    constexpr uint16_t kFall = 0x1000, kFallingSprite = 6;
    if (u16(off::State) & state::Dying) return;
    const uint16_t status = u16(off::Status);
    if (!(status & status::ThrownUp)) {
        if (!(status & status::RunsInPipe)) return;
        follow_pipe();
        turn_at_junction();
        return;
    }
    if (!(status & status::ComesDown)) {
        if (u16(Object::YSpeed)) return;
        u16(off::Status) |= status::ComesDown;
        u16(kAccelYFrac) = kFall;
        u16(off::Sprite) = kFallingSprite;
        restart_animation();
        return;
    }
    if (u16(off::LandingCell) != u16(off::Cell)) return;
    if (u8(off::Tile) == tile::BombTicking) wram::u16(kBouncesOff) = 1;
    stop_in_cell();
    stand_up();
    u16(off::Mode) &= uint16_t(~mode::InPipe);
    if (wram::u16(kBouncesOff)) push_off();
}

// ---------------------------------------------------------------------------------------------
// Tunnels (arena 2): out of the arena at one side, in again at the other

// C0:4DE1, 50E0, 4F64, 4E20, 4EC2
void OnArenaFloor::enter_tunnel() const {
    constexpr uint16_t kLowestRow = 0x00EF, kTopRow = 0x0011, kWalkingSpeed = 2;
    if (lies_about()) return;
    const battle_arena::Tunnel::End *end = battle_arena::Tunnel::at(u16(off::Cell));
    if (!end || (u16(off::Mode) & mode::InTunnel)) return;
    const bool from_top = end->exit > end->mouth;
    if (!battle_arena::Tunnel::is_free(*end)) {
        turn_back(from_top);
        return;
    }
    u16(off::Mode) |= mode::InTunnel;
    battle_arena::Tunnel::enter(*end, ptr());
    u16(Object::Y) = from_top ? kLowestRow : kTopRow;
    if (ptr() >= kFirstNonPlayer) return;
    const uint16_t speed = u16(off::FastY);
    u16(Object::YSpeed) = speed ? speed : kWalkingSpeed;
    u16(Object::YSpeedFrac) = u16(off::FastYFrac);
    u16(off::State) |= Object::RunsUp;
    u16(off::Status) |= status::OutOfReach | status::Stunned;
    u16(off::Pad) = (u16(off::Pad) & ~heading::Any) | (from_top ? heading::Up : heading::Down);
}

// C0:51AE, 5006  It is pushed out of the mouth, pixel by pixel; so is the crowd it is in.
void OnArenaFloor::turn_back(bool down) const {
    constexpr int kPlaces = 6, kInFirst = 4;      // four in the first crowd, two in the second
    constexpr uint16_t kSlot = 0x0FFF;
    uint16_t pixels = 0;
    const uint16_t x = u16(Object::X), y = u16(Object::Y);
    while (stage::Map::tile_under(x, uint16_t(y + (down ? pixels : -pixels))).tile == kTunnel) pixels++;
    const uint16_t shift = uint16_t(down ? pixels : -pixels);

    int place = kPlaces;
    if (ptr() < kFirstNonPlayer && wram::u16(crowd::kContacts))
        for (place = 0; place < kPlaces && wram::u16(crowd::kMembersKept + place * 2) != ptr(); place++) {}
    if (place == kPlaces) {
        const Object o(ptr());
        u16(Object::Y) += shift;
        o.update_cell();
        o.stop_y();
        return;
    }
    const auto move = [&](uint32_t entry) { Object(uint16_t(0x8000 | (wram::u16(entry) & kSlot))).u16(Object::Y) += shift; };
    const uint32_t members = place < kInFirst ? crowd::kMembers : crowd::kSecondPair;
    move(members);
    move(members + 2);
    if (place >= kInFirst) return;
    for (uint32_t entry = members + 4; entry <= members + 6 && wram::u16(entry); entry += 2) move(entry);
}

// ---------------------------------------------------------------------------------------------
// Doors in the walls (arena 4): whoever pushes against one goes through

// C0:5F97
void OnArenaFloor::use_doors() const {
    constexpr uint16_t kTopWall = 0x30, kBottomWall = 0xD0, kLeftWall = 0x20, kRightWall = 0xE0;
    struct Exit { uint16_t held, facing, axis, at, sprite; Door door; };
    static constexpr Exit kExits[] = {
        {heading::Up, thrown::Up, Object::Y, kTopWall, 0x0C, Door::Top},
        {heading::Down, thrown::Down, Object::Y, kBottomWall, 0x08, Door::Bottom},
        {heading::Left, thrown::Left, Object::X, kLeftWall, 0x0A, Door::Left},
        {heading::Right, thrown::Right, Object::X, kRightWall, 0x0E, Door::Right},
    };
    if (ptr() >= kFirstNonPlayer || (u16(off::State) & state::Dying)) return;
    if (u16(off::Mode) & mode::InDoor) {
        go_through_door();
        return;
    }
    if (u16(off::Status) & status::Stunned) return;
    const uint16_t held = u16(off::Pad) & heading::Any;
    if (!held) {
        u8(off::Pushes) = 0;
        return;
    }
    for (const Exit &exit : kExits)
        if ((held & exit.held) && u16(off::Facing) == exit.facing) {
            push_door(u16(exit.axis) == exit.at, exit.sprite, exit.door);
            return;
        }
}

// C0:624D, 620E, 6190, 61CF, 628C
void OnArenaFloor::push_door(bool at_wall, uint16_t sprite, Door door) const {
    constexpr uint8_t kFramesToOpen = 4;
    u8(off::Pushes) = at_wall ? uint8_t(u8(off::Pushes) + 1) : uint8_t(0);
    if (!at_wall || u8(off::Pushes) != kFramesToOpen) return;
    u16(off::Sprite) = sprite;
    u16(off::Mode) |= mode::InDoor;
    drop_carried_bomb();
    pose(status::Stunned, kSpecialAnim);
    restart_animation();
    battle_arena::open(door);
}

// C0:602A  When the door is open it is flung across the arena, until it has come to a stop.
void OnArenaFloor::go_through_door() const {
    if (!(u16(off::Mode) & mode::FlungOut)) {
        if (u16(Object::Timer) != kAnimationOver) return;
        u8(off::Pushes) = 0;
        u16(off::Mode) |= mode::FlungOut;
        fling_out();
    }
    if (u16(Object::XSpeed) | u16(Object::YSpeed)) return;

    const Object o(ptr());                        // C0:606D
    u16(off::State) &= uint16_t(~state::Offstage);
    o.stop_x();
    o.stop_y();
    u16(off::Sprite) = u16(off::Facing);
    u16(off::Anim) = u16(off::AnimFrame);
    u16(off::Status) = 0;
    u16(off::Mode) = 0;
    u16(off::Ctrl) = (u16(off::Ctrl) | ctrl::NewAnimation) & ctrl::Mask;
}

// C0:60CA, 6122
void OnArenaFloor::fling_out() const {
    const uint16_t way = u16(off::Facing);
    pose(status::Stunned, kSpecialAnim);
    restart_animation();
    u16(off::Pad) = rom::flung_out_pad(way);
    u16(off::Sprite) = rom::flung_out_sprite(way);
    const rom::FlungOut flight = rom::flung_out(way);
    u16(Object::XSpeedFrac) = 0;
    u16(Object::YSpeedFrac) = 0;
    u16(Object::XSpeed) = flight.speed_x;
    u16(kAccelXFrac) = flight.brake_x;
    u16(Object::YSpeed) = flight.speed_y;
    u16(kAccelYFrac) = flight.brake_y;
    u16(off::State) = (u16(off::State) & ~kMotionFlags) | rom::flung_out_flags(way) | state::Offstage;
    u16(off::Facing) = rom::flung_out_facing(way);
}

// ---------------------------------------------------------------------------------------------
// Cells that do something

// C0:4D33  A teleport takes it to another one with the same picture.
void OnArenaFloor::use_teleport() const {
    constexpr int kTeleports = 4;
    if (u16(off::Flags) & flag::Teleported) return;
    if (!acts_on_cell()) return;
    const uint16_t here = u16(off::Pos), picture = wram::tile_gfx(here);
    for (int i = 0; i < kTeleports; i++) {
        const uint16_t there = rom::teleport_gfx(i);
        if (wram::tile_gfx_saved(there) != picture || there == here) continue;
        arrive_at(rom::teleport_cell(i));
        return;
    }
}

// C0:4D98
void OnArenaFloor::arrive_at(uint16_t cell) const {
    constexpr uint32_t kLastStep = 0x52;          // (also the step of the last kick, which bombs on the move read)
    if (wram::tile(cell) == tile::BombTicking) return;
    wram::u16(kLastStep) = cell;
    if (a_bomb_jumps_onto(cell)) return;
    const stage::CellCentre at = stage::Map::centre(cell);
    u16(Object::X) = at.x;
    u16(Object::Y) = at.y & wram::u16(kYMask);
    Object(ptr()).update_tile();
    u16(off::Flags) |= flag::Teleported;
}

// C1:0456  A jumping bomb has reached `cell`.
bool OnArenaFloor::a_bomb_jumps_onto(uint16_t cell) const {
    constexpr uint32_t kFirstOther = 4 * 2;
    constexpr uint16_t kGrabbable = 0x0100;       // Kind
    constexpr uint8_t kJumps = 8;                 // the sort of bomb
    for (uint32_t i = addr::ObjectList + kFirstOther; wram::u16(i) != kListEnd; i += 2) {
        const Object o(wram::u16(i));
        if (o.ptr() == ptr() || !(o.u16(Object::State) & state::Live)) continue;
        if (!(o.u16(Object::Kind) & kGrabbable) || o.u8(off::LastBombKind) != kJumps) continue;
        if (o.u16(Object::Cell) == cell) return true;
    }
    return false;
}

// C0:4C66  The picture on the cell gives it a speed, or holds it; then the cell shows another one.
void OnArenaFloor::step_on_speed_floor() const {
    constexpr uint16_t kHolds = 8, kFramesHeld = 0x80, kPlainPicture = 0x1C4A, kPictureMask = 0x0E;
    if (u16(off::Ctrl) & ctrl::OnSpeedFloor) return;
    if (!acts_on_cell()) return;
    u16(off::Ctrl) |= ctrl::OnSpeedFloor;
    const uint16_t gfx = u16(off::Pos);
    if (!(u16(Object::Kind) & kGroup)) {
        const uint16_t speed = rom::speed_of_picture(wram::tile_gfx(gfx));
        if (speed == kHolds) {
            u16(off::Ctrl) |= ctrl::HeldByFloor;
            u16(off::HeldFrames) = kFramesHeld;
            u16(Object::Timer) = kFramesHeld;
        } else {
            u8(off::Level) = uint8_t(speed);
            u8(off::OwnLevel) = uint8_t(speed);
            apply_input();
        }
    }
    if (wram::tile_gfx(gfx) == kPlainPicture) return;
    const uint16_t next = rom::speed_floor_picture(wram::u16(kFrameRandom) & kPictureMask);
    wram::tile_gfx(gfx) = next;
    wram::tile_gfx_saved(gfx) = next;
}

// C0:6321
void OnArenaFloor::leave_speed_floor() const {
    if (wram::tile(u16(off::Cell)) != kSpeedFloor) {
        u16(off::Ctrl) &= uint16_t(~(ctrl::OnSpeedFloor | ctrl::HeldByFloor));
        return;
    }
    if (!(u16(off::Ctrl) & ctrl::HeldByFloor)) return;
    u16(off::Status) |= status::Stunned;
    if (u16(off::HeldFrames) > 1) {
        --u16(off::HeldFrames);
        return;
    }
    u16(off::Ctrl) &= uint16_t(~ctrl::HeldByFloor);
    if (!(u16(off::Status) & status::Waits)) u16(off::Status) &= uint16_t(~status::Stunned);
}

// C0:5288, 52B6  Whoever steps on a lever pulls it, once.
void OnArenaFloor::pull_lever(void (*pull)()) const {
    if ((u16(off::Mode) & mode::OnLever) || lies_about()) return;
    u16(off::Mode) |= mode::OnLever;
    pull();
}

// C0:52E5  Into a hole; it comes out of another one.
void OnArenaFloor::fall_into_hole() const {
    constexpr uint16_t kFallingSprite = 0x18;
    if (ptr() >= kFirstNonPlayer || (u16(off::State) & state::Dying)) return;
    if (u16(off::Mode) & (mode::InHole | mode::HitBySpikes | mode::Jumps)) return;
    u16(off::Mode) |= mode::InHole;
    stop_in_cell();
    drop_carried_bomb();
    pose(status::Stunned, kSpecialAnim);
    u16(off::Sprite) = kFallingSprite;
    restart_animation();
    sound::play(sound::Effect::FallsIntoHole);
}

// C0:6567, 65A4
void OnArenaFloor::come_out_of_hole() const {
    constexpr uint16_t kIsDown = 0x00FF, kRandomMask = 0x06;
    if (ptr() >= kFirstNonPlayer || (u16(off::State) & state::Dying)) return;
    const uint16_t tile = wram::tile(u16(off::Cell));
    if (tile != kHoleTile) u16(off::Mode) &= uint16_t(~(mode::InHole | mode::OutOfHole));
    if (tile == tile::Empty) u16(off::Mode) &= uint16_t(~mode::HitBySpikes);

    if (!(u16(off::Mode) & mode::InHole) || (u16(off::Mode) & mode::OutOfHole)) return;
    if (u16(Object::Timer) != kIsDown) return;
    u16(Object::Timer) = 1;
    const uint16_t random = wram::u16(kFrameRandom) & kRandomMask;
    uint16_t cell = rom::hole_cell(random);
    if (cell == u16(off::Cell)) cell = rom::hole_cell(random + 2);
    u16(off::Cell) = cell;
    stop_in_cell();
    u16(off::Mode) |= mode::OutOfHole;
}

// C0:538B
void OnArenaFloor::step_on_spikes() const {
    if (ptr() >= kFirstNonPlayer || (u16(off::State) & state::Dying)) return;
    if (u16(off::Mode) & (mode::HitBySpikes | mode::Jumps)) return;
    u16(off::Mode) |= mode::HitBySpikes;
    drop_carried_bomb();
    knock_down();
}

// C0:4623  A trap opens, and it is knocked down.
void OnArenaFloor::spring_arena_trap() const {
    constexpr uint16_t kPlainFloorPicture = 0x1808;
    if (ptr() >= kFirstNonPlayer || (u16(off::Status) & status::Stunned)) return;
    stop_in_cell();
    drop_carried_bomb();
    knock_down();
    const uint16_t cell = u16(off::Cell), gfx = u16(off::Pos);
    wram::tile_gfx_saved(gfx) = kPlainFloorPicture;
    wram::cell_item(cell) = tile::Empty;
    blocks::DissolvingBlock::start_trap(cell, gfx, u16(Object::X), number());
}

// ---------------------------------------------------------------------------------------------
// Belts (arena 9)

// C0:53E1, 5461, 54E1, 5561  Players, and bombs that ride along.
void OnArenaFloor::ride_belt(uint16_t to) const {
    constexpr uint16_t kBomb = 0x0100;            // Kind
    if (ptr() >= kFirstNonPlayer && (u16(Object::Kind) != kBomb || !(u16(off::Mode) & mode::RidesBelt))) return;
    be_pulled(to);
}

// C0:55E1, 5639, 5691, 56E9  At a corner a player is pulled the new way at once, a bomb once it is in the middle.
void OnArenaFloor::ride_belt_corner(uint16_t corner) const {
    constexpr uint16_t kUpperBelt = 0x50, kRightBelt = 0xC0, kLowerBelt = 0xB0, kLeftBelt = 0x40;
    constexpr uint16_t kReversed = 0x0002;        // ConveyorMode
    struct Corner { uint16_t onward, reversed; };
    static constexpr Corner kCorners[] = {
        {heading::Down, heading::Right}, {heading::Left, heading::Down}, {heading::Right, heading::Up}, {heading::Up, heading::Left}};
    const Corner &turn = kCorners[corner - kFirstCorner];
    const uint16_t to = wram::u16(addr::ConveyorMode) & kReversed ? turn.reversed : turn.onward;
    if (ptr() >= kFirstNonPlayer) {
        if (!(u16(off::Mode) & mode::RidesBelt)) return;
        const auto keep_on = [](wram::Ref<uint16_t> at, uint16_t belt, bool from_below) {
            if (from_below ? at > belt : at < belt) return false;
            at = belt;
            return true;
        };
        bool there = false;
        switch (to) {
        case heading::Right: there = keep_on(u16(Object::Y), kUpperBelt, true); break;
        case heading::Down:  there = keep_on(u16(Object::X), kRightBelt, false); break;
        case heading::Left:  there = keep_on(u16(Object::Y), kLowerBelt, false); break;
        default:             there = keep_on(u16(Object::X), kLeftBelt, true); break;
        }
        if (!there) return;
    }
    ride_belt(to);
}

// ---------------------------------------------------------------------------------------------
// The jump (the arena where everybody jumps, or everywhere if the battle was set up that way)

// C0:65F1
void Player::jump() const {
    const OnArenaFloor self(*this);
    constexpr uint32_t kJumpingBattle = 0x001C6E;
    const ArenaId arena = battle_arena::current();
    const bool allowed = wram::u16(kJumpingBattle) ? arena != ArenaId::Tunnels && arena != ArenaId::Pipes : arena == ArenaId::Jumping;
    if (!allowed) return;
    self.start_jump();
    self.fly_and_land();
}

// C0:6616, 68B6, 6852
void OnArenaFloor::start_jump() const {
    constexpr uint16_t kJumpButton = 0x4000, kThrust = 4, kGravity = 0x4000;
    if (u16(off::Status) & status::Stunned) return;
    if (!(u16(off::Pad) & kJumpButton)) {
        u16(off::Ctrl) &= uint16_t(~ctrl::JumpHeld);
        return;
    }
    if (u16(off::Ctrl) & ctrl::JumpHeld) return;
    u16(off::Ctrl) |= ctrl::JumpHeld;
    u16(off::LastTurns) = u16(off::Pad);

    drop_carried_bomb();
    pose(status::OutOfReach | status::Stunned, kSpecialAnim);
    u16(off::Mode) |= mode::Jumps;
    u16(off::Sprite) = rom::jumping_sprite(u16(off::Facing));
    restart_animation();

    u16(Object::YSpeed) = kThrust;
    u16(kAccelYFrac) = kGravity;
    u16(off::State) |= Object::RunsUp | kBrakesY;
    u16(Object::XSpeed) = 0;
    u16(Object::XSpeedFrac) = 0;
    u16(off::JumpsFrom) = u16(Object::Y) & 0x00FF;
    const Object shadow = cast_shadow();
    shadow.stop_x();
    shadow.stop_y();
}

// C0:6658, 6819
void OnArenaFloor::fly_and_land() const {
    if ((u16(off::State) & state::Dying) || !(u16(off::Mode) & mode::Jumps)) return;
    steer_jump();
    if (!(u16(off::Mode) & mode::JumpFalls)) {
        if (u16(Object::YSpeed)) return;
        u16(off::Mode) |= mode::JumpFalls;
    }
    wram::u16(kBouncesOff) = 0;
    if (uint8_t(u16(Object::Y)) < u8(off::JumpsFrom)) return;
    if (u8(off::Tile) == tile::BombTicking) wram::u16(kBouncesOff) = 1;

    constexpr uint16_t kPlanMask = 0x3FFF;
    u16(off::Mode) &= uint16_t(~(mode::Jumps | mode::JumpFalls | mode::JumpSteered));
    u16(Object::Y) = u16(off::JumpsFrom);
    stand_up();
    const Object o(ptr());
    o.stop_x();
    o.stop_y();
    o.update_tile();
    u16(off::Plan) &= kPlanMask;
    if (wram::u16(kBouncesOff)) push_off();
}

// C0:66F5, 67C3  Once a direction is held it goes that way, to the end of the jump.
void OnArenaFloor::steer_jump() const {
    constexpr uint16_t kHalf = 0x8000;
    if (!(u16(off::Mode) & mode::JumpSteered)) {
        const uint16_t held = wanted_direction();
        if (!held) return;
        u16(off::Mode) |= mode::JumpSteered;
        const uint16_t way = held & heading::Right ? thrown::Right : held & heading::Left ? thrown::Left : held & heading::Down ? thrown::Down : thrown::Up;
        u16(off::SentTo) = way;
        u16(off::Facing) = way;
        u16(off::Sprite) = rom::jumping_sprite(way);
        restart_animation();
    }
    const Object shadow(u16(off::Shadow));
    const uint16_t way = u16(off::SentTo);
    if (way & (thrown::Right | thrown::Left)) {
        for (const Object &o : {Object(ptr()), shadow}) {
            o.u16(Object::State) &= uint16_t(~Object::RunsLeft);
            if (!(way & thrown::Right)) o.u16(Object::State) |= Object::RunsLeft;
            o.u16(Object::XSpeed) = 0;
            o.u16(Object::XSpeedFrac) = kHalf;
        }
        return;
    }
    if (wram::u16(addr::NmiFrames) & 1) return;
    const int pixel = way & thrown::Down ? 1 : -1;
    u8(off::JumpsFrom) = uint8_t(u8(off::JumpsFrom) + pixel);
    shadow.u16(Object::Y) += uint16_t(pixel);
}

// ---------------------------------------------------------------------------------------------

// C0:4337
void Player::feel_arena_floor() const {
    const OnArenaFloor self(*this);
    const uint16_t cell = u16(off::Cell), on_floor = floor_type(cell);
    if (on_floor == kPipeMouth) return self.use_pipe_mouth();
    if (on_floor == kTunnel) return self.enter_tunnel();
    const uint16_t type = wram::tile(cell) & tile::TypeMask;
    switch (type) {
    case kPipeMouth:      self.use_pipe_mouth(); break;
    case kTrap:           self.spring_arena_trap(); break;
    case kSpring:         stand_on_spring(); break;
    case kSpeedFloor:     self.step_on_speed_floor(); break;
    case kTeleport:       self.use_teleport(); break;
    case kTunnel:         self.enter_tunnel(); break;
    case kDirectionLever: self.pull_lever(battle_arena::reverse_belts); break;
    case kSpeedLever:     self.pull_lever(battle_arena::switch_belt_speed); break;
    case kHole:           self.fall_into_hole(); break;
    case kSpikes:         self.step_on_spikes(); break;
    case kBeltRight:      self.ride_belt(heading::Right); break;
    case kBeltLeft:       self.ride_belt(heading::Left); break;
    case kBeltUp:         self.ride_belt(heading::Up); break;
    case kBeltDown:       self.ride_belt(heading::Down); break;
    default:
        if (type >= kFirstCorner && type <= kLastCorner) self.ride_belt_corner(type);
        break;
    }
}

// C0:5741
void Player::go_on_in_arena() const {
    const OnArenaFloor self(*this);
    switch (battle_arena::current()) {
    case ArenaId::Pipes:      self.travel_pipe(); break;
    case ArenaId::Tunnels:    // C0:5A59
        if (wram::tile(u16(off::Cell)) != kTunnel) u16(off::Mode) &= uint16_t(~mode::InTunnel);
        break;
    case ArenaId::Springs:    fly_off_spring(); break;
    case ArenaId::Doors:      self.use_doors(); break;
    case ArenaId::PowerSpots: battle_arena::change_glow(); break;
    case ArenaId::Teleports:  // C0:6307
        if (wram::tile(u16(off::Cell)) != kTeleportTile) u16(off::Flags) &= uint16_t(~flag::Teleported);
        break;
    case ArenaId::SpeedFloor: self.leave_speed_floor(); break;
    case ArenaId::Belts:      mind_the_belts(); break;
    case ArenaId::Holes:      self.come_out_of_hole(); break;
    default: break;
    }
}

}  // namespace player

// ---- hook adapters: the battle's update loop has the object in [$6A] ----

namespace {
player::Player current() { return player::Player(wram::u16(0x6A)); }
void leave() {
    dead_scratch_poison(DEAD_PLAYER_ARENA);
    SetM8(0);
    Ret_RTL();
}
}  // namespace

extern "C" void Player_FeelArenaFloor(void) { current().feel_arena_floor(); leave(); }   // C0:4337
extern "C" void Player_Jump(void) { current().jump(); leave(); }                         // C0:65F1
extern "C" void Player_GoOnInArena(void) { current().go_on_in_arena(); leave(); }        // C0:5741
