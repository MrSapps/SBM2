// The machines of the stages, which the enemy update runs too: the track carts ($9A / $9B), the
// shuttle platform ($9C / $DC), the track block ($9D / $DD), the lift-off ($9E / $DE), the furnace
// ($9F / $DF), a sliding push block ($A2 / $E2) and the bomb a furnace spits out ($A3 / $E3).
#include "bombs.hpp"
#include "enemies_carried.hpp"
#include "enemies_gadgets.hpp"
#include "enemy_fields.hpp"
#include "rom.hpp"
#include "sound.hpp"
#include "stage.hpp"
#include "tiles.hpp"
#include "wram.hpp"
#include "data.hpp"

// The tables in the ROM that only this file reads.
namespace rom {
// A track cart, by the side it came from: its picture in the open (C5:D8F0) and on tile $66
// (C5:D8E8), and the player's on it (C5:D8F8).
inline uint16_t cart_tunnel_anim(uint16_t side) { return wram::rom16(data::at(data::Name::EnemiesGadgetsCartTunnelAnim) + uint16_t(side * 2)); }
inline uint16_t cart_anim(uint16_t side) { return wram::rom16(data::at(data::Name::EnemiesGadgetsCartAnim) + uint16_t(side * 2)); }
inline uint16_t cart_player_sprite(uint16_t side) { return wram::rom16(data::at(data::Name::EnemiesGadgetsCartPlayerSprite) + uint16_t(side * 2)); }
// The shuttle platform, by the heading (bits) it came with: the pad direction that boards it (the
// way back; C5:E41E), the player's State bits on the way aboard (C5:E3B6) and ashore (C5:E3C8).
inline uint16_t boarding_direction(uint16_t heading) { return wram::rom16(data::at(data::Name::FlungOutPads) + uint16_t(heading * 2)); }
inline uint16_t boarding_state(uint16_t heading) { return wram::rom16(data::at(data::Name::EnemiesGadgetsBoardingState) + uint16_t(heading * 2)); }
inline uint16_t leaving_state(uint16_t heading) { return wram::rom16(data::at(data::Name::EnemiesGadgetsLeavingState) + uint16_t(heading * 2)); }
// A pushed block, by the side it goes to (0 right, 1 left, 2 down, 3 up): State bits, speeds.
inline uint16_t push_state(uint16_t side) { return wram::rom16(data::at(data::Name::EnemiesGadgetsPushState) + uint16_t(side * 2)); }
inline uint16_t push_speed_x(uint16_t side) { return wram::rom16(data::at(data::Name::EnemiesGadgetsPushSpeedX) + uint16_t(side * 4)); }
inline uint16_t push_speed_y(uint16_t side) { return wram::rom16(data::at(data::Name::EnemiesGadgetsPushSpeedY) + uint16_t(side * 4)); }
}  // namespace rom

