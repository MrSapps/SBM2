// The stage's camera: see scroll.hpp.
#include "scroll.hpp"

#include "wram.hpp"

extern "C" {
#include "hook.h"
}

namespace stage {
namespace {

namespace addr = wram::addr;

// The camera's words ($7E5Dxx), from the asm.
constexpr uint32_t kFrozen = 0x7E5DE8;
constexpr uint32_t kMoved = 0x7E5D2A;                     // which way the origin moved this frame (below)
constexpr uint32_t kStepX = 0x7E5D26, kStepXFraction = 0x7E5D28;
constexpr uint32_t kStepY = 0x7E5D22, kStepYFraction = 0x7E5D24;
constexpr uint32_t kSeenX = 0x7E5D38, kSeenY = 0x7E5D3A;   // where the player was on the last frame
constexpr uint32_t kOriginMaxX = 0x7E5D34, kOriginMaxY = 0x7E5D36, kOriginMinX = 0x7E5D2C, kOriginMinY = 0x7E5D2E;
constexpr uint32_t kDriftFraction = 0x7E5D20, kDriftWhole = 0x7E5D1E;
constexpr uint32_t kOffsetFraction = 0x7E5F0B, kOffsetWhole = 0x7E5EFF;   // the sub-pixel offset, 32 bits
constexpr uint16_t kMovedRight = 0x0100, kMovedLeft = 0x0200, kMovedDown = 0x0400, kMovedUp = 0x0800;

// Player 1's x and y, and the two bytes of its record the vertical scroll shifts with it.
constexpr uint32_t kPlayerX = addr::Player1 + 0x10, kPlayerY = addr::Player1 + 0x18;
constexpr uint32_t kPlayerSpriteY = addr::Player1 + 0xCC, kPlayerShadowY = addr::Player1 + 0xC0;
constexpr uint16_t kInnerHigh = 0xA0, kInnerLow = 0x60;   // the player is kept between these

constexpr uint16_t kDriftingWorld = 0x40, kWorldMask = 0xF0, kStageMask = 0x0F, kLastStage = 7;
constexpr uint16_t kDriftStep = 0x8000;                    // half a pixel a frame

// One axis. `origin`: the stage origin's address, `limit_high` / `limit_low`: its limits; `position`: the
// player's coordinate; `seen`: its coordinate of the last frame; `step` and `fraction`: where the pixels
// moved are noted; `moved_down` / `moved_up`: the flags; `shifts_sprite`: the player's two sprite bytes move along
// (vertical scroll).
struct Axis {
    uint32_t origin, limit_high, limit_low, position, seen, step, fraction;
    uint16_t moved_down, moved_up;
    bool shifts_sprite;
};

constexpr Axis kHorizontal = { addr::StageOriginX, kOriginMaxX, kOriginMinX, kPlayerX, kSeenX, kStepX, kStepXFraction,
                               kMovedRight, kMovedLeft, false };
constexpr Axis kVertical = { addr::StageOriginY, kOriginMaxY, kOriginMinY, kPlayerY, kSeenY, kStepY, kStepYFraction,
                             kMovedDown, kMovedUp, true };

// The origin and the player move by one together (the player's two sprite bytes too on the vertical axis).
void shift(const Axis &a, int by) {
    wram::u16(a.origin) = uint16_t(wram::u16(a.origin) + by);
    if (a.shifts_sprite) {
        wram::u8(kPlayerSpriteY) = uint8_t(wram::u8(kPlayerSpriteY) - by);
        wram::u8(kPlayerShadowY) = uint8_t(wram::u8(kPlayerShadowY) - by);
    }
    wram::u16(a.position) = uint16_t(wram::u16(a.position) - by);
}

void follow_axis(const Axis &a) {
    const uint16_t position = wram::u16(a.position), seen = wram::u16(a.seen);
    if (position == seen) {
        wram::u16(a.step) = 0;
        wram::u16(a.fraction) = 0;
        return;
    }
    uint16_t moved = 0, flag = 0;
    if (position > seen) {
        if (position > kInnerHigh) {
            while (wram::u16(a.origin) != wram::u16(a.limit_high)) {
                shift(a, +1);
                moved++;
                if (wram::u16(a.position) == kInnerHigh) break;
            }
            flag = a.moved_down;
        }
    } else if (position < kInnerLow) {
        while (wram::u16(a.origin) != wram::u16(a.limit_low)) {
            shift(a, -1);
            moved++;
            if (wram::u16(a.position) == kInnerLow) break;
        }
        flag = a.moved_up;
    }
    if (flag) {
        wram::u16(kMoved) |= flag;
        wram::u16(a.step) = moved;
        wram::u16(a.fraction) = 0;
    }
    wram::u16(a.seen) = wram::u16(a.position);
}

}  // namespace

void Camera::follow() {
    if (wram::u16(kFrozen)) return;
    wram::u16(kMoved) = 0;
    follow_x();
    follow_y();
}

void Camera::follow_x() { follow_axis(kHorizontal); }
void Camera::follow_y() { follow_axis(kVertical); }

void Camera::apply_step() {
    const uint16_t moved = wram::u16(kMoved);
    if (!(moved & (kMovedRight | kMovedLeft))) return;
    const uint32_t step = uint32_t(wram::u16(kStepX)) << 16 | wram::u16(kStepXFraction);
    uint32_t offset = uint32_t(wram::u16(kOffsetWhole)) << 16 | wram::u16(kOffsetFraction);
    offset = (moved & kMovedRight) ? offset + step : offset - step;
    wram::u16(kOffsetFraction) = uint16_t(offset);
    wram::u16(kOffsetWhole) = uint16_t(offset >> 16);
}

void Camera::drift() {
    const uint16_t stage = wram::u16(addr::CurrentStage);
    if ((stage & kWorldMask) != kDriftingWorld || (stage & kStageMask) == kLastStage) return;
    wram::u16(kDriftFraction) = kDriftStep;
    wram::u16(kDriftWhole) = 0;
    const uint32_t sum = uint32_t(wram::u16(kOffsetFraction)) + kDriftStep;
    wram::u16(kOffsetFraction) = uint16_t(sum);
    wram::u16(kOffsetWhole) = uint16_t(wram::u16(kOffsetWhole) + (sum >> 16));
    apply_step();
}

}  // namespace stage

extern "C" {
void Camera_Follow(void) { stage::Camera::follow(); Ret_RTL(); }
void Camera_FollowX(void) { stage::Camera::follow_x(); Ret_RTL(); }
void Camera_FollowY(void) { stage::Camera::follow_y(); Ret_RTL(); }
void Camera_Drift(void) { stage::Camera::drift(); Ret_RTL(); }
void Camera_ApplyStep(void) { stage::Camera::apply_step(); Ret_RTL(); }
}
