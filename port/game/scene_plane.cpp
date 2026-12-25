// The turned and zoomed plane: see scene_plane.hpp.
#include "scene_plane.hpp"

#include "wram.hpp"

extern "C" {
#include "hook.h"
}

namespace scene_plane {
namespace {

// The words of the matrix and its centre ($7F4000 block of the scenes).
constexpr uint32_t kCentreX = 0x7F400C, kCentreY = 0x7F400E;
constexpr uint32_t kSettings = 0x7F4010, kTurnScale = 0x7F401A, kTurnAngle = 0x7F401C;
constexpr uint32_t kMatrixA = 0x7F4012, kMatrixB = 0x7F4014, kMatrixC = 0x7F4016, kMatrixD = 0x7F4018;

constexpr uint32_t kObjectSizeReg = 0x2101, kBgModeReg = 0x2105, kSubscreenDesignateReg = 0x212D,
                   kSubscreenReg = 0x2130, kColourMathReg = 0x2131;
constexpr uint8_t kMode7 = 7;

}  // namespace

void enter() {
    WriteLong8(kBgModeReg, kMode7);
    colour_math_off();
    WriteLong8(kSubscreenReg, 0);
    WriteLong8(kSubscreenDesignateReg, 0);
}

void colour_math_off() { WriteLong8(kColourMathReg, 0); }

void set_sprite_sizes(uint8_t value) { WriteLong8(kObjectSizeReg, value); }

void set_zoom(uint16_t scale) {
    wram::u16(kMatrixA) = scale;
    wram::u16(kMatrixD) = scale;
}

void centre_at(uint16_t x, uint16_t y) {
    wram::u16(kCentreX) = x;
    wram::u16(kCentreY) = y;
}

void set_settings(uint16_t settings) { wram::u16(kSettings) = settings; }

void set_turn(uint16_t scale, uint16_t angle) {
    wram::u16(kTurnScale) = scale;
    wram::u16(kTurnAngle) = angle;
}

void zoom_about(uint16_t scale, uint16_t x, uint16_t y) {
    wram::u16(kMatrixB) = 0;
    wram::u16(kMatrixC) = 0;
    set_zoom(scale);
    centre_at(x, y);
}

}  // namespace scene_plane
