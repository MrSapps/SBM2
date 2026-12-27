// The turned and zoomed plane: see scene_plane.hpp.
#include "scene_plane.hpp"

#include "picture.hpp"
#include "state.hpp"

namespace scene_plane {

void enter() {
    video::Picture &p = core::picture();
    p.shows_plane = true;
    p.mix.behind = 0;
    blend_nothing();
}

void blend_nothing() { core::picture().mix.blended = 0; }

void set_sprites(bool big) {
    core::picture().small_sprite = big ? 16 : 8;
    core::picture().large_sprite = big ? 32 : 16;
}

void set_zoom(uint16_t scale) {
    g_state->scene.matrix_a = scale;
    g_state->scene.matrix_d = scale;
}

void centre_at(uint16_t x, uint16_t y) {
    g_state->scene.centre_x = x;
    g_state->scene.centre_y = y;
}

void set_settings(uint16_t settings) { g_state->scene.plane_settings = settings; }

void set_turn(uint16_t scale, uint16_t angle) {
    g_state->scene.scale = scale;
    g_state->scene.angle = angle;
}

void zoom_about(uint16_t scale, uint16_t x, uint16_t y) {
    g_state->scene.matrix_b = 0;
    g_state->scene.matrix_c = 0;
    set_zoom(scale);
    centre_at(x, y);
}

}  // namespace scene_plane
