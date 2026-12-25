// The window a stage scrolls in: see stage_start.hpp.
#include "stage_start.hpp"

#include <algorithm>

#include "dead_scratch.h"
#include "wram.hpp"
#include "wram_names.hpp"

namespace addr = wram::addr;

namespace rom {
namespace {
constexpr uint32_t kFixedWindow = 0xC5DB74;           // of a stage that is just one screen
inline uint32_t window_record(uint16_t stage) { return wram::rom24(0xC5DE21u + 3u * stage); }
}  // namespace
}  // namespace rom

namespace stage {
namespace {

constexpr uint32_t kLayer1X = 0x7E5EFF, kLayer1Y = 0x7E5EF9;
constexpr uint32_t kLeft = 0x7E5D2C, kTop = 0x7E5D2E, kWidth = 0x7E5D30, kHeight = 0x7E5D32;
constexpr uint32_t kRight = 0x7E5D34, kBottom = 0x7E5D36;      // the last origin that still fills the screen
constexpr uint32_t kStandsStill = 0x7E5DE8;

uint16_t last_origin(uint16_t size) {
    constexpr uint16_t kScreen = 0x100;
    return uint16_t(std::max(int16_t(size - kScreen), int16_t(0)));
}

void take_window(uint32_t record) {
    const auto word = [record](unsigned n) { return wram::rom16(record + 2 * n); };   // (0 and 1: the player's start)
    wram::u16(addr::StageOriginX) = word(2);
    wram::u16(kLayer1X) = word(2);
    wram::u16(addr::StageOriginY) = word(3);
    wram::u16(kLayer1Y) = word(3);
    wram::u16(kLeft) = word(4);
    wram::u16(kTop) = word(5);
    wram::u16(kWidth) = word(6);
    wram::u16(kRight) = last_origin(word(6));
    wram::u16(kHeight) = word(7);
    wram::u16(kBottom) = last_origin(word(7));
}

}  // namespace

uint32_t window_record() { return rom::window_record(wram::u16(addr::CurrentStage)); }

void load_window() {
    constexpr uint16_t kScrollsFromWidth = 0x108, kScrollsFromHeight = 0xE8;
    take_window(window_record());
    const bool still = wram::u16(kWidth) < kScrollsFromWidth && wram::u16(kHeight) < kScrollsFromHeight;
    wram::u16(kStandsStill) = still ? 0xFFFF : 0;
    if (still) take_window(rom::kFixedWindow);
}

}  // namespace stage

extern "C" void Stage_LoadWindow(void) {   // C1:3978
    stage::load_window();
    dead_scratch_poison(DEAD_STAGE_START);
    SetM8(0);
    Ret_RTL();
}
