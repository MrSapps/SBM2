// The screen: see screen.hpp.
#include "screen.hpp"

#include <initializer_list>

#include "dead_scratch.h"
#include "frame_wait.hpp"
#include "hardware.hpp"
#include "match.hpp"
#include "palette.hpp"
#include "tiles.hpp"
#include "wram.hpp"

namespace core {
namespace {

namespace addr = wram::addr;

// PPU registers.
constexpr uint16_t kFirstPpuRegister = 0x2100;
constexpr uint16_t kLayer1X = 0x210D, kLayer1Y = 0x210E, kLayer2X = 0x210F, kLayer2Y = 0x2110;
constexpr uint16_t kLayer3X = 0x2111, kLayer3Y = 0x2112;
constexpr uint16_t kWindowLayers12 = 0x2123, kWindowLayers34 = 0x2124, kWindowSprites = 0x2125;
constexpr uint16_t kWindow1Left = 0x2126, kWindow1Right = 0x2127, kWindow2Left = 0x2128, kWindow2Right = 0x2129;
constexpr uint16_t kWindowLogicLayers = 0x212A, kWindowLogicSprites = 0x212B;
constexpr uint16_t kMainLayers = 0x212C, kSubLayers = 0x212D, kMainWindows = 0x212E, kSubWindows = 0x212F;
constexpr uint16_t kMathWindow = 0x2130, kMath = 0x2131, kFixedColour = 0x2132;
constexpr uint16_t kDmaChannel1 = 0x4310;

// Direct page.
constexpr uint32_t kScreenMode = 0x10;
constexpr uint32_t kBrightness = 0x30;                 // what the NMI writes to $2100
constexpr uint32_t kLineTables = 0x38;                 // which HDMA channels the NMI starts
constexpr uint8_t kFullBrightness = 0x0F, kDarkBrightness = 0x08;

constexpr uint32_t kFadeWait = 0x7E5E32;
constexpr uint16_t kFadeStepFrames = 3;

constexpr uint16_t kModeHoldsMap = 0x0800;             // GameModeFlags (core.cpp)

// Scroll positions: layer 1's own, layer 3's; layer 2 is the stage's map (StageOriginX / Y).
constexpr uint32_t kLayer1YPos = 0x7E5EF9, kLayer1XPos = 0x7E5EFF;
constexpr uint32_t kLayer3YPos = 0x7E5EFD, kLayer3XPos = 0x7E5F03;

// ROM: the screen modes, and the window's line tables.
constexpr uint32_t kModeRegisters = 0xC5FC8D;          // offsets from $2100, $FF ends
constexpr uint32_t kModeValues = 0xC5FC97;             // 16 bytes a mode
constexpr uint32_t kWindowLines = 0xC5FD61;            // HDMA table: lines and addresses in $7E3730..
constexpr uint32_t kWindowEdges = 0xC5FD75, kWindowBuffer = 0x7E3730;
constexpr uint16_t kWindowBytes = 0x1C0;

// Worlds as CurrentStage counts them, and the machines that change their looks.
constexpr uint16_t kWorldMask = 0xF0, kWorld2 = 0x20, kWorld4 = 0x40, kWorld5 = 0x50;
constexpr uint32_t kFurnaceTime = 0x7E5D5E;
constexpr uint16_t kFurnaceFlashEnd = 0x40, kFurnaceRestart = 0x250;

constexpr LayerMix kUsualMix = {0x17, 0x14, 0x02, 0x42, 0xE0};
constexpr LayerMix kWorld4Mix = {0x16, 0x01, 0x02, 0x20, 0xE0};
constexpr LayerMix kFirstBackground = {0x17, 0x15, 0x02, 0x42, 0xE0};
constexpr LayerMix kSecondBackground = {0x17, 0x16, 0x02, 0x41, 0xE0};
constexpr uint16_t kSecondBackgroundX = 0x0100;        // it is the map's other half


void mix_layers(const LayerMix &m) {
    WriteLong8(kMainLayers, m.main);
    WriteLong8(kSubLayers, m.sub);
    WriteLong8(kMathWindow, m.window);
    WriteLong8(kMath, m.math);
    WriteLong8(kFixedColour, m.fixed_colour);
}

void place_layer1(uint16_t x) {
    wram::u16(kLayer1YPos) = 0;
    wram::u16(kLayer1XPos) = x;
}

void show_background(bool second) {
    place_layer1(second ? kSecondBackgroundX : 0);
    mix_layers(second ? kSecondBackground : kFirstBackground);
}

bool has_two_backgrounds(uint16_t level) { return level < 6; }

// C0:0072  World 2: the furnace's fire.
void show_world2(uint16_t level) {
    if (!has_two_backgrounds(level)) return place_layer1(0);
    const uint16_t time = wram::u16(kFurnaceTime);
    const bool burning = wram::u16(addr::World2MachineState) & 1;
    show_background(burning && (time < kFurnaceFlashEnd || time >= kFurnaceRestart));
}

// C0:0104  World 5: the stage with the light on or off (then the screen is darker too).
void show_world5(uint16_t level) {
    if (!has_two_backgrounds(level)) return place_layer1(0);
    const bool light = wram::u16(addr::SwitchState) & 1;
    Palette::set_light(light);
    show_background(!light);
    const uint8_t limit = light ? kFullBrightness : kDarkBrightness;
    if (wram::u8(kBrightness) > limit) wram::u8(kBrightness) = limit;
}

}  // namespace

void Screen::set_mode(uint16_t mode) {
    wram::u16(kScreenMode) = mode;
    uint8_t value = uint8_t(mode << 4);
    for (uint8_t i = 0;; i++) {
        const uint8_t r = wram::rom8(kModeRegisters + i);
        if (r == 0xFF) break;
        hw::write(kFirstPpuRegister + r, wram::rom8(kModeValues + value++));
    }
}

void Screen::show_world() {
    const uint16_t stage = wram::u16(addr::CurrentStage), level = stage & 0x0F;
    if (wram::u16(addr::GameModeFlags) & game_mode::Battle) return mix_layers(kUsualMix);
    switch (stage & kWorldMask) {
    case kWorld2: return show_world2(level);
    case kWorld5: return show_world5(level);
    case kWorld4: return mix_layers(level == 7 ? kUsualMix : kWorld4Mix);
    default: return mix_layers(kUsualMix);
    }
}

bool Screen::write_scroll() {
    if (wram::u16(addr::GameModeFlags) & kModeHoldsMap) return false;
    hw::write_twice(kLayer1Y, wram::u16(kLayer1YPos));
    hw::write_twice(kLayer1X, wram::u16(kLayer1XPos));
    hw::write_twice(kLayer2Y, uint16_t(wram::u16(addr::StageOriginY) - 1));
    hw::write_twice(kLayer2X, wram::u16(addr::StageOriginX));
    hw::write_twice(kLayer3Y, wram::u16(kLayer3YPos));
    hw::write_twice(kLayer3X, wram::u16(kLayer3XPos));
    return true;
}

void Screen::open_window() {
    constexpr uint8_t kPairsFromPointers = 0x41, kWindow1Port = 0x26, kChannel1 = 0x02;
    // (the last byte copied is the first of what follows: the original copies words, a byte apart)
    for (uint16_t i = 0; i <= kWindowBytes; i++) wram::u8(kWindowBuffer + i) = wram::rom8(kWindowEdges + i);

    hw::write(kWindowLayers12, 0x33);
    hw::write(kWindowLayers34, 0x00);
    hw::write(kWindowSprites, 0x03);
    hw::write(kMainWindows, 0x13);
    hw::write(kSubWindows, 0x13);
    if (wram::u8(kLineTables) & kChannel1) return;
    hw::write(kDmaChannel1 + 0, kPairsFromPointers);
    hw::write(kDmaChannel1 + 1, kWindow1Port);
    hw::write(kDmaChannel1 + 2, uint8_t(kWindowLines));
    hw::write(kDmaChannel1 + 3, uint8_t(kWindowLines >> 8));
    hw::write(kDmaChannel1 + 4, uint8_t(kWindowLines >> 16));
    hw::write(kDmaChannel1 + 7, uint8_t(kWindowBuffer >> 16));
    wram::u8(kLineTables) |= kChannel1;
}

void Screen::close_window() {
    for (uint16_t r : {kWindowLayers12, kWindowLayers34, kWindowSprites, kWindow1Left, kWindow2Left,
                       kWindowLogicLayers, kWindowLogicSprites, kMainWindows, kSubWindows})
        hw::write(r, 0x00);
    hw::write(kWindow1Right, 0xFF);
    hw::write(kWindow2Right, 0xFF);
    wram::u8(kLineTables) = 0;
}

bool Screen::is_lit() { return (wram::u8(kBrightness) & 0x0F) == kFullBrightness; }

void Screen::fade_up_step() {
    if (is_lit()) return;
    if (++wram::u16(kFadeWait) < kFadeStepFrames) return;
    ++wram::u8(kBrightness);
}

}  // namespace core

