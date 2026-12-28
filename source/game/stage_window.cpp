// The window a stage scrolls in: see stage_start.hpp.
#include "stage_start.hpp"

#include <algorithm>

#include "state.hpp"
#include "stage_tables.hpp"

namespace stage {
namespace {

uint16_t last_origin(uint16_t size) {
    constexpr uint16_t kScreen = 0x100;
    return uint16_t(std::max(int16_t(size - kScreen), int16_t(0)));
}

void take_window(const stage_tables::Window &window) {
    g_state->scroll.stage_x = g_state->scroll.layer1_x = window.origin_x;
    g_state->scroll.stage_y = g_state->scroll.layer1_y = window.origin_y;
    g_state->window.left = window.left;
    g_state->window.top = window.top;
    g_state->window.width = window.width;
    g_state->window.right = last_origin(window.width);
    g_state->window.height = window.height;
    g_state->window.bottom = last_origin(window.height);
}

}  // namespace

void load_window() {
    constexpr uint16_t kScrollsFromWidth = 0x108, kScrollsFromHeight = 0xE8;
    take_window(stage_tables::stage(g_state->stage.number).window);
    const bool still = g_state->window.width < kScrollsFromWidth && g_state->window.height < kScrollsFromHeight;
    g_state->scroll.frozen = still ? 0xFFFF : 0;
    if (still) take_window(stage_tables::all().still_window);
}

}  // namespace stage
