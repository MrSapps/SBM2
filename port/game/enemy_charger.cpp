// The charger $81.
#include "enemy_charger.hpp"
#include "enemy_fields.hpp"

namespace enemy {
namespace {

constexpr Move kKeepAllButMoving = Move(0x7FFF);    // what stays of the move flags when a watch stops
constexpr uint16_t kChargeRange = 6;                // cells it looks along
constexpr uint16_t kChargeWait = 0xCA;              // frames it stands before the charge ...
constexpr uint16_t kChargeWaitFrames = 0x20;        // ... 32
constexpr uint16_t kChargeXSpeed = 0xCC, kChargeXSpeedFrac = 0xCE;   // the charge's speed, along x ...
constexpr uint16_t kChargeYSpeed = 0xDC, kChargeYSpeedFrac = 0xDE;   // ... and y
constexpr uint16_t kChargeSpeed = 1, kChargeSpeedFrac = 0x8000;      // 1.5 px a frame
constexpr uint16_t kChargeAction = 1;

}  // namespace

void Charger::set_off_charge(Axis axis, uint16_t step) const {
    stop_y();
    stop_x();
    u16(XFrac) = 0;
    u16(YFrac) = 0;
    bool row = axis == Axis::Row;
    u16(row ? kChargeXSpeed : kChargeYSpeed) = kChargeSpeed;
    u16(row ? kChargeXSpeedFrac : kChargeYSpeedFrac) = kChargeSpeedFrac;
    u16(row ? kChargeYSpeed : kChargeXSpeed) = 0;
    u16(row ? kChargeYSpeedFrac : kChargeXSpeedFrac) = 0;
    u16(kChargeWait) = kChargeWaitFrames;
    set_move_flags(move_flags() | Move::Charging);
    u16(AnimFlags) &= uint16_t(~kRestartAnim);
    u16(off_action) = kChargeAction;
    u16(off_step) = step;
    u16(State) &= uint16_t(~(RunsLeft | RunsUp));
    // Right / down, or (a step back) left / up with the sign of that axis in State.
    bool back = step & 0x8000;
    Heading h = row ? (back ? Heading::Left : Heading::Right) : (back ? Heading::Up : Heading::Down);
    if (back) u16(State) |= row ? RunsLeft : RunsUp;
    u16(AnimNumber) = kChaseAnims.of(h);
    u16(off_heading) = uint16_t(h);
}

bool Charger::look_to_charge() const {
    auto sight = look_for_player(wram::u16(kSightRangeWord), wram::u16(kSightFlagsWord) & kSightThroughWalls,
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
        uint16_t wait = u16(kChargeWait);
        // (A wait that runs out is not written back: it stays 1.)
        if (wait && --wait) {
            u16(kChargeWait) = wait;
            return;
        }
        u16(XSpeed) = u16(kChargeXSpeed);
        u16(XSpeedFrac) = u16(kChargeXSpeedFrac);
        u16(YSpeed) = u16(kChargeYSpeed);
        u16(YSpeedFrac) = u16(kChargeYSpeedFrac);
        set_move_flags(move_flags() | Move::Rushing);
    }
    move_step();
}

void Charger::update() const {
    flame_and_tick();
    if (frozen_by_hurt()) return;
    if (moving() && has(Move::Charging)) return charge_step();
    if (moving()) {
        wram::u16(kSightRangeWord) = kChargeRange;
        wram::u16(kSightFlagsWord) = 0;
        return watch_step();
    }
    walk();
}

}  // namespace enemy
