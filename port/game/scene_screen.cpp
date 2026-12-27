// What a scene sends to the picture chip each frame: see scene_screen.hpp.
#include "scene_screen.hpp"

#include <cstring>

#include "picture.hpp"
#include "screen.hpp"
#include "sprites.hpp"
#include "state.hpp"
#include "data.hpp"

namespace scene_screen {
namespace {

void set_brightness(uint8_t level) {
    g_state->frame.brightness = level;
    core::Screen::show(level);
}

// 8.8 fixed point.
int32_t sine(uint16_t degrees) {
    constexpr data::Ref kSines = data::Name::Sines;              // (data) a byte a degree, below 90
    constexpr int32_t kOne = 0x100;
    if (degrees >= 180) return -sine(uint16_t(degrees - 180));
    if (degrees > 90) degrees = uint16_t(180 - degrees);
    return degrees == 90 ? kOne : data::byte(kSines + degrees);
}

}  // namespace

void turn_off() { set_brightness(core::Screen::kOff); }
void apply_fade() { set_brightness(g_state->scene.fade_level); }

void turn_plane(uint16_t scale, uint16_t degrees) {
    if (degrees >= 360) degrees = 0;
    g_state->scene.scale = scale;
    g_state->scene.angle = degrees;
    const auto scaled = [scale](int32_t v) { return uint16_t(int16_t(scale) * v >> 8); };
    const uint16_t across = scaled(sine(degrees)), along = scaled(sine(uint16_t((degrees + 90) % 360)));
    g_state->scene.matrix_a = along;
    g_state->scene.matrix_b = across;
    g_state->scene.matrix_c = uint16_t(-across);
    g_state->scene.matrix_d = along;
}

void write_plane() {
    constexpr uint8_t kBeyondEdges = 0xC0;             // (of the settings) 0: the plane repeats
    video::Plane &plane = core::picture().plane;
    plane.across_x = g_state->scene.matrix_a;
    plane.down_x = g_state->scene.matrix_b;
    plane.across_y = g_state->scene.matrix_c;
    plane.down_y = g_state->scene.matrix_d;
    plane.centre_x = g_state->scene.centre_x;
    plane.centre_y = g_state->scene.centre_y;
    plane.repeats = !(g_state->scene.plane_settings & kBeyondEdges);
}

void write_scroll() {
    video::Layer *const layers = core::picture().layers;
    layers[0].x = g_state->scene.scroll1_x;
    layers[0].y = g_state->scene.scroll1_y;
    layers[1].x = g_state->scene.scroll2_x;
    layers[1].y = g_state->scene.scroll2_y;
}

void clear_sprites() {
    for (video::Sprite &sprite : g_state->graphics.sprites) sprite.shown = false;
}

}  // namespace scene_screen