namespace enemy {
namespace {

// The word +$C0 holds each machine's state; bit 15: it has been set up.
constexpr uint16_t kSetUp = 0x8000;
constexpr uint16_t kMoves = 2;                  // ... it moves

// The track carts.
constexpr uint16_t kCartBoarded = 0x0001, kCartEndOfTrack = 0x0002, kCartRuns = 0x0008;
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
constexpr uint16_t kCoordinate = 0x1FF;
constexpr uint16_t kTrack = 0x4D, kTrackBlock = 0xCD;
constexpr uint16_t kTileCode = 0x7F;
constexpr uint16_t kPadDirections = 0x0F00;
constexpr uint16_t kPushReach = 0x11;           // pixels
constexpr uint16_t kPushed = 0x0001;            // ObjectRecord::mount: a track block pushes it

// The lift-off.
constexpr uint16_t kRising = 0x0001, kArrived = 0x0002;
constexpr uint16_t kRiseCells = 0x180;          // three rows
constexpr uint16_t kRiseAnim = 2, kArriveAnim = 4;

// The furnace and its bomb.
constexpr uint16_t kFurnaceLit = 0x0001, kFurnaceDone = 0x8000;   // World2MachineState
constexpr uint16_t kFurnaceLitAnim = 4, kFurnaceGulpAnim = 2;
constexpr uint16_t kSpitKind = 0xE3;
constexpr uint16_t kSpitFrames = 0x10;
constexpr uint16_t kBelow = 0x80;

// The push block.
constexpr uint16_t kAtNextCell = 0x0001, kSettling = 0x0002;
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
    o->*(along_x ? &ObjectRecord::x_speed : &ObjectRecord::y_speed) = 1;
    o->*(along_x ? &ObjectRecord::x_speed_fraction : &ObjectRecord::y_speed_fraction) = 0x8000;
}
void player_walks(uint16_t heading, uint16_t state_bits) {
    Object p = first_player();
    p->state = uint16_t((p->state & 0xFFFC) | state_bits);
    stop_speeds(p);
    set_speed(p, horizontal(heading));
}

// A countdown field: false once it is out (the last frame is not written back).
bool still_counting(uint16_t &frames) {
    uint16_t left = frames;
    if (!left || !--left) return false;
    frames = left;
    return true;
}

}  // namespace

// ---------------------------------------------------------------------------------------------
// $9A / $9B: the track carts

void Machine::reset_cart() const {
    stop_speeds(*this);
    r_->move = kSetUp;
    r_->animation_number = kCartIdleAnim;
    restart_animation();
}

void Machine::let_player_off() const {
    Object p = first_player();
    if (still_counting(r_->leave_count)) {
        p->y -= 1;
        return;
    }
    p->mode &= uint16_t(~player::mode::Absent);
    p->mount &= uint16_t(~kRides);
    r_->move = 0;
}

void Machine::take_turn(uint16_t track) const {
    stop_speeds(*this);
    for (const Turn &turn : kTurns) {
        uint16_t step = step_towards(turn.heading);
        if (cells::under(uint16_t(r_->cell + step)) != track || r_->way_back == turn.side) continue;
        bool along_x = turn.heading == Heading::Right || turn.heading == Heading::Left;
        set_speed(*this, along_x);
        uint16_t sign = along_x ? RunsLeft : RunsUp;
        bool back = turn.heading == Heading::Left || turn.heading == Heading::Up;
        r_->state = uint16_t((r_->state & ~sign) | (back ? sign : 0));
        r_->way_back = turn.back;
        r_->cart_step = step;
        return;
    }
    r_->move |= kCartEndOfTrack;
    hold_player_in_pose(&ObjectRecord::animation, 0);
    stop_speeds(first_player());
    r_->leave_count = kCartLeave;
}

void Machine::follow_track() const {
    uint16_t track = (r_->kind & kTypeIndex) == kCartA ? kTrackA : kTrackB;
    uint16_t cell = r_->cell;
    if (cells::under(uint16_t(cell + r_->cart_step)) == track) return;
    if (!near_cell_centre(kCartTolerance)) return;
    stage::CellCentre at = stage::Map::centre(cell);
    r_->x = at.x;
    r_->y = at.y;
    take_turn(track);
}

void Machine::face_cart() const {
    uint16_t side = r_->way_back;
    uint16_t anim = cells::tile(r_->cell) == kTunnel ? rom::cart_tunnel_anim(side) : rom::cart_anim(side);
    if (r_->animation_number == anim) return;
    r_->animation_number = anim;
    restart_animation();
    hold_player_in_pose(&ObjectRecord::animation_set, rom::cart_player_sprite(side));
}

void Machine::cart_ride() const {
    move_and_tile();
    bool runs = r_->move & kCartRuns;
    if (!runs) {                                            // it sets off downwards
        r_->way_back = SideUp;
        r_->cart_step = step_towards(Heading::Down);
        set_speed(*this, false);
        r_->state &= uint16_t(~(RunsLeft | RunsUp));
        uint16_t count = r_->count;
        if (count) r_->count = --count;
        if (count) {
            r_->move |= kCartRuns;
            runs = true;
        }
    }
    if (runs) follow_track();
    face_cart();
    Object p = first_player();
    p->x = r_->x;
    p->y = r_->y;
}

