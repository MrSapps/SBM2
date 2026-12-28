#include <algorithm>
#include <iterator>
// What a battle arena does to the things on its floor (player.hpp): pipes that run under the arena, tunnels,
// doors in the walls, teleports, floor that changes the speed, holes, belts round corners; and the jump.
// The update loop hands these every live object: a bomb or an item on the move takes part in some of it.
#include "battle_arena.hpp"
#include "crowd.hpp"
#include "blocks.hpp"
#include "object_list.hpp"
#include "objects.hpp"
#include "player.hpp"
#include "cells.hpp"
#include "sound.hpp"
#include "stage.hpp"
#include "thrown.hpp"
#include "tiles.hpp"
#include "shared_constants.hpp"
#include "data.hpp"

// The tables that only this file reads.
namespace tables {
// The arenas: the way a pipe's junction sends a player by a random even number, and the way it came from by
// the one it faces (2 right, 4 left, 8 down, 0x10 up; so everywhere here).
inline uint16_t pipe_direction(uint16_t random) { return data::words(data::Name::PlayerArenaPipeDirection)[random / 2]; }
inline uint16_t way_back(uint16_t facing) { return data::words(data::Name::PlayerArenaWayBack)[facing / 2]; }
// ... how a door flings it out: the pad it seems to hold, its pictures, its speeds and brakes, their signs and
// the way it faces then.
struct FlungOut { uint16_t speed_x, brake_x, speed_y, brake_y; };
inline uint16_t flung_out_facing(uint16_t facing) { return data::words(data::Name::PlayerArenaFlungOutFacing)[facing / 2]; }
inline uint16_t flung_out_pad(uint16_t facing) { return data::words(data::Name::FlungOutPads)[facing / 2]; }
inline uint16_t flung_out_sprite(uint16_t facing) { return data::words(data::Name::PlayerArenaFlungOutSprite)[facing / 2]; }
inline uint16_t flung_out_flags(uint16_t facing) { return data::words(data::Name::PlayerArenaFlungOutFlags)[facing / 2]; }
inline FlungOut flung_out(uint16_t facing) {
    const data::Words of = data::words(data::Name::FlungOutSpeeds);
    const uint32_t n = 2u * facing;
    return {of[n], of[n + 1], of[n + 2], of[n + 3]};
}
// ... the teleports: graphics index and the cell one arrives on. The holes' cells by a random even number.
inline uint16_t teleport_gfx(int i) { return data::words(data::Name::PlayerArenaTeleportGfx)[i]; }
inline uint16_t teleport_cell(int i) { return data::words(data::Name::PlayerArenaTeleportCell)[i]; }
inline uint16_t hole_cell(uint16_t random) { return data::words(data::Name::PlayerArenaHoleCell)[random / 2]; }
// ... the speed floor: the speed level each picture stands for (8: it holds the player), and the next picture.
inline uint16_t speed_of_picture(uint16_t picture) {
    const data::Pairs pictures = data::pairs(data::Name::SpeedFloorPictures);
    uint32_t n = 0;
    while (pictures[n].x != picture) n++;
    return pictures[n].y;
}
inline uint16_t speed_floor_picture(uint16_t random) { return data::words(data::Name::PlayerArenaSpeedFloorPicture)[random / 2]; }
inline uint16_t jumping_sprite(uint16_t facing) { return data::words(data::Name::PlayerArenaJumpingSprite)[facing / 2]; }
}  // namespace tables

