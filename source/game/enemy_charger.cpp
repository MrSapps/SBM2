// The charger 0x81.
#include "enemy_charger.hpp"
#include "enemy_fields.hpp"

namespace enemy {
namespace {

constexpr Move kKeepAllButMoving = Move(0x7FFF);    // what stays of the move flags when a watch stops
constexpr uint16_t kChargeRange = 6;                // cells it looks along
constexpr uint16_t kChargeWaitFrames = 0x20;        // ... 32
constexpr uint16_t kChargeSpeed = 1, kChargeSpeedFrac = 0x8000;      // 1.5 px a frame
constexpr uint16_t kChargeAction = 1;

}  // namespace

void Charger::set_off_charge(Axis axis, uint16_t step) const {
    stop_y();
    stop_x();
    r_->x_fraction = 0;
    r_->y_fraction = 0;
    bool row = axis == Axis::Row;
    r_->*(row ? &ObjectRecord::charge_x_speed : &ObjectRecord::charge_y_speed) = kChargeSpeed;
    r_->*(row ? &ObjectRecord::charge_x_speed_fraction : &ObjectRecord::charge_y_speed_fraction) = kChargeSpeedFrac;
    r_->*(row ? &ObjectRecord::charge_y_speed : &ObjectRecord::charge_x_speed) = 0;
    r_->*(row ? &ObjectRecord::charge_y_speed_fraction : &ObjectRecord::charge_x_speed_fraction) = 0;
    r_->charge_wait = kChargeWaitFrames;
    set_move_flags(move_flags() | Move::Charging);
    r_->animation_flags &= uint16_t(~kRestartAnim);
    r_->action = kChargeAction;
    r_->step = step;
    r_->state &= uint16_t(~(RunsLeft | RunsUp));
    // Right / down, or (a step back) left / up with the sign of that axis in State.
    bool back = step & 0x8000;
    Heading h = row ? (back ? Heading::Left : Heading::Right) : (back ? Heading::Up : Heading::Down);
    if (back) r_->state |= row ? RunsLeft : RunsUp;
    r_->animation_number = kChaseAnims.of(h);
    r_->heading = uint16_t(h);
}

bool Charger::look_to_charge() const {
    auto sight = look_for_player(g_state->enemies.sight_range, g_state->enemies.sight_flags & kSightThroughWalls,
                                 Note::Target);
    if (!sight) return false;
    set_off_charge(sight->axis, sight->step);
    return true;
}

void Charger::watch_step() const {
    Reach r = reach();
    if (r == Reach::NotThere || r == Reach::NotCentred) return;
    if (r == Reach::Centred && (look_to_charge() || try_continue())) return;
    stop_for_a_while(kKeepAllButMoving, kStandStill);
}

void Charger::charge_step() const {
    if (!has(Move::Rushing)) {
        uint16_t wait = r_->charge_wait;
        // (A wait that runs out is not written back: it stays 1.)
        if (wait && --wait) {
            r_->charge_wait = wait;
            return;
        }
        r_->x_speed = r_->charge_x_speed;
        r_->x_speed_fraction = r_->charge_x_speed_fraction;
        r_->y_speed = r_->charge_y_speed;
        r_->y_speed_fraction = r_->charge_y_speed_fraction;
        set_move_flags(move_flags() | Move::Rushing);
    }
    move_step();
}

void Charger::update() const {
    flame_and_tick();
    if (frozen_by_hurt()) return;
    if (moving() && has(Move::Charging)) return charge_step();
    if (moving()) {
        g_state->enemies.sight_range = kChargeRange;
        g_state->enemies.sight_flags = 0;
        return watch_step();
    }
    walk();
}

}  // namespace enemy
