// The chase every chaser type shares: legs towards the player from cell centre to cell centre, and a
// detour round what blocks one.
#include "enemies.hpp"
#include "enemy_fields.hpp"
#include "tiles.hpp"
#include "cells.hpp"

namespace enemy {
namespace {

constexpr uint16_t kAimMask = 0x000F;
constexpr uint16_t kHorizontalAim = 0x0003;       // the Right and Left bits
constexpr uint16_t kVerticalAim = 0x000C;         // the Down and Up bits
constexpr uint16_t kDefaultAim = 0x000A;          // up and left
// The chaser's state word (`chase`): the aim in the low nibble and the progress of its leg.
constexpr uint16_t kLegStarted = 0x0020;
constexpr uint16_t kStepDone = 0x0040;            // the step towards the target cell is finished
constexpr uint16_t kDetouring = 0x4000;           // a detour has been started
constexpr uint16_t kDetourDue = 0x8000;           // the leg is over: detour
constexpr uint16_t kDetourOver = 0x1FDF;          // what stays of the state when a detour is over
constexpr uint16_t kStepDoneAndChasing = 0x00C0;  // a walker that chases from its first move on
constexpr uint16_t kFirstDetourLegs = 3;

bool blocked_tile(uint16_t tile) { return tile == tile::BombTicking || (tile & tile::Solid); }

}  // namespace

bool Enemy::chasing() const { return r_->chase & kChases; }

void Enemy::chase_for_good() const { r_->chase = r_->chase | kChases; }

void Enemy::walk_then_chase() const {
    r_->chase = r_->chase | kStepDoneAndChasing;
    walk();
}

void Enemy::face_heading(const HeadingAnims &anims, Action action) const {
    uint16_t heading = r_->heading;
    if (heading == r_->facing_shown) return;
    r_->facing_shown = heading;
    r_->animation_flags = r_->animation_flags & ~kRestartAnim;
    if (action == Action::Restart) r_->action = 0;
    r_->animation_number = heads(Heading::Right) ? anims.right
                    : heads(Heading::Left)  ? anims.left
                    : heads(Heading::Down)  ? anims.down
                                            : anims.up;
}

void Enemy::start_leg() const {
    uint16_t aim = r_->chase & kAimMask;
    if (aim == 0) {                                          // on top of the player: up and left
        r_->chase = uint16_t(r_->chase | kDefaultAim);
        r_->aim_copy = kDefaultAim;
        aim = kDefaultAim;
    }
    if (!(aim & kVerticalAim)) return start_leg_horizontal();
    if (!(r_->chase & kHorizontalAim)) return start_leg_vertical();
    Object player = first_player();
    // (the original takes the absolute value of the 16-bit difference as a signed number)
    auto distance = [](uint16_t a, uint16_t b) {
        uint16_t d = uint16_t(a - b);
        return (d & 0x8000) ? uint16_t(-d) : d;
    };
    uint16_t dy = distance(r_->y, player->y), dx = distance(r_->x, player->x);
    if (dx < dy) start_leg_vertical(); else start_leg_horizontal();
}

void Enemy::start_leg_horizontal() const {
    stop_y();
    stop_x();
    clear_fractions();
    r_->x_speed = r_->speed;
    r_->x_speed_fraction = r_->speed_fraction;
    r_->state = r_->state & ~(RunsLeft | RunsUp);
    uint16_t step = kRowStep;
    if (r_->chase & uint16_t(Heading::Left)) {
        r_->state = r_->state | RunsLeft;
        step = uint16_t(-kRowStep);
    }
    r_->step = step;
    r_->target = uint16_t(step + r_->cell);
    r_->heading = r_->chase & (uint16_t(Heading::Right) | uint16_t(Heading::Left));
}

void Enemy::start_leg_vertical() const {
    stop_y();
    stop_x();
    clear_fractions();
    r_->y_speed = r_->speed;
    r_->y_speed_fraction = r_->speed_fraction;
    r_->state = r_->state & ~(RunsLeft | RunsUp);
    uint16_t step = kColumnStep;
    if (r_->chase & uint16_t(Heading::Up)) {
        r_->state = r_->state | RunsUp;
        step = uint16_t(-kColumnStep);
    }
    r_->step = step;
    r_->target = uint16_t(step + r_->cell);
    r_->heading = r_->chase & kVerticalAim;
}

void Enemy::choose_detour_sides() const {
    uint16_t heading = r_->heading;
    if (moves_horizontally()) {
        r_->row_side = heading & uint16_t(Heading::Right) ? 1 : 0;
        r_->column_side = g_state->random.numbers[0] & 1;
    } else {
        r_->column_side = heading & uint16_t(Heading::Down) ? 1 : 0;
        r_->row_side = g_state->random.numbers[1] & 1;
    }
}

namespace {
// The side step of a detour on an axis: +-2 along the row, +-0x80 along the column.
uint16_t side_step(const Enemy &e, Axis axis) {
    return axis == Axis::Row ? (e->row_side ? uint16_t(-kRowStep) : kRowStep)
                             : (e->column_side ? uint16_t(-kColumnStep) : kColumnStep);
}
}  // namespace

void Enemy::turn_to(Axis axis) const {
    uint16_t step = side_step(*this, axis);
    bool back = step & 0x8000;
    Heading heading = axis == Axis::Row ? (back ? Heading::Left : Heading::Right)
                                        : (back ? Heading::Up : Heading::Down);
    r_->heading = uint16_t(heading);
    r_->step = step;
    r_->target = uint16_t(r_->cell + step);
    set_velocity();
}

bool Enemy::turn_aside() const {
    // A walker on the row tries the column first, one on the column the row.
    Axis first = moves_horizontally() ? Axis::Column : Axis::Row;
    Axis second = first == Axis::Row ? Axis::Column : Axis::Row;
    for (Axis axis : {first, second}) {
        uint16_t step = side_step(*this, axis);
        if (blocked_tile(cells::tile(uint16_t(r_->cell + step)))) continue;
        if (r_->step != step) {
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
    bool free = !blocked_tile(cells::tile(uint16_t(r_->cell + side_step(*this, other))));
    turn_to(free ? other : own);
}

void Enemy::start_detour() const {
    r_->chase |= kDetouring;
    choose_detour_sides();
    first_detour_move();
    r_->detour_legs = kFirstDetourLegs;
}

bool Enemy::detour_step() const {
    Reach r = reach();
    if (r == Reach::NotThere || r == Reach::NotCentred) return false;
    if (r == Reach::Centred && turn_aside()) {
        uint16_t legs = r_->detour_legs;
        if (legs > 1) {
            r_->detour_legs = uint16_t(legs - 1);
            if (try_continue()) return false;
        }
    }
    stop_at_cell_centre();
    return true;
}

void Enemy::detour() const {
    if (!(r_->chase & kDetouring)) start_detour();
    if (detour_step()) r_->chase &= kDetourOver;
}

void Enemy::chase_leg() const {
    Reach r = reach();
    if (r == Reach::NotThere || r == Reach::NotCentred) return;
    if (r == Reach::Centred && try_continue()) {
        aim_at_player();
        if ((r_->chase & kAimMask) == r_->aim_copy) return;   // the player is on the same side
    }
    r_->wait = 0;
    stop_at_cell_centre();
    r_->chase |= kDetourDue;
}

void Enemy::chase_update() const {
    if (!(r_->chase & kStepDone)) {
        if (finish_step() == StepResult::Walking) {
            set_velocity();
            return;
        }
        r_->chase |= kStepDone;
    }
    if (r_->chase & kDetourDue) return detour();
    if (!(r_->chase & kLegStarted)) {
        r_->chase |= kLegStarted;
        aim_at_player();
        r_->aim_copy = r_->chase & kAimMask;
        start_leg();
    }
    chase_leg();
}

}  // namespace enemy