// ---- hook adapters. The stage loops call all but the scroll and load their own registers next. ----

extern "C" void Core_ScreenMode(void) {   // C0:F02A, mode in A
    core::Screen::set_mode(g_cpu->a);
    dead_scratch_poison(DEAD_SCREEN);
    SetM8(0);
    SetX8(0);
    Ret_RTL();
}

extern "C" void Core_ScreenShowWorld(void) {   // C0:0000
    core::Screen::show_world();
    SetM8(0);
    Ret_RTL();
}

extern "C" void Core_ScreenScroll(void) {   // C0:159E (the NMI bodies; $420C is theirs next)
    core::Screen::write_scroll();
    dead_scratch_poison(DEAD_SCROLL);
    SetM8(0);
    Ret_RTL();
}

// C0:096C  Its callers wait for a frame next, which keeps A and X on the stack.
extern "C" void Core_ScreenOpenWindow(void) {
    core::Screen::open_window();
    SetM8(0);
    g_cpu->a = wram::u16(core::kLineTables);
    g_cpu->x = core::kWindowBytes;
    g_cpu->y = 0;
    Ret_RTL();
}

extern "C" void Core_ScreenFadeUp(void) {   // C0:0C36
    core::Screen::fade_up_step();
    SetM8(0);
    Ret_RTL();
}