void Machine::update_cart() const {
    update_tile();
    uint16_t state = r_->move;
    if (!(state & kSetUp)) {
        reset_cart();
    } else if (state & kCartEndOfTrack) {
        let_player_off();
    } else if (state & kCartBoarded) {
        cart_ride();
        return;
    } else {
        Object p = first_player();
        if (!(p->mode & player::mode::Absent) && !(p->mount & kRides) &&
            !(p->status & kPlayerBusyBits)) {
            r_->started = 0;
            if (catch_player()) {
                r_->started = kMoves;
                r_->move |= kCartBoarded;
                p->mode |= player::mode::Absent;
                r_->count = kCartRest;
            }
        }
    }
    drift();
}

// ---------------------------------------------------------------------------------------------
// $9C / $DC: the shuttle platform; what the track block shares with it

void Machine::set_course(Heading heading) const {
    bool along_x = heading == Heading::Right || heading == Heading::Left;
    uint16_t sign = along_x ? RunsLeft : RunsUp;
    bool back = heading == Heading::Left || heading == Heading::Up;
    r_->state = uint16_t((r_->state & ~sign) | (back ? sign : 0));
    r_->*(along_x ? &ObjectRecord::x_speed : &ObjectRecord::y_speed) = r_->speed;
    r_->*(along_x ? &ObjectRecord::x_speed_fraction : &ObjectRecord::y_speed_fraction) = r_->speed_fraction;
    r_->step = step_towards(heading);
    r_->heading = uint16_t(heading);
}

void Machine::pick_lane() const {
    update_tile();
    uint16_t cell = r_->cell;
    // It stands at one end: it goes the way opposite to the first side that is open floor.
    for (Heading open : {Heading::Right, Heading::Left, Heading::Down, Heading::Up}) {
        if (cells::under(uint16_t(cell + step_towards(open))) & tile::Solid) continue;
        Heading way = open == Heading::Right ? Heading::Left : open == Heading::Left ? Heading::Right
                    : open == Heading::Down  ? Heading::Up : Heading::Down;
        set_course(way);
        // The lane is the run of solid cells. (With none the original leaves this number.)
        uint16_t end = 0x6C;
        for (uint16_t next = uint16_t(cell + r_->step); cells::tile(next) & tile::Solid;
             next = uint16_t(next + r_->step))
            end = next;
        r_->target = end;
        g_state->enemies.lane_end = end;
        return;
    }
}

void Machine::arrive() const {
    if ((r_->move & kAtEnd) || r_->cell != target_cell()) return;
    stage::CellCentre at = stage::Map::centre(r_->cell);
    uint16_t bits = r_->heading;
    if (!(bits & 0x0F)) return;
    Heading heading = heading_of(bits);
    bool along_x = heading == Heading::Right || heading == Heading::Left;
    uint16_t &position = along_x ? r_->x : r_->y;
    const uint16_t centre = along_x ? at.x : at.y;
    bool forward = heading == Heading::Right || heading == Heading::Down;
    if (forward ? position < centre : centre < position) return;
    position = centre & kCoordinate;
    r_->move |= kAtEnd;
    r_->*(along_x ? &ObjectRecord::x_speed : &ObjectRecord::y_speed) = 0;
    r_->*(along_x ? &ObjectRecord::x_speed_fraction : &ObjectRecord::y_speed_fraction) = 0;
}

void Machine::walk_aboard() const {
    Object p = first_player();
    uint16_t way = rom::boarding_direction(r_->heading);
    bool there = way & 0x100   ? p->x >= r_->x
                 : way & 0x200 ? r_->x >= p->x
                 : way & 0x400 ? p->y >= r_->y
                 : way & 0x800 ? r_->y >= p->y
                               : false;
    if (!there) return;
    p->x = r_->x;
    p->y = r_->y;
    r_->move |= kAboard | kCarrying;
    r_->count = 1;
    p->louie = ptr();
    stop_speeds(p);
}

