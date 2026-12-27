// The window a stage scrolls in: see stage_start.hpp.
#include "stage_start.hpp"

#include <algorithm>

#include "state.hpp"
#include "wram_names.hpp"
#include "data.hpp"

namespace tables {
namespace {
constexpr data::Ref kFixedWindow = data::Name::StageWindowFixed;           // of a stage that is just one screen
inline uint32_t window_record(uint16_t stage) { return data::place(data::Name::StageWindows, 3u * stage); }
}  // namespace
}  // namespace tables

namespace stage {
namespace {

uint16_t last_origin(uint16_t size) {
    constexpr uint16_t kScreen = 0x100;
    return uint16_t(std::max(int16_t(size - kScreen), int16_t(0)));
}

void take_window(uint32_t record) {
    const auto word = [record](unsigned n) { return data::word(record + 2 * n); };   // (0 and 1: the player's start)
    g_state->scroll.stage_x = word(2);
    g_state->scroll.layer1_x = word(2);
    g_state->scroll.stage_y = word(3);
    g_state->scroll.layer1_y = word(3);
    g_state->window.left = word(4);
    g_state->window.top = word(5);
    g_state->window.width = word(6);
    g_state->window.right = last_origin(word(6));
    g_state->window.height = word(7);
    g_state->window.bottom = last_origin(word(7));
}

}  // namespace

uint32_t window_record() { return tables::window_record(g_state->stage.number); }

void load_window() {
    constexpr uint16_t kScrollsFromWidth = 0x108, kScrollsFromHeight = 0xE8;
    take_window(window_record());
    const bool still = g_state->window.width < kScrollsFromWidth && g_state->window.height < kScrollsFromHeight;
    g_state->scroll.frozen = still ? 0xFFFF : 0;
    if (still) take_window(tables::kFixedWindow);
}

}  // namespace stage
