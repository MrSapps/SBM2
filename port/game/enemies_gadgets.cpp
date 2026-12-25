// The machines of the stages, which the enemy update runs too: the track carts ($9A / $9B), the
// shuttle platform ($9C / $DC), the track block ($9D / $DD), the lift-off ($9E / $DE), the furnace
// ($9F / $DF), a sliding push block ($A2 / $E2) and the bomb a furnace spits out ($A3 / $E3).
#include "bombs.hpp"
#include "enemies.hpp"
#include "enemy_fields.hpp"
#include "rom.hpp"
#include "sound.hpp"
#include "stage.hpp"
#include "tiles.hpp"

// The tables in the ROM that only this file reads.
namespace rom {
// A track cart, by the side it came from: its picture in the open (C5:D8F0) and on tile $66
// (C5:D8E8), and the player's on it (C5:D8F8).
inline uint16_t cart_tunnel_anim(uint16_t side) { return wram::rom16(0xC5D8E8u + uint16_t(side * 2)); }
inline uint16_t cart_anim(uint16_t side) { return wram::rom16(0xC5D8F0u + uint16_t(side * 2)); }
inline uint16_t cart_player_sprite(uint16_t side) { return wram::rom16(0xC5D8F8u + uint16_t(side * 2)); }
// The shuttle platform, by the heading (bits) it came with: the pad direction that boards it (the
// way back; C5:E41E), the player's State bits on the way aboard (C5:E3B6) and ashore (C5:E3C8).
inline uint16_t boarding_direction(uint16_t heading) { return wram::rom16(0xC5E41Eu + uint16_t(heading * 2)); }
inline uint16_t boarding_state(uint16_t heading) { return wram::rom16(0xC5E3B6u + uint16_t(heading * 2)); }
inline uint16_t leaving_state(uint16_t heading) { return wram::rom16(0xC5E3C8u + uint16_t(heading * 2)); }
// A pushed block, by the side it goes to (0 right, 1 left, 2 down, 3 up): State bits, speeds.
inline uint16_t push_state(uint16_t side) { return wram::rom16(0xC5D8CCu + uint16_t(side * 2)); }
inline uint16_t push_speed_x(uint16_t side) { return wram::rom16(0xC5D8BCu + uint16_t(side * 4)); }
inline uint16_t push_speed_y(uint16_t side) { return wram::rom16(0xC5D8BEu + uint16_t(side * 4)); }
}  // namespace rom