void Machine::walk_ashore() const {
    Object p = first_player();
    uint16_t heading = r_->heading;
    uint16_t gone = heading & 1   ? uint16_t(p->x - r_->x)
                    : heading & 2 ? uint16_t(r_->x - p->x)
                    : heading & 4 ? uint16_t(p->y - r_->y)
                    : heading & 8 ? uint16_t(r_->y - p->y)
                                  : 0;
    if (gone < kStepAside) return;
    p->mode &= uint16_t(~player::mode::Absent);
    r_->count = 1;
    r_->move &= 0xF00F;
}

void Machine::passenger_tick() const {
    Object p = first_player();
    uint16_t heading = r_->heading;
    if (r_->move & kAboard) {
        if (r_->move & kLeaving) {
            walk_ashore();
            return;
        }
        // Pressing on the way the shuttle went, the player gets off.
        uint16_t pad = p->pad;
        if (!(uint16_t(pad >> 8 | pad << 8) & heading)) return;
        r_->move = uint16_t((r_->move & ~kCarrying) | kLeaving);
        r_->count = kForever;
        player_walks(heading, rom::leaving_state(heading));
        return;
    }
    if (r_->move & kBoarding) walk_aboard();
    if (p->mount & kRides) return;
    if (p->status & 1) return;
    if (uint16_t(r_->cell + r_->step) != p->cell) return;
    if (!(rom::boarding_direction(heading) & p->pad)) return;
    p->pad &= uint16_t(~kPadDirections);
    r_->move |= kBoarding;
    r_->count = kForever;
    p->mode |= player::mode::Absent;
    player_walks(heading, rom::boarding_state(heading));
    if (horizontal(heading)) p->y = r_->y;
    else p->x = r_->x;
}

void Machine::update_shuttle() const {
    move_and_tile();
    r_->started = kMoves;
    if (r_->move & kCarrying) {
        first_player()->x = r_->x;
        first_player()->y = r_->y;
    }
    if (!(r_->move & kSetUp)) {
        r_->move |= kSetUp;
        r_->count = kShuttleRest;
        pick_lane();
    }
    arrive();
    if (!(r_->move & kAtEnd)) return;
    passenger_tick();
    if (!still_counting(r_->count)) r_->move &= 0x0FF0;   // off again
}

// ---------------------------------------------------------------------------------------------
// $9D / $DD: the track block

void Machine::pick_track() const {
    update_tile();
    uint16_t cell = r_->cell, track = g_state->enemies.track_code;
    for (Heading way : {Heading::Right, Heading::Left, Heading::Down, Heading::Up}) {
        uint16_t end = uint16_t(cell + step_towards(way));
        if (cells::under(end) != track) continue;
        set_course(way);
        while (cells::under(uint16_t(end + r_->step)) == track) end = uint16_t(end + r_->step);
        r_->target = end;
        g_state->enemies.lane_end = end;
        return;
    }
}

void Machine::block_track() const {
    uint16_t cell = r_->cell, heading = r_->heading;
    cells::tile(cell) = kTrackBlock;
    uint16_t behind = uint16_t(cell - step_towards(heading_of(heading)));
    if ((cells::tile(behind) & kTileCode) == kTrack) cells::tile(behind) = kTrack;
}

bool Machine::player_in_front() const {
    Object p = first_player();
    auto near = [&](ObjectRecord::Word field) {
        uint16_t d = uint16_t(r_->*field - p->*field);
        return (d & 0x8000 ? uint16_t(-d) : d) < kPushReach;
    };
    if (uint16_t(r_->cell + r_->step) != p->cell) return false;
    return (r_->heading >= uint16_t(Heading::Down) || near(&ObjectRecord::x)) && near(&ObjectRecord::y);
}

