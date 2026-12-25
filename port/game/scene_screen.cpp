// What a scene sends to the picture chip each frame: see scene_screen.hpp.
#include "scene_screen.hpp"

#include "hardware.hpp"
#include "sprites.hpp"
#include "wram.hpp"

namespace scene_screen {
namespace {

constexpr uint16_t kScreenDisplay = 0x2100;
constexpr uint16_t kLayer1X = 0x210D, kLayer1Y = 0x210E, kLayer2X = 0x210F, kLayer2Y = 0x2110;
constexpr uint16_t kPlaneSettings = 0x211A, kPlaneMatrix = 0x211B, kPlaneCentreX = 0x211F, kPlaneCentreY = 0x2120;
constexpr uint8_t kScreenOff = 0x80;

constexpr uint32_t kBrightness = 0x30;                 // what the vertical blank writes (nmi.cpp)
constexpr uint32_t kFadeLevel = 0x7F4003;
constexpr uint32_t kCentreX = 0x7F400C, kCentreY = 0x7F400E, kSettings = 0x7F4010, kMatrix = 0x7F4012;
constexpr uint32_t kScroll1X = 0x7F4022, kScroll1Y = 0x7F4024, kScroll2X = 0x7F4026, kScroll2Y = 0x7F4028;

constexpr unsigned kDmaChannel = 0;                    // (channel 4 can be a scene's line table)


// The picture starts on the line after its scroll position.
uint16_t first_line(uint32_t scroll) { return uint16_t(wram::u16(scroll) - 1); }

void set_brightness(uint8_t level) {
    wram::u8(kBrightness) = level;
    hw::write(kScreenDisplay, level);
}

// 8.8 fixed point.
int32_t sine(uint16_t degrees) {
    constexpr uint32_t kSines = 0xCC7F76;              // (ROM) a byte a degree, below 90
    constexpr int32_t kOne = 0x100;
    if (degrees >= 180) return -sine(uint16_t(degrees - 180));
    if (degrees > 90) degrees = uint16_t(180 - degrees);
    return degrees == 90 ? kOne : wram::rom8(kSines + degrees);
}

}  // namespace

void turn_off() { set_brightness(kScreenOff); }
void apply_fade() { set_brightness(wram::u8(kFadeLevel)); }

void turn_plane(uint16_t scale, uint16_t degrees) {
    constexpr uint32_t kScale = 0x7F401A, kAngle = 0x7F401C;
    if (degrees >= 360) degrees = 0;
    wram::u16(kScale) = scale;
    wram::u16(kAngle) = degrees;
    const auto scaled = [scale](int32_t v) { return uint16_t(int16_t(scale) * v >> 8); };
    const uint16_t across = scaled(sine(degrees)), along = scaled(sine(uint16_t((degrees + 90) % 360)));
    wram::u16(kMatrix) = along;
    wram::u16(kMatrix + 2) = across;
    wram::u16(kMatrix + 4) = uint16_t(-across);
    wram::u16(kMatrix + 6) = along;
}

void write_plane() {
    for (unsigned n = 0; n < 4; n++) hw::write_twice(uint16_t(kPlaneMatrix + n), wram::u16(kMatrix + 2 * n));
    hw::write_twice(kPlaneCentreX, wram::u16(kCentreX));
    hw::write_twice(kPlaneCentreY, wram::u16(kCentreY));
    hw::write(kPlaneSettings, wram::u8(kSettings));
}

void write_scroll() {
    hw::write_twice(kLayer1X, wram::u16(kScroll1X));
    hw::write_twice(kLayer1Y, first_line(kScroll1Y));
    hw::write_twice(kLayer2X, wram::u16(kScroll2X));
    hw::write_twice(kLayer2Y, first_line(kScroll2Y));
}

void upload_sprites() { sprites::upload(kDmaChannel); }

void clear_sprites() {
    constexpr uint16_t kWramAddress = 0x2181, kWramBank = 0x2183;
    constexpr uint8_t kFixedToOneRegister = 0x08, kWramPort = 0x80;
    constexpr uint32_t kBelowTheScreen = 0xCC7809;     // (ROM) the byte every sprite is filled with
    constexpr uint16_t kBytes = 0x200;                 // (x bit 8 and the sizes stay)
    hw::write16(kWramAddress, uint16_t(wram::addr::OamBuffer));
    hw::write(kWramBank, uint8_t(wram::addr::OamBuffer >> 16));
    hw::run({0, kFixedToOneRegister, kWramPort, kBelowTheScreen, kBytes});
}

}  // namespace scene_screen

// ---- adapters ----

namespace {
void leave_a8(uint8_t low) {
    SetM8(1);
    g_cpu->a = uint16_t((g_cpu->a & 0xFF00) | low);
    SetNZ8(low);
    Ret_RTL();
}
constexpr uint8_t kChannel0 = 0x01;   // (the last value the DMA routines load)
}  // namespace

extern "C" void SceneScreen_TurnOff(void) { scene_screen::turn_off(); leave_a8(scene_screen::kScreenOff); }
extern "C" void SceneScreen_ApplyFade(void) {
    scene_screen::apply_fade();
    leave_a8(wram::u8(scene_screen::kFadeLevel));
}
extern "C" void SceneScreen_WriteScroll(void) {
    scene_screen::write_scroll();
    g_cpu->a = scene_screen::first_line(scene_screen::kScroll2Y);
    leave_a8(uint8_t(g_cpu->a >> 8));
}
extern "C" void SceneScreen_UploadSprites(void) { scene_screen::upload_sprites(); leave_a8(kChannel0); }
extern "C" void SceneScreen_ClearSprites(void) { scene_screen::clear_sprites(); leave_a8(kChannel0); }