namespace enemy {
namespace {

// The word +$C0 holds each machine's state; bit 15: it has been set up.
constexpr uint16_t kSetUp = 0x8000;
constexpr uint16_t kCount = 0xC2;               // frames left of what it is doing
constexpr uint16_t kStarted = kLaunchedAt;      // +$08
constexpr uint16_t kMoves = 2;                  // ... it moves

// The track carts.
constexpr uint16_t kCartBoarded = 0x0001, kCartEndOfTrack = 0x0002, kCartRuns = 0x0008;
constexpr uint16_t kWayBack = 0xC4;             // the side (Side) it came from: it never turns back
constexpr uint16_t kCartStep = 0xC6;
constexpr uint16_t kLeaveCount = 0xCA;
constexpr uint16_t kTypeIndex = 0x003F, kCartA = 0x1A;
constexpr uint16_t kTrackA = 0xEC, kTrackB = 0xED;   // CellItems: the two carts' tracks
constexpr uint16_t kCartTolerance = 4;          // pixels round a cell's centre it turns in
constexpr uint16_t kCartRest = 0x20, kCartLeave = 0x10;
constexpr uint16_t kCartIdleAnim = 4;
constexpr uint16_t kTunnel = 0x66;              // a tile the cart shows other pictures on
enum Side : uint16_t { SideRight, SideLeft, SideDown, SideUp };
struct Turn { Heading heading; Side side, back; };
constexpr Turn kTurns[] = {                     // in the order it tries them
    {Heading::Right, SideRight, SideLeft},
    {Heading::Left, SideLeft, SideRight},
    {Heading::Up, SideUp, SideDown},
    {Heading::Down, SideDown, SideUp},
};

// The shuttle and the track block.
constexpr uint16_t kAtEnd = 0x0001;             // it has arrived at the end of its lane
constexpr uint16_t kBoarding = 0x0010, kAboard = 0x0020, kLeaving = 0x0040, kCarrying = 0x0800;
constexpr uint16_t kShuttleRest = 0x40, kForever = 0xFFFF;
constexpr uint16_t kStepAside = 0x10;           // pixels the player walks off
constexpr uint32_t kLaneEnd = 0x7E5D74;         // the cell the last lane set ended on
constexpr uint32_t kTrackCode = 0x7E5D76;
constexpr uint16_t kCoordinate = 0x1FF;
constexpr uint16_t kTrack = 0x4D, kTrackBlock = 0xCD;
constexpr uint16_t kTileCode = 0x7F;
constexpr uint16_t kPadDirections = 0x0F00;
constexpr uint16_t kPushReach = 0x11;           // pixels
constexpr uint32_t kPadMask = 0x7E5D80;         // pad bits a pushed player may use
constexpr uint16_t kPushed = 0x0001;            // player::off::Mount: a track block pushes it
constexpr uint16_t kPushX = 0x20, kPushXFrac = 0x22, kPushY = 0x30, kPushYFrac = 0x32;
constexpr uint16_t kPadCopy = 0xC2;

// The lift-off.
constexpr uint16_t kRising = 0x0001, kArrived = 0x0002;
constexpr uint16_t kRiseCells = 0x180;          // three rows
constexpr uint16_t kRiseAnim = 2, kArriveAnim = 4;

// The furnace and its bomb.
constexpr uint16_t kFurnaceLit = 0x0001, kFurnaceDone = 0x8000;   // World2MachineState
constexpr uint16_t kFurnaceLitAnim = 4, kFurnaceGulpAnim = 2;
constexpr uint16_t kSpitKind = 0xE3;
constexpr uint16_t kSpitBomb = 0xC4, kSpitAnimSet = 0xC6, kSpitCount = 0xC8;
constexpr uint16_t kSpitFrames = 0x10;
constexpr uint16_t kBelow = 0x80;

// The push block.
constexpr uint16_t kAtNextCell = 0x0001, kSettling = 0x0002;
constexpr uint16_t kPushSide = 0xC2, kPushStep = 0xC4, kPushTo = 0xC6, kPushFrom = 0xC8, kCovered = 0xCA;
constexpr uint16_t kMovingBlock = 0xC5;         // both cells while it slides
constexpr uint16_t kPushBlockTile = 0xE2, kPushBlockGfx = 0x1C0E, kFloorGfx = 0x1808;
constexpr uint16_t kFillAnim = 2, kStopAnim = 4;
constexpr uint16_t kSettleTolerance = 2;

bool horizontal(uint16_t heading) { return (heading & 0x0F) < uint16_t(Heading::Down); }
Heading heading_of(uint16_t bits) {
    return bits & 1 ? Heading::Right : bits & 2 ? Heading::Left : bits & 4 ? Heading::Down : Heading::Up;
}

// Shuttles and carts run at 1.5 px a frame; the player walks on and off a shuttle as fast.
void set_speed(const Object &o, bool along_x) {
    o.u16(along_x ? Object::XSpeed : Object::YSpeed) = 1;
    o.u16(along_x ? Object::XSpeedFrac : Object::YSpeedFrac) = 0x8000;
}
void player_walks(uint16_t heading, uint16_t state_bits) {
    Object p = first_player();
    p.u16(Object::State) = uint16_t((p.u16(Object::State) & 0xFFFC) | state_bits);
    stop_speeds(p);
    set_speed(p, horizontal(heading));
}

// A countdown field: false once it is out (the last frame is not written back).
bool still_counting(const Object &o, uint16_t field) {
    uint16_t left = o.u16(field);
    if (!left || !--left) return false;
    o.u16(field) = left;
    return true;
}

}  // namespace

void Enemy::restart_animation() const {
    u16(Timer) = 0;
    u16(AnimFlags) &= uint16_t(~uint16_t(AnimFlag::Restart));
}

void Enemy::move_and_tile() const {
    move();
    drift();
    update_tile();
}

// ---------------------------------------------------------------------------------------------
// $9A / $9B: the track carts

void Enemy::reset_cart() const {
    stop_speeds(*this);
    u16(off_move) = kSetUp;
    u16(AnimNumber) = kCartIdleAnim;
    restart_animation();
}

void Enemy::let_player_off() const {
    Object p = first_player();
    if (still_counting(*this, kLeaveCount)) {
        p.u16(Y) -= 1;
        return;
    }
    p.u16(player::off::Mode) &= uint16_t(~player::mode::Absent);
    p.u16(player::off::Mount) &= uint16_t(~kRides);
    u16(off_move) = 0;
}

void Enemy::take_turn(uint16_t track) const {
    stop_speeds(*this);
    for (const Turn &turn : kTurns) {
        uint16_t step = step_towards(turn.heading);
        if (wram::cell_item(uint16_t(u16(Cell) + step)) != track || u16(kWayBack) == turn.side) continue;
        bool along_x = turn.heading == Heading::Right || turn.heading == Heading::Left;
        set_speed(*this, along_x);
        uint16_t sign = along_x ? RunsLeft : RunsUp;
        bool back = turn.heading == Heading::Left || turn.heading == Heading::Up;
        u16(State) = uint16_t((u16(State) & ~sign) | (back ? sign : 0));
        u16(kWayBack) = turn.back;
        u16(kCartStep) = step;
        return;
    }
    u16(off_move) |= kCartEndOfTrack;
    hold_player_in_pose(player::off::Anim, 0);
    stop_speeds(first_player());
    u16(kLeaveCount) = kCartLeave;
}

void Enemy::follow_track() const {
    uint16_t track = (u16(Kind) & kTypeIndex) == kCartA ? kTrackA : kTrackB;
    uint16_t cell = u16(Cell);
    if (wram::cell_item(uint16_t(cell + u16(kCartStep))) == track) return;
    if (!near_cell_centre(kCartTolerance)) return;
    stage::CellCentre at = stage::Map::centre(cell);
    u16(X) = at.x;
    u16(Y) = at.y;
    take_turn(track);
}

void Enemy::face_cart() const {
    uint16_t side = u16(kWayBack);
    uint16_t anim = wram::tile(u16(Cell)) == kTunnel ? rom::cart_tunnel_anim(side) : rom::cart_anim(side);
    if (u16(AnimNumber) == anim) return;
    u16(AnimNumber) = anim;
    restart_animation();
    hold_player_in_pose(player::off::Sprite, rom::cart_player_sprite(side));
}

void Enemy::cart_ride() const {
    move_and_tile();
    bool runs = u16(off_move) & kCartRuns;
    if (!runs) {                                            // it sets off downwards
        u16(kWayBack) = SideUp;
        u16(kCartStep) = step_towards(Heading::Down);
        set_speed(*this, false);
        u16(State) &= uint16_t(~(RunsLeft | RunsUp));
        uint16_t count = u16(kCount);
        if (count) u16(kCount) = --count;
        if (count) {
            u16(off_move) |= kCartRuns;
            runs = true;
        }
    }
    if (runs) follow_track();
    face_cart();
    Object p = first_player();
    p.u16(X) = u16(X);
    p.u16(Y) = u16(Y);
}

void Enemy::update_cart() const {
    update_tile();
    uint16_t state = u16(off_move);
    if (!(state & kSetUp)) {
        reset_cart();
    } else if (state & kCartEndOfTrack) {
        let_player_off();
    } else if (state & kCartBoarded) {
        cart_ride();
        return;
    } else {
        Object p = first_player();
        if (!(p.u16(player::off::Mode) & player::mode::Absent) && !(p.u16(player::off::Mount) & kRides) &&
            !(p.u16(player::off::Status) & kPlayerBusyBits)) {
            u16(kStarted) = 0;
            if (catch_player()) {
                u16(kStarted) = kMoves;
                u16(off_move) |= kCartBoarded;
                p.u16(player::off::Mode) |= player::mode::Absent;
                u16(kCount) = kCartRest;
            }
        }
    }
    drift();
}

// ---------------------------------------------------------------------------------------------
// $9C / $DC: the shuttle platform; what the track block shares with it

void Enemy::set_course(Heading heading) const {
    bool along_x = heading == Heading::Right || heading == Heading::Left;
    uint16_t sign = along_x ? RunsLeft : RunsUp;
    bool back = heading == Heading::Left || heading == Heading::Up;
    u16(State) = uint16_t((u16(State) & ~sign) | (back ? sign : 0));
    u16(along_x ? XSpeed : YSpeed) = u16(off_speed);
    u16(along_x ? XSpeedFrac : YSpeedFrac) = u16(off_speed_frac);
    u16(off_step) = step_towards(heading);
    u16(off_heading) = uint16_t(heading);
}

void Enemy::pick_lane() const {
    update_tile();
    uint16_t cell = u16(Cell);
    // It stands at one end: it goes the way opposite to the first side that is open floor.
    for (Heading open : {Heading::Right, Heading::Left, Heading::Down, Heading::Up}) {
        if (wram::cell_item(uint16_t(cell + step_towards(open))) & tile::Solid) continue;
        Heading way = open == Heading::Right ? Heading::Left : open == Heading::Left ? Heading::Right
                    : open == Heading::Down  ? Heading::Up : Heading::Down;
        set_course(way);
        // The lane is the run of solid cells. (With none the original keeps a leftover: +$6C's offset.)
        uint16_t end = off_heading;
        for (uint16_t next = uint16_t(cell + u16(off_step)); wram::tile(next) & tile::Solid;
             next = uint16_t(next + u16(off_step)))
            end = next;
        u16(off_target) = end;
        wram::u16(kLaneEnd) = end;
        return;
    }
}

void Enemy::arrive() const {
    if ((u16(off_move) & kAtEnd) || u16(Cell) != target_cell()) return;
    stage::CellCentre at = stage::Map::centre(u16(Cell));
    uint16_t bits = u16(off_heading);
    if (!(bits & 0x0F)) return;
    Heading heading = heading_of(bits);
    bool along_x = heading == Heading::Right || heading == Heading::Left;
    uint16_t field = along_x ? X : Y, centre = along_x ? at.x : at.y;
    bool forward = heading == Heading::Right || heading == Heading::Down;
    if (forward ? u16(field) < centre : centre < u16(field)) return;
    u16(field) = centre & kCoordinate;
    u16(off_move) |= kAtEnd;
    u16(along_x ? XSpeed : YSpeed) = 0;
    u16(along_x ? XSpeedFrac : YSpeedFrac) = 0;
}

void Enemy::walk_aboard() const {
    Object p = first_player();
    uint16_t way = rom::boarding_direction(u16(off_heading));
    bool there = way & 0x100   ? p.u16(X) >= u16(X)
                 : way & 0x200 ? u16(X) >= p.u16(X)
                 : way & 0x400 ? p.u16(Y) >= u16(Y)
                 : way & 0x800 ? u16(Y) >= p.u16(Y)
                               : false;
    if (!there) return;
    p.u16(X) = u16(X);
    p.u16(Y) = u16(Y);
    u16(off_move) |= kAboard | kCarrying;
    u16(kCount) = 1;
    p.u16(player::off::Louie) = ptr();
    stop_speeds(p);
}

void Enemy::walk_ashore() const {
    Object p = first_player();
    uint16_t heading = u16(off_heading);
    uint16_t gone = heading & 1   ? uint16_t(p.u16(X) - u16(X))
                    : heading & 2 ? uint16_t(u16(X) - p.u16(X))
                    : heading & 4 ? uint16_t(p.u16(Y) - u16(Y))
                    : heading & 8 ? uint16_t(u16(Y) - p.u16(Y))
                                  : 0;
    if (gone < kStepAside) return;
    p.u16(player::off::Mode) &= uint16_t(~player::mode::Absent);
    u16(kCount) = 1;
    u16(off_move) &= 0xF00F;
}

void Enemy::passenger_tick() const {
    Object p = first_player();
    uint16_t heading = u16(off_heading);
    if (u16(off_move) & kAboard) {
        if (u16(off_move) & kLeaving) {
            walk_ashore();
            return;
        }
        // Pressing on the way the shuttle went, the player gets off.
        uint16_t pad = p.u16(player::off::Pad);
        if (!(uint16_t(pad >> 8 | pad << 8) & heading)) return;
        u16(off_move) = uint16_t((u16(off_move) & ~kCarrying) | kLeaving);
        u16(kCount) = kForever;
        player_walks(heading, rom::leaving_state(heading));
        return;
    }
    if (u16(off_move) & kBoarding) walk_aboard();
    if (p.u16(player::off::Mount) & kRides) return;
    if (p.u16(player::off::Status) & 1) return;
    if (uint16_t(u16(Cell) + u16(off_step)) != p.u16(Cell)) return;
    if (!(rom::boarding_direction(heading) & p.u16(player::off::Pad))) return;
    p.u16(player::off::Pad) &= uint16_t(~kPadDirections);
    u16(off_move) |= kBoarding;
    u16(kCount) = kForever;
    p.u16(player::off::Mode) |= player::mode::Absent;
    player_walks(heading, rom::boarding_state(heading));
    if (horizontal(heading)) p.u16(Y) = u16(Y);
    else p.u16(X) = u16(X);
}

void Enemy::update_shuttle() const {
    move_and_tile();
    u16(kStarted) = kMoves;
    if (u16(off_move) & kCarrying) {
        first_player().u16(X) = u16(X);
        first_player().u16(Y) = u16(Y);
    }
    if (!(u16(off_move) & kSetUp)) {
        u16(off_move) |= kSetUp;
        u16(kCount) = kShuttleRest;
        pick_lane();
    }
    arrive();
    if (!(u16(off_move) & kAtEnd)) return;
    passenger_tick();
    if (!still_counting(*this, kCount)) u16(off_move) &= 0x0FF0;   // off again
}

// ---------------------------------------------------------------------------------------------
// $9D / $DD: the track block

void Enemy::pick_track() const {
    update_tile();
    uint16_t cell = u16(Cell), track = wram::u16(kTrackCode);
    for (Heading way : {Heading::Right, Heading::Left, Heading::Down, Heading::Up}) {
        uint16_t end = uint16_t(cell + step_towards(way));
        if (wram::cell_item(end) != track) continue;
        set_course(way);
        while (wram::cell_item(uint16_t(end + u16(off_step))) == track) end = uint16_t(end + u16(off_step));
        u16(off_target) = end;
        wram::u16(kLaneEnd) = end;
        return;
    }
}

void Enemy::block_track() const {
    uint16_t cell = u16(Cell), heading = u16(off_heading);
    wram::tile(cell) = kTrackBlock;
    uint16_t behind = uint16_t(cell - step_towards(heading_of(heading)));
    if ((wram::tile(behind) & kTileCode) == kTrack) wram::tile(behind) = kTrack;
}

bool Enemy::player_in_front() const {
    Object p = first_player();
    auto near = [&](uint16_t field) {
        uint16_t d = uint16_t(u16(field) - p.u16(field));
        return (d & 0x8000 ? uint16_t(-d) : d) < kPushReach;
    };
    if (uint16_t(u16(Cell) + u16(off_step)) != p.u16(Cell)) return false;
    return (u16(off_heading) >= uint16_t(Heading::Down) || near(X)) && near(Y);
}

void Enemy::push_player() const {
    Object p = first_player();
    bool on_track = p.u8(player::off::Tile) == kTrack;
    if (on_track && (p.u16(player::off::Mount) & kPushed)) return;
    if (!on_track || !player_in_front()) {
        for (uint16_t field : {kPushX, kPushXFrac, kPushY, kPushYFrac}) p.u16(field) = 0;
        p.u16(player::off::Mount) &= uint16_t(~kPushed);
        return;
    }
    p.u16(player::off::Mount) |= kPushed;
    uint16_t heading = u16(off_heading);
    p.u16(player::off::Pad) = uint16_t(heading << 1);
    p.u16(kPadCopy) = uint16_t(heading << 1);
    uint16_t wanted = uint16_t(heading << 8 | heading >> 8);    // as pad direction bits
    p.u16(player::off::Wanted) = wanted;
    bool along_x = wanted < 0x400;
    wram::u16(kPadMask) = along_x ? 0xFCFF : 0xF3FF;
    p.u16(along_x ? kPushX : kPushY) = u16(off_speed);
    p.u16(along_x ? kPushXFrac : kPushYFrac) = u16(off_speed_frac);
}

void Enemy::update_track_block() const {
    move_and_tile();
    block_track();
    if (!(u16(off_move) & kSetUp)) {
        u16(off_move) = kSetUp | 0x4000;
        wram::u16(kTrackCode) = kTrack;
        u16(kCount) = 2;
        pick_track();
    }
    arrive();
    if ((u16(off_move) & kAtEnd) && !still_counting(*this, kCount)) u16(off_move) = 0;
    push_player();
}

// ---------------------------------------------------------------------------------------------
// $9E / $DE: the lift-off

void Enemy::update_lift_off() const {
    move_and_tile();
    uint16_t state = u16(off_move);
    if (state & kArrived) {
        if (u16(Timer) == kAnimationOver) u16(State) = 0;
    } else if (state & kRising) {
        if (u16(kCount) != u16(Cell)) return;               // (+$C2: here the cell it rises to)
        u16(YSpeed) = 0;
        u16(AnimNumber) = kArriveAnim;
        u16(AnimFlags) &= uint16_t(~uint16_t(AnimFlag::Restart));
        u16(off_move) |= kArrived;
        sound::play(sound::Effect::LiftArrives);
    } else if (u16(Timer) == kAnimationOver) {
        u16(AnimNumber) = kRiseAnim;
        u16(AnimFlags) &= uint16_t(~uint16_t(AnimFlag::Restart));
        u16(off_move) |= kRising;
        u16(kCount) = uint16_t(u16(Cell) - kRiseCells);
        u16(YSpeed) = 2;
        u16(State) = uint16_t((u16(State) & ~RunsLeft) | RunsUp);
    }
}

// ---------------------------------------------------------------------------------------------
// $9F / $DF: the furnace, and $A3 / $E3: the bomb it spits out

void Enemy::spit_out(bombs::Bomb bomb) const {
    uint16_t animations = bomb.state() & bombs::state::AnimSet;
    if (auto spit = Object::allocate()) {
        spit->clear();
        spit->u16(State) = kNewObject | RunsUp;
        spit->u16(Flags) = kLaunchedFlags;
        uint16_t below = uint16_t(u16(Cell) + kBelow);
        spit->u16(Cell) = below;
        spit->u16(off_target) = below;
        stage::CellCentre at = stage::Map::centre(below);
        spit->u16(X) = at.x;
        spit->u16(Y) = at.y;
        spit->u16(Kind) = kSpitKind;
        spit->u16(YSpeed) = 1;
        spit->use_default_ai();
        spit->u16(kSpitBomb) = bomb.ptr();
        spit->u16(kSpitAnimSet) = animations;
        spit->u16(AnimNumber) = rom::carried_bomb_sprite(animations);
        spit->u16(kSpitCount) = kSpitFrames;
    }
    uint16_t cell = bomb.cell();
    bomb.state() |= bombs::state::Frozen;
    stage::Map::restore(cell, bomb.gfx());
    wram::tile(cell) = wram::tile(cell) | tile::Occupied;
    u16(AnimNumber) = kFurnaceGulpAnim;
    u16(AnimFlags) = 0;
}

void Enemy::update_furnace() const {
    drift();
    update_tile();
    uint16_t machine = wram::u16(wram::addr::World2MachineState);
    if (machine & kFurnaceLit) {
        if (u16(AnimNumber) == kFurnaceLitAnim) return;
        u16(AnimNumber) = kFurnaceLitAnim;
        u16(AnimFlags) = 0;
        return;
    }
    if ((machine & kFurnaceDone) || !bombs::listed(0)) return;
    uint16_t below = uint16_t(u16(Cell) + kBelow);
    u16(kCount) = below;                                    // (+$C2: here the cell it feeds from)
    if (wram::tile(below) != tile::BombTicking) return;
    for (int i = 0; auto bomb = bombs::listed(i); i++)
        if (bomb->cell() == below && !(bomb->state() & (bombs::state::Exploding | bombs::state::Frozen))) {
            spit_out(*bomb);
            return;
        }
}

void Enemy::update_spat_bomb() const {
    move_and_tile();
    if (still_counting(*this, kSpitCount)) return;
    u16(YSpeed) = 0;
    u16(State) = 0;
    note_gfx_cell();
    bombs::Bomb bomb(u16(kSpitBomb));
    put_down_bomb(bomb);
    work_out_blast(bomb);
    bomb.state() |= bombs::state::TicksAlways;
    bomb.fuse() = 1;
}

// ---------------------------------------------------------------------------------------------
// $A2 / $E2: a push block on its way to the next cell

void Enemy::start_pushing() const {
    u16(off_move) |= kSetUp;
    uint16_t from = u16(Cell), to = uint16_t(from + u16(kPushStep));
    u16(kPushFrom) = from;
    wram::tile(from) = kMovingBlock;
    wram::cell_item(from) = kMovingBlock;
    u16(kPushTo) = to;
    u16(kCovered) = wram::tile(to);
    wram::tile(to) = kMovingBlock;
    wram::cell_item(to) = kMovingBlock;
    uint16_t gfx = note_gfx_cell();
    wram::tile_gfx(gfx) = kFloorGfx;
    wram::tile_gfx_saved(gfx) = kFloorGfx;
    uint16_t side = u16(kPushSide);
    u16(State) = uint16_t((u16(State) & 0xFFF0) | rom::push_state(side));
    u16(XSpeedFrac) = rom::push_speed_x(side);
    u16(YSpeedFrac) = rom::push_speed_y(side);
}

void Enemy::settle_block() const {
    if (u16(Timer) != kAnimationOver) return;
    uint16_t gfx = note_gfx_cell(), cell = u16(Cell);
    bool filled = u16(kCovered) == tile::Hole;
    wram::tile(cell) = filled ? tile::Empty : kPushBlockTile;
    wram::cell_item(cell) = filled ? tile::Empty : kPushBlockTile;
    wram::tile_gfx(gfx) = filled ? kFloorGfx : kPushBlockGfx;
    wram::tile_gfx_saved(gfx) = filled ? kFloorGfx : kPushBlockGfx;
    u16(State) = 0;
}

void Enemy::update_push_block() const {
    move_and_tile();
    uint16_t state = u16(off_move);
    if (!(state & kSetUp)) {
        start_pushing();
        state = 0;
    }
    if (state & kSettling) {
        settle_block();
    } else if (state & kAtNextCell) {
        if (!near_cell_centre(kSettleTolerance)) return;
        u16(off_move) |= kSettling;
        stage::CellCentre at = stage::Map::centre(u16(Cell));
        u16(X) = at.x;
        u16(Y) = at.y;
        u16(XSpeedFrac) = 0;
        u16(YSpeedFrac) = 0;
        u16(AnimNumber) = u16(kCovered) == tile::Hole ? kFillAnim : kStopAnim;
        u16(AnimFlags) &= uint16_t(~uint16_t(AnimFlag::Restart));
    } else if (u16(Cell) == u16(kPushTo)) {                 // it has left the cell it came from
        u16(off_move) |= kAtNextCell;
        wram::tile(u16(kPushFrom)) = tile::Empty;
        wram::cell_item(u16(kPushFrom)) = tile::Empty;
    }
}

}  // namespace enemy