void Machine::push_player() const {
    Object p = first_player();
    bool on_track = p->tile == kTrack;
    if (on_track && (p->mount & kPushed)) return;
    if (!on_track || !player_in_front()) {
        p->x_pull = p->x_pull_fraction = 0;
        p->y_pull = p->y_pull_fraction = 0;
        p->mount &= uint16_t(~kPushed);
        return;
    }
    p->mount |= kPushed;
    uint16_t heading = r_->heading;
    p->pad = uint16_t(heading << 1);
    p->pad_copy = uint16_t(heading << 1);
    uint16_t wanted = uint16_t(heading << 8 | heading >> 8);    // as pad direction bits
    p->pulled_to = wanted;
    bool along_x = wanted < 0x400;
    g_state->player.pad_mask = along_x ? 0xFCFF : 0xF3FF;
    p->*(along_x ? &ObjectRecord::x_pull : &ObjectRecord::y_pull) = r_->speed;
    p->*(along_x ? &ObjectRecord::x_pull_fraction : &ObjectRecord::y_pull_fraction) = r_->speed_fraction;
}

void Machine::update_track_block() const {
    move_and_tile();
    block_track();
    if (!(r_->move & kSetUp)) {
        r_->move = kSetUp | 0x4000;
        g_state->enemies.track_code = kTrack;
        r_->count = 2;
        pick_track();
    }
    arrive();
    if ((r_->move & kAtEnd) && !still_counting(r_->count)) r_->move = 0;
    push_player();
}

// ---------------------------------------------------------------------------------------------
// $9E / $DE: the lift-off

void Machine::update_lift_off() const {
    move_and_tile();
    uint16_t state = r_->move;
    if (state & kArrived) {
        if (r_->timer == kAnimationOver) r_->state = 0;
    } else if (state & kRising) {
        if (r_->count != r_->cell) return;               // (+$C2: here the cell it rises to)
        r_->y_speed = 0;
        r_->animation_number = kArriveAnim;
        r_->animation_flags &= uint16_t(~uint16_t(AnimFlag::Restart));
        r_->move |= kArrived;
        sound::play(sound::Effect::LiftArrives);
    } else if (r_->timer == kAnimationOver) {
        r_->animation_number = kRiseAnim;
        r_->animation_flags &= uint16_t(~uint16_t(AnimFlag::Restart));
        r_->move |= kRising;
        r_->count = uint16_t(r_->cell - kRiseCells);
        r_->y_speed = 2;
        r_->state = uint16_t((r_->state & ~RunsLeft) | RunsUp);
    }
}

// ---------------------------------------------------------------------------------------------
// $9F / $DF: the furnace, and $A3 / $E3: the bomb it spits out

void Machine::spit_out(bombs::Bomb bomb) const {
    uint16_t animations = bomb.state() & bombs::state::AnimSet;
    if (auto spit = Object::allocate()) {
        spit->clear();
        (*spit)->state = kNewObject | RunsUp;
        (*spit)->flags = kLaunchedFlags;
        uint16_t below = uint16_t(r_->cell + kBelow);
        (*spit)->cell = below;
        (*spit)->target = below;
        stage::CellCentre at = stage::Map::centre(below);
        (*spit)->x = at.x;
        (*spit)->y = at.y;
        (*spit)->kind = kSpitKind;
        (*spit)->y_speed = 1;
        spit->use_default_animation();
        (*spit)->pulled_bomb = bomb.ptr();
        (*spit)->carried_set = animations;
        (*spit)->animation_number = rom::carried_bomb_sprite(animations);
        (*spit)->spit_count = kSpitFrames;
    }
    uint16_t cell = bomb.cell();
    bomb.state() |= bombs::state::Frozen;
    stage::Map::restore(cell, bomb.gfx());
    cells::tile(cell) = cells::tile(cell) | tile::Occupied;
    r_->animation_number = kFurnaceGulpAnim;
    r_->animation_flags = 0;
}

