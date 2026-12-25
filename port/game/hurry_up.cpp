// The clock's warning object: see hurry_up.hpp.
#include "hurry_up.hpp"

#include "sound.hpp"
#include "wram.hpp"

extern "C" {
#include "hook.h"
}

namespace stage {
namespace {

namespace addr = wram::addr;

// The warning's state word ($7E5E34): bit 15 begun, bit 0 ended.
constexpr uint32_t kWarning = 0x7E5E34;
constexpr uint16_t kBegun = 0x8000, kEnded = 0x0001;

// The clock: minutes, tens of seconds and seconds, as words from TimerDigitVals.
constexpr uint32_t kMinutes = addr::TimerDigitVals, kSecondTens = kMinutes + 2, kSeconds = kMinutes + 4;
constexpr uint16_t kWarnTens = 3, kWarnSeconds = 8;
// A mode of the stage that never warns.
constexpr uint32_t kMode = 0x7E5C54;
constexpr uint16_t kNoWarningMode = 4;

// The object's slot ($7E F000, the first of the extra objects) and the fields it is given.
constexpr uint32_t kObject = 0x7EF000;
constexpr uint16_t kObjectBytes = 0x100;
enum Field : uint32_t {
    State = 0x00, Rate = 0x04, Palette = 0x06, Position = 0x10, Row = 0x18, NormalPalette = 0x2A,
    Frames = 0x88, Script = 0x90,
};
constexpr uint16_t kNewObject = 0x9000, kRateValue = 0x0C00, kStartPosition = 0x0140, kStartRow = 0x0070;
constexpr uint16_t kPaletteValue = 6;
constexpr uint32_t kScriptAddress = 0xC22C80;
constexpr sound::Effect kWarningSound = sound::Effect(0x4E);

// The object slides ($7EF010 is its Position): 2 a frame, until its row bits show the end.
constexpr uint16_t kSlide = 2, kRowMask = 0x01F0, kEndRow = 0x01A0;

void make_object() {
    for (uint16_t i = 0; i < kObjectBytes; i += 2) wram::u16(kObject + i) = 0;
    wram::u16(kObject + State) = kNewObject;
    wram::u16(kObject + Rate) = kRateValue;
    wram::u16(kObject + Position) = kStartPosition;
    wram::u16(kObject + Row) = kStartRow;
    wram::u16(kObject + NormalPalette) = kPaletteValue;
    wram::u16(kObject + Palette) = kPaletteValue;
    wram::u16(kObject + Frames) = 0;
    for (uint32_t i = 0; i < 3; i++) wram::u8(kObject + Script + i) = uint8_t(kScriptAddress >> (8 * i));
}

}  // namespace

void HurryUp::check() {
    if (wram::u16(kMode) == kNoWarningMode) return;
    if (wram::u16(kMinutes) != 0 || wram::u16(kSecondTens) != kWarnTens || wram::u16(kSeconds) != kWarnSeconds) return;
    make_object();
    wram::u16(kWarning) |= kBegun;
    sound::play(kWarningSound);
}

void HurryUp::tick() {
    const uint16_t warning = wram::u16(kWarning);
    if (!(warning & kBegun)) { check(); return; }
    if (warning & kEnded) return;
    wram::u16(kObject + Position) = uint16_t(wram::u16(kObject + Position) - kSlide);
    if ((wram::u16(kObject + Position) & kRowMask) != kEndRow) return;
    wram::u16(kWarning) |= kEnded;
    wram::u16(kObject + State) = 0;
}

}  // namespace stage

extern "C" {
void HurryUp_Check(void) { stage::HurryUp::check(); Ret_RTL(); }
void HurryUp_Tick(void) { stage::HurryUp::tick(); Ret_RTL(); }
}
