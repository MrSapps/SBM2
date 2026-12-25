// The chase every chaser type shares: legs towards the player from cell centre to cell centre, and a
// detour round what blocks one (C1:8843-9010).
#include "enemies.hpp"
#include "enemy_fields.hpp"
#include "tiles.hpp"

namespace enemy {
namespace {

constexpr uint16_t kAimCopy = 0xCE;               // the aim a leg was started with
constexpr uint16_t kAimMask = 0x000F;
constexpr uint16_t kHorizontalAim = 0x0003;       // the Right and Left bits
constexpr uint16_t kVerticalAim = 0x000C;         // the Down and Up bits
constexpr uint16_t kDefaultAim = 0x000A;          // up and left
// The chaser's state word (+$D0): the aim in the low nibble and the progress of its leg.
constexpr uint16_t kLegStarted = 0x0020;
constexpr uint16_t kStepDone = 0x0040;            // the step towards the target cell is finished
constexpr uint16_t kDetouring = 0x4000;           // a detour has been started
constexpr uint16_t kDetourDue = 0x8000;           // the leg is over: detour
constexpr uint16_t kDetourOver = 0x1FDF;          // what stays of the state when a detour is over
constexpr uint16_t kStepDoneAndChasing = 0x00C0;  // a walker that chases from its first move on
constexpr uint16_t kRowSide = 0xDC;               // detour side along the row (0: right, 1: left)
constexpr uint16_t kColumnSide = 0xDE;            // ... and along the column (0: down, 1: up)
constexpr uint16_t kDetourLegs = 0xCC;            // legs a detour may still go
constexpr uint16_t kFirstDetourLegs = 3;
constexpr uint32_t kRandomRow = 0x000402;         // the random words the detour sides come from
constexpr uint32_t kRandomColumn = 0x000400;

bool blocked_tile(uint16_t tile) { return tile == tile::BombTicking || (tile & tile::Solid); }

}  // namespace

bool Enemy::chasing() const { return u16(field::Chase) & kChases; }

void Enemy::chase_for_good() const { u16(field::Chase) = u16(field::Chase) | kChases; }

void Enemy::walk_then_chase() const {
    u16(field::Chase) = u16(field::Chase) | kStepDoneAndChasing;
    walk();
}

void Enemy::face_heading(const HeadingAnims &anims, Action action) const {
    uint16_t heading = u16(off_heading);
    if (heading == u16(field::FacingShown)) return;
    u16(field::FacingShown) = heading;
    u16(AnimFlags) = u16(AnimFlags) & ~kRestartAnim;
    if (action == Action::Restart) u16(off_action) = 0;
    u16(AnimNumber) = heads(Heading::Right) ? anims.right
                    : heads(Heading::Left)  ? anims.left
                    : heads(Heading::Down)  ? anims.down
                                            : anims.up;
}

void Enemy::start_leg() const {
    uint16_t aim = u16(field::Chase) & kAimMask;
    if (aim == 0) {                                          // on top of the player: up and left
        u16(field::Chase) = uint16_t(u16(field::Chase) | kDefaultAim);
        u16(kAimCopy) = kDefaultAim;
        aim = kDefaultAim;
    }
    if (!(aim & kVerticalAim)) return start_leg_horizontal();
    if (!(u16(field::Chase) & kHorizontalAim)) return start_leg_vertical();
    Object player = first_player();
    // (the original takes the absolute value of the 16-bit difference as a signed number)
    auto distance = [](uint16_t a, uint16_t b) {
        uint16_t d = uint16_t(a - b);
        return (d & 0x8000) ? uint16_t(-d) : d;
    };
    uint16_t dy = distance(u16(Y), player.u16(Y)), dx = distance(u16(X), player.u16(X));
    if (dx < dy) start_leg_vertical(); else start_leg_horizontal();
}

void Enemy::start_leg_horizontal() const {
    stop_y();
    stop_x();
    clear_fractions();
    u16(XSpeed) = u16(off_speed);
    u16(XSpeedFrac) = u16(off_speed_frac);
    u16(State) = u16(State) & ~(RunsLeft | RunsUp);
    uint16_t step = kRowStep;
    if (u16(field::Chase) & uint16_t(Heading::Left)) {
        u16(State) = u16(State) | RunsLeft;
        step = uint16_t(-kRowStep);
    }
    u16(off_step) = step;
    u16(off_target) = uint16_t(step + u16(Cell));
    u16(off_heading) = u16(field::Chase) & (uint16_t(Heading::Right) | uint16_t(Heading::Left));
}

void Enemy::start_leg_vertical() const {
    stop_y();
    stop_x();
    clear_fractions();
    u16(YSpeed) = u16(off_speed);
    u16(YSpeedFrac) = u16(off_speed_frac);
    u16(State) = u16(State) & ~(RunsLeft | RunsUp);
    uint16_t step = kColumnStep;
    if (u16(field::Chase) & uint16_t(Heading::Up)) {
        u16(State) = u16(State) | RunsUp;
        step = uint16_t(-kColumnStep);
    }
    u16(off_step) = step;
    u16(off_target) = uint16_t(step + u16(Cell));
    u16(off_heading) = u16(field::Chase) & kVerticalAim;
}

void Enemy::choose_detour_sides() const {
    uint16_t heading = u16(off_heading);
    if (moves_horizontally()) {
        u16(kRowSide) = heading & uint16_t(Heading::Right) ? 1 : 0;
        u16(kColumnSide) = wram::u16(kRandomColumn) & 1;
    } else {
        u16(kColumnSide) = heading & uint16_t(Heading::Down) ? 1 : 0;
        u16(kRowSide) = wram::u16(kRandomRow) & 1;
    }
}

namespace {
// The side step of a detour on an axis: +-2 along the row, +-$80 along the column.
uint16_t side_step(const Enemy &e, Axis axis) {
    return axis == Axis::Row ? (e.u16(kRowSide) ? uint16_t(-kRowStep) : kRowStep)
                             : (e.u16(kColumnSide) ? uint16_t(-kColumnStep) : kColumnStep);
}
}  // namespace

void Enemy::turn_to(Axis axis) const {
    uint16_t step = side_step(*this, axis);
    bool back = step & 0x8000;
    Heading heading = axis == Axis::Row ? (back ? Heading::Left : Heading::Right)
                                        : (back ? Heading::Up : Heading::Down);
    u16(off_heading) = uint16_t(heading);
    u16(off_step) = step;
    u16(off_target) = uint16_t(u16(Cell) + step);
    set_velocity();
}

bool Enemy::turn_aside() const {
    // A walker on the row tries the column first, one on the column the row.
    Axis first = moves_horizontally() ? Axis::Column : Axis::Row;
    Axis second = first == Axis::Row ? Axis::Column : Axis::Row;
    for (Axis axis : {first, second}) {
        uint16_t step = side_step(*this, axis);
        if (blocked_tile(wram::tile(uint16_t(u16(Cell) + step)))) continue;
        if (u16(off_step) != step) {
            stop_at_cell_centre();
            turn_to(axis);
        }
        return true;
    }
    return false;
}

void Enemy::first_detour_move() const {
    // Aside along the other axis when that side is free, else along its own.
    Axis other = moves_horizontally() ? Axis::Column : Axis::Row;
    Axis own = other == Axis::Row ? Axis::Column : Axis::Row;
    bool free = !blocked_tile(wram::tile(uint16_t(u16(Cell) + side_step(*this, other))));
    turn_to(free ? other : own);
}

void Enemy::start_detour() const {
    u16(field::Chase) |= kDetouring;
    choose_detour_sides();
    first_detour_move();
    u16(kDetourLegs) = kFirstDetourLegs;
}

bool Enemy::detour_step() const {
    Reach r = reach();
    if (r == Reach::NotThere || r == Reach::NotCentred) return false;
    if (r == Reach::Centred && turn_aside()) {
        uint16_t legs = u16(kDetourLegs);
        if (legs > 1) {
            u16(kDetourLegs) = uint16_t(legs - 1);
            if (try_continue()) return false;
        }
    }
    stop_at_cell_centre();
    return true;
}

void Enemy::detour() const {
    if (!(u16(field::Chase) & kDetouring)) start_detour();
    if (detour_step()) u16(field::Chase) &= kDetourOver;
}

void Enemy::chase_leg() const {
    Reach r = reach();
    if (r == Reach::NotThere || r == Reach::NotCentred) return;
    if (r == Reach::Centred && try_continue()) {
        aim_at_player();
        if ((u16(field::Chase) & kAimMask) == u16(kAimCopy)) return;   // the player is on the same side
    }
    u16(off_wait) = 0;
    stop_at_cell_centre();
    u16(field::Chase) |= kDetourDue;
}

void Enemy::chase_update() const {
    if (!(u16(field::Chase) & kStepDone)) {
        if (finish_step() == StepResult::Walking) {
            set_velocity();
            return;
        }
        u16(field::Chase) |= kStepDone;
    }
    if (u16(field::Chase) & kDetourDue) return detour();
    if (!(u16(field::Chase) & kLegStarted)) {
        u16(field::Chase) |= kLegStarted;
        aim_at_player();
        u16(kAimCopy) = u16(field::Chase) & kAimMask;
        start_leg();
    }
    chase_leg();
}

}  // namespace enemy