void Machine::update_furnace() const {
    drift();
    update_tile();
    uint16_t machine = g_state->stage.furnace;
    if (machine & kFurnaceLit) {
        if (r_->animation_number == kFurnaceLitAnim) return;
        r_->animation_number = kFurnaceLitAnim;
        r_->animation_flags = 0;
        return;
    }
    if ((machine & kFurnaceDone) || !bombs::listed(0)) return;
    uint16_t below = uint16_t(r_->cell + kBelow);
    r_->count = below;                                    // (+$C2: here the cell it feeds from)
    if (cells::tile(below) != tile::BombTicking) return;
    for (int i = 0; auto bomb = bombs::listed(i); i++)
        if (bomb->cell() == below && !(bomb->state() & (bombs::state::Exploding | bombs::state::Frozen))) {
            spit_out(*bomb);
            return;
        }
}

void Machine::update_spat_bomb() const {
    move_and_tile();
    if (still_counting(r_->spit_count)) return;
    r_->y_speed = 0;
    r_->state = 0;
    note_gfx_cell();
    bombs::Bomb bomb(r_->pulled_bomb);
    MovingBomb(ptr()).put_down_bomb(bomb);
    MovingBomb::work_out_blast(bomb);
    bomb.state() |= bombs::state::TicksAlways;
    bomb.fuse() = 1;
}

// ---------------------------------------------------------------------------------------------
// $A2 / $E2: a push block on its way to the next cell

void Machine::start_pushing() const {
    r_->move |= kSetUp;
    uint16_t from = r_->cell, to = uint16_t(from + r_->push_step);
    r_->push_from = from;
    cells::tile(from) = kMovingBlock;
    cells::under(from) = kMovingBlock;
    r_->push_to = to;
    r_->covered = cells::tile(to);
    cells::tile(to) = kMovingBlock;
    cells::under(to) = kMovingBlock;
    uint16_t gfx = note_gfx_cell();
    cells::picture(gfx) = kFloorGfx;
    cells::first_picture(gfx) = kFloorGfx;
    uint16_t side = r_->push_side;
    r_->state = uint16_t((r_->state & 0xFFF0) | rom::push_state(side));
    r_->x_speed_fraction = rom::push_speed_x(side);
    r_->y_speed_fraction = rom::push_speed_y(side);
}

void Machine::settle_block() const {
    if (r_->timer != kAnimationOver) return;
    uint16_t gfx = note_gfx_cell(), cell = r_->cell;
    bool filled = r_->covered == tile::Hole;
    cells::tile(cell) = filled ? tile::Empty : kPushBlockTile;
    cells::under(cell) = filled ? tile::Empty : kPushBlockTile;
    cells::picture(gfx) = filled ? kFloorGfx : kPushBlockGfx;
    cells::first_picture(gfx) = filled ? kFloorGfx : kPushBlockGfx;
    r_->state = 0;
}

void Machine::update_push_block() const {
    move_and_tile();
    uint16_t state = r_->move;
    if (!(state & kSetUp)) {
        start_pushing();
        state = 0;
    }
    if (state & kSettling) {
        settle_block();
    } else if (state & kAtNextCell) {
        if (!near_cell_centre(kSettleTolerance)) return;
        r_->move |= kSettling;
        stage::CellCentre at = stage::Map::centre(r_->cell);
        r_->x = at.x;
        r_->y = at.y;
        r_->x_speed_fraction = 0;
        r_->y_speed_fraction = 0;
        r_->animation_number = r_->covered == tile::Hole ? kFillAnim : kStopAnim;
        r_->animation_flags &= uint16_t(~uint16_t(AnimFlag::Restart));
    } else if (r_->cell == r_->push_to) {                 // it has left the cell it came from
        r_->move |= kAtNextCell;
        cells::tile(r_->push_from) = tile::Empty;
        cells::under(r_->push_from) = tile::Empty;
    }
}

}  // namespace enemy
