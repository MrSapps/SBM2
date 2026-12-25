// The player's motion: what the pad and the floor do to its speed each frame (C0:C01C and below).
// The speeds only; moving by them is the generic object move. Also used by the pad-driven objects
// that share the layout (a thawed enemy, the demo players).
#include "dead_scratch.h"
#include "objects.hpp"
#include "player.hpp"
#include "wram.hpp"

extern "C" {
#include "hook.h"

// The tables in the ROM that only this file reads.
namespace rom {
// Player speeds per speed level: whole pixels and fraction (the pad speeds), and for the eased
// stage the drive and the step it uses.
inline uint16_t player_speed(uint16_t level) { return wram::rom16(0xC5FB07u + level * 4u); }
inline uint16_t player_speed_frac(uint16_t level) { return wram::rom16(0xC5FB09u + level * 4u); }
inline uint16_t eased_drive(uint16_t level) { return wram::rom16(0xC5FB33u + level * 4u); }
inline uint16_t eased_step(uint16_t level) { return wram::rom16(0xC5FB35u + level * 4u); }
}  // namespace rom
}

namespace player {
namespace {

constexpr uint32_t kCurrentStage = 0x1A;          // world << 4 | stage - 1
constexpr uint32_t kGameMode = 0xB9;
constexpr uint32_t kPadMask = 0x7E5D80;           // pad bits a mount-bound player may use
constexpr uint32_t kSavedMotion = 0x7E5C2A;       // last frame's position and speed
constexpr uint16_t kStageEased = 1;               // the speed builds up and wears off
constexpr uint16_t kStageNoSteering = 2;          // the pad does not move the player

constexpr uint16_t kKindLatched = 0xFF00;         // Object::Kind: bits that hold the player still
constexpr uint16_t kPadOnMount = 0x0001;          // Mount bit: the pad is masked by kPadMask
constexpr uint16_t kLevelEased = 1;               // speed level of the eased stage
constexpr uint16_t kSpeedCap = 2;                 // whole pixels per frame while it eases

namespace pad {
constexpr uint16_t Horizontal = 0x0300, Vertical = 0x0C00;
}

// One axis of the eased motion. The state word (+0) holds a direction bit and a "braking" bit.
struct EasedAxis {
    uint16_t pad_mask;
    uint16_t speed, speed_frac, step;     // speed (whole, fraction) and the step it adds
    uint16_t drive;                       // where the step comes from
    uint16_t engaged;                     // bit of off::Engaged
    uint16_t held, saved_dir;             // the direction pushed, the direction bit it replaced
    uint16_t dir_bit, brake_bit;
    bool vertical;
};
constexpr EasedAxis kAxisX{pad::Horizontal, 0x14, 0x16, 0x26, off::DriveX, 0x8000, 0x54, 0xAE, 0x0001, 0x0004, false};
constexpr EasedAxis kAxisY{pad::Vertical, 0x1C, 0x1E, 0x2E, off::DriveY, 0x4000, 0xAC, 0xCE, 0x0002, 0x0008, true};

// One axis of the slide: the whole and fraction of the speed and of the step it grows by.
struct SlideAxis {
    uint16_t speed, speed_frac, step, step_frac;
    uint16_t dir_bit;                     // set while heading the far way (left / up)
    uint16_t grow_near, grow_far;         // off::Wanted bits that make the speed grow
};
constexpr SlideAxis kSlideX{0x14, 0x16, 0x20, 0x22, 0x0001, 0x0100, 0x0200};
constexpr SlideAxis kSlideY{0x1C, 0x1E, 0x30, 0x32, 0x0002, 0x0400, 0x0800};

// One axis of C0:C34D: the speed grows by the step while the slide pushes the way it goes, and
// wears off against it; going through zero turns it round.
void slide_axis(const Player &p, const SlideAxis &a) {
    bool far_way = p.u16(off::State) & a.dir_bit;
    auto pair = [&](uint16_t whole, uint16_t frac) {
        return uint32_t(p.u16(whole)) << 16 | p.u16(frac);
    };
    uint32_t speed = pair(a.speed, a.speed_frac);
    uint32_t step = pair(a.step, a.step_frac);
    uint16_t grows = far_way ? a.grow_far : a.grow_near;
    if (p.u16(off::Wanted) & grows) {
        speed += step;
    } else {
        uint32_t left = speed - step;
        if (int32_t(left) < 0) {              // gone through zero: the other way now
            p.u16(off::State) = p.u16(off::State) ^ a.dir_bit;
            left = step - speed;
        }
        speed = left;
    }
    p.u16(a.speed) = uint16_t(speed >> 16);
    p.u16(a.speed_frac) = uint16_t(speed);
}

// One axis of the eased motion (C0:C139, C0:C1E3): the pad pushes, and a push the other way
// brakes first.
void ease_axis(const Player &p, const EasedAxis &a) {
    uint16_t pushed = p.u16(off::Pad) & a.pad_mask;
    if (!pushed) {
        p.u16(a.step) = 0;
        p.u16(off::State) = (p.u16(off::State) & ~a.dir_bit) | p.u16(a.saved_dir);
        return;
    }
    if (!(p.u16(off::Engaged) & a.engaged)) {
        p.u16(off::Engaged) = p.u16(off::Engaged) | a.engaged;
        p.u16(a.held) = pushed;
        p.u16(a.saved_dir) = p.u16(off::State) & a.dir_bit;
    }
    p.u16(a.step) = p.u16(a.drive);
    if (p.u16(a.held) != pushed) {            // turned round: brake, then let go at a standstill
        if (!p.u16(a.speed)) {
            p.u16(off::Engaged) = p.u16(off::Engaged) & ~a.engaged;
            Object o(p.ptr());
            if (a.vertical) o.stop_y(); else o.stop_x();
        } else {
            p.u16(off::State) = p.u16(off::State) | a.brake_bit;
            p.u16(off::State) = (p.u16(off::State) & ~a.dir_bit) | p.u16(a.saved_dir);
        }
        return;
    }
    // (both axes clear the horizontal brake bit here; the original does)
    p.u16(off::State) = p.u16(off::State) & ~kAxisX.brake_bit;
}

// C0:C0E8  Unless it is braking, an eased speed stops at the cap.
void cap_axis(const Player &p, const EasedAxis &a) {
    if (p.u16(off::State) & a.brake_bit) return;
    if (p.u16(a.speed) < kSpeedCap) return;
    p.u16(a.speed) = kSpeedCap;
    p.u16(a.speed_frac) = 0;
    p.u16(a.step) = 0;
}

}  // namespace

// C0:C055  Remember where the player is and how fast it goes (the position and speed words, each
// stored fraction first).
void Player::save_motion() const {
    static constexpr struct { uint16_t from, to; } kCopies[] = {
        {0x10, 0x00}, {0x18, 0x04}, {0x14, 0x08}, {0x1C, 0x0C},
    };
    for (auto c : kCopies) {
        wram::u16(kSavedMotion + c.to) = u16(c.from + 2);
        wram::u16(kSavedMotion + c.to + 2) = u16(c.from);
    }
}

// C0:C290  The speeds the player moves at: from the table, by its level (a rider moves at level 1).
bool Player::rides() const { return !(wram::u16(kGameMode) & 0x8000) && (u16(off::Mount) & 0x8000); }

uint16_t Player::speed_level() const { return rides() ? 1 : u8(off::Level); }

void Player::pick_speed() const {
    uint16_t level = speed_level();
    u16(off::FastY) = u16(off::FastX) = rom::player_speed(level);
    u16(off::FastYFrac) = u16(off::FastXFrac) = rom::player_speed_frac(level);
}

// C0:C34D  The slide works on the speeds the pad asked for.
void Player::slide() const {
    if (u16(0x20) | u16(0x22)) slide_axis(*this, kSlideX);
    if (u16(0x30) | u16(0x32)) slide_axis(*this, kSlideY);
}

// C0:C2CE  The pad sets the speed along each axis (or stops it); then the slide works on it.
void Player::apply_input() const {
    if (wram::u16(kCurrentStage) == kStageEased) return;   // (that stage has its own motion)
    pick_speed();
    steer();
    slide();
}

void Player::steer() const {
    if (u16(off::Mount) & kPadOnMount) u16(off::Pad) = wram::u16(kPadMask) & u16(off::Pad);
    uint16_t pad = u16(off::Pad);
    bool vertical = pad & pad::Vertical, horizontal = pad & pad::Horizontal;
    u16(0x1C) = vertical ? u16(off::FastY) : 0;
    u16(0x1E) = vertical ? u16(off::FastYFrac) : 0;
    u16(0x14) = horizontal ? u16(off::FastX) : 0;
    u16(0x16) = horizontal ? u16(off::FastXFrac) : 0;
}

// C0:C09E  The eased stage: the speed builds up under the pad and wears off.
void Player::eased_motion() const {
    u8(off::Level) = uint8_t(kLevelEased);
    pick_speed();
    u16(off::DriveY) = u16(off::DriveX) = rom::eased_drive(kLevelEased);
    u16(off::EaseStep) = u16(off::SlideStep) = rom::eased_step(kLevelEased);
    ease_axis(*this, kAxisX);
    ease_axis(*this, kAxisY);
    cap_axis(*this, kAxisX);
    cap_axis(*this, kAxisY);
}

// C0:C01C
void Player::update_motion() const {
    if ((u16(Object::Kind) & kKindLatched) && !(u16(off::Mode) & mode::Untouchable)) return;
    if (u16(off::Mode) & mode::Absent) return;
    save_motion();
    uint16_t stage = wram::u16(kCurrentStage);
    if (stage == kStageNoSteering) return;
    if (stage == kStageEased) eased_motion();
    else apply_input();
}

// ---------------------------------------------------------------------------------------------
// What C0:C2CE leaves in the registers. Callers in asm (C0:01EE and everything above it) hand the
// registers on, so the adapter leaves what the last instruction of the original left. The routine
// ends in whichever slide step ran last, so the leftovers are worked out from the speeds as they
// stand when the slide starts.
namespace {

struct Carry { bool c, v; };

// The 16-bit add / subtract with carry, as the processor does them.
uint16_t adc16(uint16_t a, uint16_t b, Carry &f) {
    uint32_t r = uint32_t(a) + b + (f.c ? 1 : 0);
    f.v = (~(a ^ b) & (a ^ r) & 0x8000) != 0;
    f.c = r > 0xFFFF;
    return uint16_t(r);
}
uint16_t sbc16(uint16_t a, uint16_t b, Carry &f) { return adc16(a, uint16_t(~b), f); }

// What one axis of C0:C34D leaves: A = the high word of the new speed (or of the sum), Y = where
// that word lives, the carry and overflow of the last add or subtract, and N/Z of the last
// instruction that set them: the add when the speed grew, else the load of the offset the high
// word is stored through (so never zero or negative).
struct AxisEnd { uint16_t a, y; Carry f; bool flags_from_a; };

AxisEnd slide_axis_end(const Player &p, const SlideAxis &a) {
    uint16_t grows = (p.u16(off::State) & a.dir_bit) ? a.grow_far : a.grow_near;
    uint16_t speed_hi = p.u16(a.speed), speed_lo = p.u16(a.speed_frac);
    uint16_t step_hi = p.u16(a.step), step_lo = p.u16(a.step_frac);
    Carry f{false, false};
    if (p.u16(off::Wanted) & grows) {
        adc16(step_lo, speed_lo, f);
        return {adc16(step_hi, speed_hi, f), a.speed, f, true};
    }
    f.c = true;
    sbc16(speed_lo, step_lo, f);
    uint16_t hi = sbc16(speed_hi, step_hi, f);
    if (hi & 0x8000) {                      // through zero: worked out again the other way round
        f.c = true;
        sbc16(step_lo, speed_lo, f);
        hi = sbc16(step_hi, speed_hi, f);
    }
    return {hi, a.speed, f, false};
}

constexpr uint16_t kStepYLow = 0x32;        // where the y part of the slide looks last

}  // namespace

// C0:C2CE with the registers of the original (`v_before` is the overflow flag it was called with).
void apply_input_for_asm(const Player &p, bool v_before) {
    Cpu *c = g_cpu;
    uint16_t stage = wram::u16(kCurrentStage);
    if (stage == kStageEased) {                         // `lda stage / cmp #1`, then it returns
        c->a = stage;
        SetNZ16(0);
        SetFlag(FC, true);
        return;
    }
    p.pick_speed();
    p.steer();
    // The registers once PlayerPickSpeed has run: X is the table index plus 2; the carry is the
    // compare's, or the shift's (clear) when it looked the level up.
    uint16_t level = p.speed_level();
    Carry f{p.rides() && stage > kStageEased, v_before};      // (the stage is not 1 here)
    c->x = uint16_t(level * 4 + 2);
    bool slides_x = p.u16(0x20) | p.u16(0x22), slides_y = p.u16(0x30) | p.u16(0x32);
    if (slides_x) f = slide_axis_end(p, kSlideX).f;
    if (slides_y) {
        AxisEnd end = slide_axis_end(p, kSlideY);
        c->a = end.a;
        c->y = end.y;
        SetNZ16(end.flags_from_a ? end.a : end.y);
        f = end.f;
    } else {
        c->a = 0;
        c->y = kStepYLow;
        SetNZ16(0);
    }
    p.slide();
    SetFlag(FC, f.c);
    SetFlag(FV, f.v);
}

}  // namespace player

// ---------------------------------------------------------------------------------------------
// Hook adapters: the object is in [$6A]; the callers ignore the registers and flags.

extern "C" void Player_MotionUpdate(void) {
    player::Player(wram::u16(0x6A)).update_motion();
    dead_scratch_poison(DEAD_MOTION);
    SetM8(0);
    Ret_RTL();
}

extern "C" void Player_SaveMotion(void) {
    player::Player(wram::u16(0x6A)).save_motion();
    SetM8(0);
    Ret_RTL();
}

extern "C" void Player_ApplyInput(void) {
    player::apply_input_for_asm(player::Player(wram::u16(0x6A)), GetFlag(FV));
    dead_scratch_poison(DEAD_MOTION);
    SetM8(0);
    Ret_RTL();
}