namespace player {
namespace {

using battle_arena::Door;
using ArenaId = battle_arena::Id;

constexpr uint16_t kGroup = 0x0F00;               // Kind: 0 = a player
constexpr uint16_t kHurtAnim = 4, kSpecialAnim = 7;          // Anim

constexpr uint16_t kBrakesY = 0x0008, kMotionFlags = 0x000F;   // State

// Floor codes of the arenas (`code & TypeMask`).
constexpr uint16_t kPipe = 0x08, kPipeMouth = 0x09, kPipeJunction = 0x0A;
constexpr uint16_t kTrap = 0x0B, kSpring = 0x0C, kSpeedFloor = 0x0F, kTeleport = 0x10, kTunnel = 0x11;
constexpr uint16_t kDirectionLever = 0x12, kSpeedLever = 0x13, kHole = 0x15, kSpikes = 0x16;
constexpr uint16_t kFirstCorner = 0x1B, kLastCorner = 0x1E;
// ... and the whole codes the arena asks for once the player has left such a cell.
constexpr uint16_t kTeleportTile = 0x50, kHoleTile = 0x55;

constexpr uint16_t kRow = 0x80, kColumn = 2;
uint16_t floor_type(uint16_t cell) { return cells::under(cell) & tile::TypeMask; }

// How it is moving: an even number, 2 right, 4 left, 8 down, 0x10 up.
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
    if (r_->status & status::CarriesBomb) thrown::Thrown::scatter_from(Object(ptr()));
}

// Things that lie or roll about take no part; those that are being thrown do.
bool OnArenaFloor::lies_about() const { return ptr() >= kFirstNonPlayer && !(r_->status & status::BeingThrown); }

// Thrown things come down on some cells like players step on them.
bool OnArenaFloor::acts_on_cell() const {
    if (r_->kind & kGroup) return r_->status & status::BeingThrown;
    return !(r_->status & (status::Stunned | status::Waits)) && !(r_->state & state::Dying);
}

// ---------------------------------------------------------------------------------------------
// Pipes (arena 1): in at one mouth, along the pipe under the floor, any way at a junction, out at the next mouth.

void OnArenaFloor::use_pipe_mouth() const {
    constexpr uint16_t kIsClosing = 0x0001;
    if (ptr() >= kFirstNonPlayer || (r_->state & state::Dying)) return;
    if (!(r_->mode & mode::InPipe) && (g_state->blocks.state & kIsClosing)) return;
    if (!(r_->status & status::OutOfReach)) climb_into_pipe();
    if (r_->status & status::RunsInPipe) {
        leave_pipe();
        return;
    }
    if (!(r_->status & status::ClimbedIn)) {
        if (r_->timer != kAnimationOver) return;
        r_->status |= status::ClimbedIn;
    }
    if (!(r_->status & status::Hidden)) {
        constexpr uint16_t kHiddenSprite = 2;
        r_->status |= status::Hidden;
        r_->animation_set = kHiddenSprite;
        restart_animation();
    }
    start_in_pipe();
}

void OnArenaFloor::climb_into_pipe() const {
    stop_in_cell();
    drop_carried_bomb();
    pose(status::OutOfReach | status::Stunned, kHurtAnim);
    r_->mode = mode::InPipe;
    r_->animation_set = 0;
    restart_animation();
    sound::play(sound::Effect::PipeEntered);
}

// From a mouth in the lower half it runs up, from the others down.
void OnArenaFloor::start_in_pipe() const {
    constexpr uint16_t kLowerHalf = 0x0480, kPixelsIn = 8;
    r_->status |= status::RunsInPipe;
    const bool up = r_->cell >= kLowerHalf;
    run_in_pipe(up ? thrown::Up : thrown::Down);
    r_->y += uint16_t(up ? -kPixelsIn : kPixelsIn);
    Object(ptr()).update_tile();
}

void OnArenaFloor::run_in_pipe(uint16_t way) const {
    constexpr uint16_t kSpeed = 2;
    const bool along_x = way == thrown::Right || way == thrown::Left;
    r_->*(along_x ? &ObjectRecord::x_speed : &ObjectRecord::y_speed) = kSpeed;
    r_->facing = way;
    const uint16_t sign = way == thrown::Left ? Object::RunsLeft : way == thrown::Up ? Object::RunsUp : uint16_t(0);
    r_->state = (r_->state & ~(Object::RunsLeft | Object::RunsUp)) | sign;
}

// Where the pipe turns a corner, so does the player.
void OnArenaFloor::follow_pipe() const {
    const uint16_t way = r_->facing;
    if (way != thrown::Right && way != thrown::Left && way != thrown::Down && way != thrown::Up) return;
    const uint16_t ahead = floor_type(uint16_t(r_->cell + step_towards(way)));
    if (ahead == kPipe || ahead == kPipeMouth || ahead == kPipeJunction) return;
    stop_in_cell();
    const uint16_t cell = r_->cell;
    if (way == thrown::Right || way == thrown::Left)
        run_in_pipe(floor_type(uint16_t(cell + kRow)) == kPipe ? thrown::Down : thrown::Up);
    else
        run_in_pipe(floor_type(uint16_t(cell + kColumn)) == kPipe ? thrown::Right : thrown::Left);
}

// At a junction it goes any way but back, once. (The way taken instead of back goes by the facing, not by chance.)
void OnArenaFloor::turn_at_junction() const {
    constexpr uint16_t kRandomMask = 0x1E;
    if (cells::under(r_->cell) != kPipeJunction) {
        r_->status &= uint16_t(~status::AtJunction);
        return;
    }
    if (r_->status & status::AtJunction) return;
    r_->status |= status::AtJunction;
    stop_in_cell();
    const uint16_t facing = r_->facing;
    uint16_t way = tables::pipe_direction(g_state->random.numbers[3] & kRandomMask);
    if (way == tables::way_back(facing)) way = tables::pipe_direction(facing + 2);
    run_in_pipe(way == thrown::Left || way == thrown::Down || way == thrown::Up ? way : uint16_t(thrown::Right));
}

// Up it goes, and comes down beside the mouth: below it, or above if there is no room.
void OnArenaFloor::leave_pipe() const {
    constexpr uint16_t kThrust = 8, kGravity = 0x8000, kShadowSpeedFrac = 0x4000, kLeavingSprite = 4;
    if (r_->status & status::ThrownUp) return;
    stop_in_cell();
    r_->state |= Object::RunsUp | kBrakesY;
    r_->y_speed = kThrust;
    r_->y_acceleration_fraction = kGravity;

    const uint16_t below = uint16_t(r_->cell + kRow);
    const bool upwards = cells::tile(below) & (tile::Solid | tile::Occupied);
    const Object shadow = cast_shadow();
    shadow.stop_x();
    shadow.stop_y();
    shadow->y_speed_fraction = kShadowSpeedFrac;
    shadow->state &= uint16_t(~kMotionFlags);
    if (upwards) shadow->state |= Object::RunsUp;

    r_->arrival_cell = upwards ? uint16_t(r_->cell - kRow) : below;
    r_->facing = thrown::Down;
    r_->status = (r_->status & ~status::ComesDown) | status::ThrownUp;
    r_->animation_set = kLeavingSprite;
    restart_animation();
}

// In the pipe, and in the air after it.
void OnArenaFloor::travel_pipe() const {
    constexpr uint16_t kFall = 0x1000, kFallingSprite = 6;
    if (r_->state & state::Dying) return;
    const uint16_t status = r_->status;
    if (!(status & status::ThrownUp)) {
        if (!(status & status::RunsInPipe)) return;
        follow_pipe();
        turn_at_junction();
        return;
    }
    if (!(status & status::ComesDown)) {
        if (r_->y_speed) return;
        r_->status |= status::ComesDown;
        r_->y_acceleration_fraction = kFall;
        r_->animation_set = kFallingSprite;
        restart_animation();
        return;
    }
    if (r_->arrival_cell != r_->cell) return;
    if (r_->tile == tile::BombTicking) g_state->arena.bounces_off = 1;
    stop_in_cell();
    stand_up();
    r_->mode &= uint16_t(~mode::InPipe);
    if (g_state->arena.bounces_off) push_off();
}

// ---------------------------------------------------------------------------------------------
// Tunnels (arena 2): out of the arena at one side, in again at the other

void OnArenaFloor::enter_tunnel() const {
    constexpr uint16_t kLowestRow = 0x00EF, kTopRow = 0x0011, kWalkingSpeed = 2;
    if (lies_about()) return;
    const battle_arena::Tunnel::End *end = battle_arena::Tunnel::at(r_->cell);
    if (!end || (r_->mode & mode::InTunnel)) return;
    const bool from_top = end->exit > end->mouth;
    if (!battle_arena::Tunnel::is_free(*end)) {
        turn_back(from_top);
        return;
    }
    r_->mode |= mode::InTunnel;
    battle_arena::Tunnel::enter(*end, ptr());
    r_->y = from_top ? kLowestRow : kTopRow;
    if (ptr() >= kFirstNonPlayer) return;
    const uint16_t speed = r_->y_fast;
    r_->y_speed = speed ? speed : kWalkingSpeed;
    r_->y_speed_fraction = r_->y_fast_fraction;
    r_->state |= Object::RunsUp;
    r_->status |= status::OutOfReach | status::Stunned;
    r_->pad = (r_->pad & ~heading::Any) | (from_top ? heading::Up : heading::Down);
}

// It is pushed out of the mouth, pixel by pixel; so is the crowd it is in.
void OnArenaFloor::turn_back(bool down) const {
    constexpr uint16_t kSlot = 0x0FFF;
    uint16_t pixels = 0;
    const uint16_t x = r_->x, y = r_->y;
    while (stage::Map::tile_under(x, uint16_t(y + (down ? pixels : -pixels))).tile == kTunnel) pixels++;
    const uint16_t shift = uint16_t(down ? pixels : -pixels);

    const auto &before = g_state->battle.crowds_kept;
    const auto is_in = [&](const uint16_t (&crowd)[kMostPlayers]) { return std::find(std::begin(crowd), std::end(crowd), ptr()) != std::end(crowd); };
    const bool touches = ptr() < kFirstNonPlayer && g_state->battle.contacts;
    const bool in_first = touches && is_in(before[0]), in_second = touches && !in_first && is_in(before[1]);
    if (!in_first && !in_second) {
        const Object o(ptr());
        r_->y += shift;
        o.update_cell();
        o.stop_y();
        return;
    }
    const auto move = [&](uint16_t member) { Object(uint16_t(0x8000 | (member & kSlot)))->y += shift; };
    const auto &members = g_state->battle.crowds[in_second];
    move(members[0]);
    move(members[1]);
    if (in_second) return;
    for (int i = 2; i < kMostPlayers && members[i]; i++) move(members[i]);
}

// ---------------------------------------------------------------------------------------------
// Doors in the walls (arena 4): whoever pushes against one goes through

void OnArenaFloor::use_doors() const {
    constexpr uint16_t kTopWall = 0x30, kBottomWall = 0xD0, kLeftWall = 0x20, kRightWall = 0xE0;
    struct Exit { uint16_t held, facing; ObjectRecord::Word axis; uint16_t at, sprite; Door door; };
    static constexpr Exit kExits[] = {
        {heading::Up, thrown::Up, &ObjectRecord::y, kTopWall, 0x0C, Door::Top},
        {heading::Down, thrown::Down, &ObjectRecord::y, kBottomWall, 0x08, Door::Bottom},
        {heading::Left, thrown::Left, &ObjectRecord::x, kLeftWall, 0x0A, Door::Left},
        {heading::Right, thrown::Right, &ObjectRecord::x, kRightWall, 0x0E, Door::Right},
    };
    if (ptr() >= kFirstNonPlayer || (r_->state & state::Dying)) return;
    if (r_->mode & mode::InDoor) {
        go_through_door();
        return;
    }
    if (r_->status & status::Stunned) return;
    const uint16_t held = r_->pad & heading::Any;
    if (!held) {
        r_->pushes = 0;
        return;
    }
    for (const Exit &exit : kExits)
        if ((held & exit.held) && r_->facing == exit.facing) {
            push_door(r_->*exit.axis == exit.at, exit.sprite, exit.door);
            return;
        }
}

void OnArenaFloor::push_door(bool at_wall, uint16_t sprite, Door door) const {
    constexpr uint8_t kFramesToOpen = 4;
    r_->pushes = at_wall ? uint8_t(r_->pushes + 1) : uint8_t(0);
    if (!at_wall || r_->pushes != kFramesToOpen) return;
    r_->animation_set = sprite;
    r_->mode |= mode::InDoor;
    drop_carried_bomb();
    pose(status::Stunned, kSpecialAnim);
    restart_animation();
    battle_arena::open(door);
}

// When the door is open it is flung across the arena, until it has come to a stop.
void OnArenaFloor::go_through_door() const {
    if (!(r_->mode & mode::FlungOut)) {
        if (r_->timer != kAnimationOver) return;
        r_->pushes = 0;
        r_->mode |= mode::FlungOut;
        fling_out();
    }
    if (r_->x_speed | r_->y_speed) return;

    const Object o(ptr());
    r_->state &= uint16_t(~state::Offstage);
    o.stop_x();
    o.stop_y();
    r_->animation_set = r_->facing;
    r_->animation = r_->animation_frame;
    r_->status = 0;
    r_->mode = 0;
    r_->control = (r_->control | ctrl::NewAnimation) & ctrl::Mask;
}

void OnArenaFloor::fling_out() const {
    const uint16_t way = r_->facing;
    pose(status::Stunned, kSpecialAnim);
    restart_animation();
    r_->pad = tables::flung_out_pad(way);
    r_->animation_set = tables::flung_out_sprite(way);
    const tables::FlungOut flight = tables::flung_out(way);
    r_->x_speed_fraction = 0;
    r_->y_speed_fraction = 0;
    r_->x_speed = flight.speed_x;
    r_->x_acceleration_fraction = flight.brake_x;
    r_->y_speed = flight.speed_y;
    r_->y_acceleration_fraction = flight.brake_y;
    r_->state = (r_->state & ~kMotionFlags) | tables::flung_out_flags(way) | state::Offstage;
    r_->facing = tables::flung_out_facing(way);
}

// ---------------------------------------------------------------------------------------------
// Cells that do something

// A teleport takes it to another one with the same picture.
void OnArenaFloor::use_teleport() const {
    constexpr int kTeleports = 4;
    if (r_->flags & flag::Teleported) return;
    if (!acts_on_cell()) return;
    const uint16_t here = r_->place, picture = cells::picture(here);
    for (int i = 0; i < kTeleports; i++) {
        const uint16_t there = tables::teleport_gfx(i);
        if (cells::first_picture(there) != picture || there == here) continue;
        arrive_at(tables::teleport_cell(i));
        return;
    }
}

void OnArenaFloor::arrive_at(uint16_t cell) const {
    if (cells::tile(cell) == tile::BombTicking) return;
    g_state->objects.last_step = cell;
    if (a_bomb_jumps_onto(cell)) return;
    const stage::CellCentre at = stage::Map::centre(cell);
    r_->x = at.x;
    r_->y = at.y & g_state->stage.y_mask;
    Object(ptr()).update_tile();
    r_->flags |= flag::Teleported;
}

// A jumping bomb has reached `cell`.
bool OnArenaFloor::a_bomb_jumps_onto(uint16_t cell) const {
    constexpr uint16_t kGrabbable = 0x0100;       // Kind
    constexpr uint8_t kJumps = 8;                 // the sort of bomb
    for (const Object &o : object_list::from(kPlayers)) {
        if (o.ptr() == ptr() || !(o->state & state::Live)) continue;
        if (!(o->kind & kGrabbable) || o->bomb_kind != kJumps) continue;
        if (o->cell == cell) return true;
    }
    return false;
}

// The picture on the cell gives it a speed, or holds it; then the cell shows another one.
void OnArenaFloor::step_on_speed_floor() const {
    constexpr uint16_t kHolds = 8, kFramesHeld = 0x80, kPlainPicture = 0x1C4A, kPictureMask = 0x0E;
    if (r_->control & ctrl::OnSpeedFloor) return;
    if (!acts_on_cell()) return;
    r_->control |= ctrl::OnSpeedFloor;
    const uint16_t gfx = r_->place;
    if (!(r_->kind & kGroup)) {
        const uint16_t speed = tables::speed_of_picture(cells::picture(gfx));
        if (speed == kHolds) {
            r_->control |= ctrl::HeldByFloor;
            r_->held_frames = kFramesHeld;
            r_->timer = kFramesHeld;
        } else {
            r_->kit.level = uint8_t(speed);
            r_->kit.speeds = uint8_t(speed);
            apply_input();
        }
    }
    if (cells::picture(gfx) == kPlainPicture) return;
    const uint16_t next = tables::speed_floor_picture(g_state->random.numbers[0] & kPictureMask);
    cells::picture(gfx) = next;
    cells::first_picture(gfx) = next;
}

void OnArenaFloor::leave_speed_floor() const {
    if (cells::tile(r_->cell) != kSpeedFloor) {
        r_->control &= uint16_t(~(ctrl::OnSpeedFloor | ctrl::HeldByFloor));
        return;
    }
    if (!(r_->control & ctrl::HeldByFloor)) return;
    r_->status |= status::Stunned;
    if (r_->held_frames > 1) {
        --r_->held_frames;
        return;
    }
    r_->control &= uint16_t(~ctrl::HeldByFloor);
    if (!(r_->status & status::Waits)) r_->status &= uint16_t(~status::Stunned);
}

// Whoever steps on a lever pulls it, once.
void OnArenaFloor::pull_lever(void (*pull)()) const {
    if ((r_->mode & mode::OnLever) || lies_about()) return;
    r_->mode |= mode::OnLever;
    pull();
}

// Into a hole; it comes out of another one.
void OnArenaFloor::fall_into_hole() const {
    constexpr uint16_t kFallingSprite = 0x18;
    if (ptr() >= kFirstNonPlayer || (r_->state & state::Dying)) return;
    if (r_->mode & (mode::InHole | mode::HitBySpikes | mode::Jumps)) return;
    r_->mode |= mode::InHole;
    stop_in_cell();
    drop_carried_bomb();
    pose(status::Stunned, kSpecialAnim);
    r_->animation_set = kFallingSprite;
    restart_animation();
    sound::play(sound::Effect::FallsIntoHole);
}

void OnArenaFloor::come_out_of_hole() const {
    constexpr uint16_t kIsDown = 0x00FF, kRandomMask = 0x06;
    if (ptr() >= kFirstNonPlayer || (r_->state & state::Dying)) return;
    const uint16_t tile = cells::tile(r_->cell);
    if (tile != kHoleTile) r_->mode &= uint16_t(~(mode::InHole | mode::OutOfHole));
    if (tile == tile::Empty) r_->mode &= uint16_t(~mode::HitBySpikes);

    if (!(r_->mode & mode::InHole) || (r_->mode & mode::OutOfHole)) return;
    if (r_->timer != kIsDown) return;
    r_->timer = 1;
    const uint16_t random = g_state->random.numbers[0] & kRandomMask;
    uint16_t cell = tables::hole_cell(random);
    if (cell == r_->cell) cell = tables::hole_cell(random + 2);
    r_->cell = cell;
    stop_in_cell();
    r_->mode |= mode::OutOfHole;
}

void OnArenaFloor::step_on_spikes() const {
    if (ptr() >= kFirstNonPlayer || (r_->state & state::Dying)) return;
    if (r_->mode & (mode::HitBySpikes | mode::Jumps)) return;
    r_->mode |= mode::HitBySpikes;
    drop_carried_bomb();
    knock_down();
}

// A trap opens, and it is knocked down.
void OnArenaFloor::spring_arena_trap() const {
    constexpr uint16_t kPlainFloorPicture = 0x1808;
    if (ptr() >= kFirstNonPlayer || (r_->status & status::Stunned)) return;
    stop_in_cell();
    drop_carried_bomb();
    knock_down();
    const uint16_t cell = r_->cell, gfx = r_->place;
    cells::first_picture(gfx) = kPlainFloorPicture;
    cells::under(cell) = tile::Empty;
    blocks::DissolvingBlock::start_trap(cell, gfx, r_->x, number());
}

// ---------------------------------------------------------------------------------------------
// Belts (arena 9)

// Players, and bombs that ride along.
void OnArenaFloor::ride_belt(uint16_t to) const {
    constexpr uint16_t kBomb = 0x0100;            // Kind
    if (ptr() >= kFirstNonPlayer && (r_->kind != kBomb || !(r_->mode & mode::RidesBelt))) return;
    be_pulled(to);
}

// At a corner a player is pulled the new way at once, a bomb once it is in the middle.
void OnArenaFloor::ride_belt_corner(uint16_t corner) const {
    constexpr uint16_t kUpperBelt = 0x50, kRightBelt = 0xC0, kLowerBelt = 0xB0, kLeftBelt = 0x40;
    constexpr uint16_t kReversed = 0x0002;        // ConveyorMode
    struct Corner { uint16_t onward, reversed; };
    static constexpr Corner kCorners[] = {
        {heading::Down, heading::Right}, {heading::Left, heading::Down}, {heading::Right, heading::Up}, {heading::Up, heading::Left}};
    const Corner &turn = kCorners[corner - kFirstCorner];
    const uint16_t to = g_state->arena.belts & kReversed ? turn.reversed : turn.onward;
    if (ptr() >= kFirstNonPlayer) {
        if (!(r_->mode & mode::RidesBelt)) return;
        const auto keep_on = [](uint16_t &at, uint16_t belt, bool from_below) {
            if (from_below ? at > belt : at < belt) return false;
            at = belt;
            return true;
        };
        bool there = false;
        switch (to) {
        case heading::Right: there = keep_on(r_->y, kUpperBelt, true); break;
        case heading::Down:  there = keep_on(r_->x, kRightBelt, false); break;
        case heading::Left:  there = keep_on(r_->y, kLowerBelt, false); break;
        default:             there = keep_on(r_->x, kLeftBelt, true); break;
        }
        if (!there) return;
    }
    ride_belt(to);
}

// ---------------------------------------------------------------------------------------------
// The jump (the arena where everybody jumps, or everywhere if the battle was set up that way)

void Player::jump() const {
    const OnArenaFloor self(*this);
    const ArenaId arena = battle_arena::current();
    const bool allowed = g_state->mode.jumping_battle ? arena != ArenaId::Tunnels && arena != ArenaId::Pipes : arena == ArenaId::Jumping;
    if (!allowed) return;
    self.start_jump();
    self.fly_and_land();
}

void OnArenaFloor::start_jump() const {
    constexpr uint16_t kJumpButton = 0x4000, kThrust = 4, kGravity = 0x4000;
    if (r_->status & status::Stunned) return;
    if (!(r_->pad & kJumpButton)) {
        r_->control &= uint16_t(~ctrl::JumpHeld);
        return;
    }
    if (r_->control & ctrl::JumpHeld) return;
    r_->control |= ctrl::JumpHeld;
    r_->last_turns = r_->pad;

    drop_carried_bomb();
    pose(status::OutOfReach | status::Stunned, kSpecialAnim);
    r_->mode |= mode::Jumps;
    r_->animation_set = tables::jumping_sprite(r_->facing);
    restart_animation();

    r_->y_speed = kThrust;
    r_->y_acceleration_fraction = kGravity;
    r_->state |= Object::RunsUp | kBrakesY;
    r_->x_speed = 0;
    r_->x_speed_fraction = 0;
    r_->jumps_from = r_->y & 0x00FF;
    const Object shadow = cast_shadow();
    shadow.stop_x();
    shadow.stop_y();
}

void OnArenaFloor::fly_and_land() const {
    if ((r_->state & state::Dying) || !(r_->mode & mode::Jumps)) return;
    steer_jump();
    if (!(r_->mode & mode::JumpFalls)) {
        if (r_->y_speed) return;
        r_->mode |= mode::JumpFalls;
    }
    g_state->arena.bounces_off = 0;
    if (uint8_t(r_->y) < uint8_t(r_->jumps_from)) return;
    if (r_->tile == tile::BombTicking) g_state->arena.bounces_off = 1;

    constexpr uint16_t kPlanMask = 0x3FFF;
    r_->mode &= uint16_t(~(mode::Jumps | mode::JumpFalls | mode::JumpSteered));
    r_->y = r_->jumps_from;
    stand_up();
    const Object o(ptr());
    o.stop_x();
    o.stop_y();
    o.update_tile();
    r_->plan &= kPlanMask;
    if (g_state->arena.bounces_off) push_off();
}

// Once a direction is held it goes that way, to the end of the jump.
void OnArenaFloor::steer_jump() const {
    constexpr uint16_t kHalf = 0x8000;
    if (!(r_->mode & mode::JumpSteered)) {
        const uint16_t held = wanted_direction();
        if (!held) return;
        r_->mode |= mode::JumpSteered;
        const uint16_t way = held & heading::Right ? thrown::Right : held & heading::Left ? thrown::Left : held & heading::Down ? thrown::Down : thrown::Up;
        r_->sent_to = way;
        r_->facing = way;
        r_->animation_set = tables::jumping_sprite(way);
        restart_animation();
    }
    const Object shadow(r_->shadow);
    const uint16_t way = r_->sent_to;
    if (way & (thrown::Right | thrown::Left)) {
        for (const Object &o : {Object(ptr()), shadow}) {
            o->state &= uint16_t(~Object::RunsLeft);
            if (!(way & thrown::Right)) o->state |= Object::RunsLeft;
            o->x_speed = 0;
            o->x_speed_fraction = kHalf;
        }
        return;
    }
    if (g_state->frame.shown & 1) return;
    const int pixel = way & thrown::Down ? 1 : -1;
    r_->jumps_from = (r_->jumps_from & 0xFF00) | uint8_t(r_->jumps_from + pixel);
    shadow->y += uint16_t(pixel);
}

// ---------------------------------------------------------------------------------------------

void Player::feel_arena_floor() const {
    const OnArenaFloor self(*this);
    const uint16_t cell = r_->cell, on_floor = floor_type(cell);
    if (on_floor == kPipeMouth) return self.use_pipe_mouth();
    if (on_floor == kTunnel) return self.enter_tunnel();
    const uint16_t type = cells::tile(cell) & tile::TypeMask;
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
    case cell_item::BeltRight:      self.ride_belt(heading::Right); break;
    case cell_item::BeltLeft:       self.ride_belt(heading::Left); break;
    case cell_item::BeltUp:         self.ride_belt(heading::Up); break;
    case cell_item::BeltDown:       self.ride_belt(heading::Down); break;
    default:
        if (type >= kFirstCorner && type <= kLastCorner) self.ride_belt_corner(type);
        break;
    }
}

void Player::go_on_in_arena() const {
    const OnArenaFloor self(*this);
    switch (battle_arena::current()) {
    case ArenaId::Pipes:      self.travel_pipe(); break;
    case ArenaId::Tunnels:
        if (cells::tile(r_->cell) != kTunnel) r_->mode &= uint16_t(~mode::InTunnel);
        break;
    case ArenaId::Springs:    fly_off_spring(); break;
    case ArenaId::Doors:      self.use_doors(); break;
    case ArenaId::PowerSpots: battle_arena::change_glow(); break;
    case ArenaId::Teleports:
        if (cells::tile(r_->cell) != kTeleportTile) r_->flags &= uint16_t(~flag::Teleported);
        break;
    case ArenaId::SpeedFloor: self.leave_speed_floor(); break;
    case ArenaId::Belts:      mind_the_belts(); break;
    case ArenaId::Holes:      self.come_out_of_hole(); break;
    default: break;
    }
}

}  // namespace player