// C0:0BD6  The fade-out: a frame, the battle's winner, 15 frames each a step darker, a frame with
// the screen off, no window.
extern "C" void Core_ScreenFadeOut(void) {
    using namespace core;
    constexpr uint32_t kFirstWait = 0xC00BDD, kDarkerWait = 0xC00BFC, kOffWait = 0xC00C22;
    constexpr uint8_t kScreenOff = 0x80;

    switch (g_entry_pc) {
    default:
        return begin_frame_wait(kFirstWait);
    case 0xC00BE5:
        end_frame_wait();
        match::find_winner();
        wram::u16(kBrightness) = kFullBrightness;
        g_cpu->a = kFullBrightness;
        return begin_frame_wait(kDarkerWait);
    case 0xC00C04: {
        end_frame_wait();
        const uint8_t brightness = --wram::u8(kBrightness);
        g_cpu->a = brightness;
        if (brightness) return begin_frame_wait(kDarkerWait);
        wram::u8(kBrightness) = kScreenOff;
        g_cpu->a = kScreenOff;
        return begin_frame_wait(kOffWait);
    }
    case 0xC00C2A:
        end_frame_wait();
        Screen::close_window();
        SetM8(0);
        g_cpu->a = 0x00FF;   // (the last value written)
        Ret_RTL();
    }
}
