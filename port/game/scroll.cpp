// The stage's camera: see scroll.hpp.
#include "scroll.hpp"

#include "state.hpp"

namespace stage {
namespace {

constexpr uint16_t kMovedRight = 0x0100, kMovedLeft = 0x0200, kMovedDown = 0x0400, kMovedUp = 0x0800;

ObjectRecord &player_one() { return g_state->objects.records[0]; }
constexpr uint16_t kInnerHigh = 0xA0, kInnerLow = 0x60;   // the player is kept between these

constexpr uint16_t kDriftingWorld = 0x40, kWorldMask = 0xF0, kStageMask = 0x0F, kLastStage = 7;
constexpr uint16_t kDriftStep = 0x8000;                    // half a pixel a frame

// One axis. `origin`: where the picture is, between its limits; `position`: the player's coordinate, `seen`: the one of
// the last frame; `step` and `fraction`: how far the picture moved; `moved_down` / `moved_up`: the flags;
// `shifts_sprite`: the heights a player in the air comes down to move along (vertical scroll).
struct Axis {
    uint16_t &origin, limit_high, limit_low;
    uint16_t &position;
    uint16_t &seen, &step, &fraction;
    uint16_t moved_down, moved_up;
    bool shifts_sprite;
};

Axis horizontal() {
    auto &s = g_state->scroll;
    const auto &w = g_state->window;
    return {s.stage_x, w.right, w.left, player_one().x, s.seen_x, s.step_x, s.step_x_fraction, kMovedRight, kMovedLeft, false};
}
Axis vertical() {
    auto &s = g_state->scroll;
    const auto &w = g_state->window;
    return {s.stage_y, w.bottom, w.top, player_one().y, s.seen_y, s.step_y, s.step_y_fraction, kMovedDown, kMovedUp, true};
}

// The origin and the player move by one together (on the vertical axis what a player in the air comes down to, too).
void shift(Axis a, int by) {
    a.origin = uint16_t(a.origin + by);
    if (a.shifts_sprite) {
        ObjectRecord &p = player_one();
        p.landing_y = uint8_t(p.landing_y - by);
        p.jumps_from = uint16_t((p.jumps_from & 0xFF00) | uint8_t(p.jumps_from - by));
    }
    a.position = uint16_t(a.position - by);
}

void follow_axis(Axis a) {
    const uint16_t position = a.position, seen = a.seen;
    if (position == seen) {
        a.step = 0;
        a.fraction = 0;
        return;
    }
    uint16_t moved = 0, flag = 0;
    if (position > seen) {
        if (position > kInnerHigh) {
            while (a.origin != a.limit_high) {
                shift(a, +1);
                moved++;
                if (a.position == kInnerHigh) break;
            }
            flag = a.moved_down;
        }
    } else if (position < kInnerLow) {
        while (a.origin != a.limit_low) {
            shift(a, -1);
            moved++;
            if (a.position == kInnerLow) break;
        }
        flag = a.moved_up;
    }
    if (flag) {
        g_state->scroll.moved |= flag;
        a.step = moved;
        a.fraction = 0;
    }
    a.seen = a.position;
}

}  // namespace

void Camera::follow() {
    if (g_state->scroll.frozen) return;
    g_state->scroll.moved = 0;
    follow_x();
    follow_y();
}

void Camera::follow_x() { follow_axis(horizontal()); }
void Camera::follow_y() { follow_axis(vertical()); }

void Camera::apply_step() {
    const uint16_t moved = g_state->scroll.moved;
    if (!(moved & (kMovedRight | kMovedLeft))) return;
    const uint32_t step = uint32_t(g_state->scroll.step_x) << 16 | g_state->scroll.step_x_fraction;
    uint32_t offset = uint32_t(g_state->scroll.layer1_x) << 16 | g_state->scroll.x_fraction;
    offset = (moved & kMovedRight) ? offset + step : offset - step;
    g_state->scroll.x_fraction = uint16_t(offset);
    g_state->scroll.layer1_x = uint16_t(offset >> 16);
}

void Camera::drift() {
    const uint16_t stage = g_state->stage.number;
    if ((stage & kWorldMask) != kDriftingWorld || (stage & kStageMask) == kLastStage) return;
    g_state->scroll.drift_fraction = kDriftStep;
    g_state->scroll.drift = 0;
    const uint32_t sum = uint32_t(g_state->scroll.x_fraction) + kDriftStep;
    g_state->scroll.x_fraction = uint16_t(sum);
    g_state->scroll.layer1_x = uint16_t(g_state->scroll.layer1_x + (sum >> 16));
    apply_step();
}

}  // namespace stage
