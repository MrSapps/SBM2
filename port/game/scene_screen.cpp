// What a scene sends to the picture chip each frame: see scene_screen.hpp.
#include "scene_screen.hpp"

#include <cstring>

#include "picture.hpp"
#include "screen.hpp"
#include "sprites.hpp"
#include "wram.hpp"

namespace scene_screen {
namespace {

constexpr uint32_t kFadeLevel = 0x7F4003;
constexpr uint32_t kCentreX = 0x7F400C, kCentreY = 0x7F400E, kSettings = 0x7F4010, kMatrix = 0x7F4012;
constexpr uint32_t kScroll1X = 0x7F4022, kScroll1Y = 0x7F4024, kScroll2X = 0x7F4026, kScroll2Y = 0x7F4028;

void set_brightness(uint8_t level) {
    wram::u8(wram::addr::Brightness) = level;
    core::Screen::show(level);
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

void turn_off() { set_brightness(core::Screen::kOff); }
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
    constexpr uint8_t kBeyondEdges = 0xC0;             // (of the settings) 0: the plane repeats
    video::Plane &plane = core::picture().plane;
    plane.across_x = wram::u16(kMatrix);
    plane.down_x = wram::u16(kMatrix + 2);
    plane.across_y = wram::u16(kMatrix + 4);
    plane.down_y = wram::u16(kMatrix + 6);
    plane.centre_x = wram::u16(kCentreX);
    plane.centre_y = wram::u16(kCentreY);
    plane.repeats = !(wram::u8(kSettings) & kBeyondEdges);
}

void write_scroll() {
    video::Layer *const layers = core::picture().layers;
    layers[0].x = wram::u16(kScroll1X);
    layers[0].y = wram::u16(kScroll1Y);
    layers[1].x = wram::u16(kScroll2X);
    layers[1].y = wram::u16(kScroll2Y);
}

void clear_sprites() {
    constexpr uint8_t kBelowTheScreen = 0xE0;
    constexpr uint16_t kBytes = 0x200;                 // (x bit 8 and the sizes stay)
    std::memset(wram::ptr(wram::addr::OamBuffer), kBelowTheScreen, kBytes);
}

}  // namespace scene_screen
