// A stage's introduction: see stage_intro.hpp.
#include "stage_intro.hpp"

#include "frame_wait.hpp"
#include "object_list.hpp"
#include "objects.hpp"
#include "screen.hpp"
#include "sprites.hpp"
#include "stage_setup.hpp"
#include "stage_start.hpp"
#include "wram.hpp"

namespace stage::intro {
namespace {

namespace addr = wram::addr;

// Where the introduction is entered: at its start, after a wait, and when the screen is dark again.
enum class At : uint32_t {
    Start = 0xC10CE6,
    ScreenOff = 0xC10D19,
    Frame = 0xC10D4E,
    FadedOut = 0xC10D72,
};
constexpr uint32_t kScreenOffWait = 0xC10D11, kFrameWait = 0xC10D46;   // the loops of its waits
constexpr uint32_t kFadeOut = 0xC00BD6;                                // (it waits)

constexpr uint16_t kLevel = 0x000F, kBossLevel = 7;    // of CurrentStage; a boss has no introduction
constexpr uint16_t kLoading = 0xFFFF;                  // NmiOff
constexpr uint16_t kScreenMode = 1;
constexpr uint32_t kScreenDisplay = 0x2100;
constexpr uint8_t kScreenOff = 0x80;

constexpr uint32_t kCurrentObject = 0x6A;              // a 24-bit pointer

// The picture's object, in the first slot of the spawned ones.
constexpr uint16_t kPicture = 0x8500;
constexpr uint16_t kState = 0x9000, kFlags = 0x0C00;
constexpr uint16_t kStartX = 0x0140, kY = 0x0070;

// Its slide.
constexpr uint16_t kProgress = 0xC0, kFramesHeld = 0xC2;   // fields of the object
namespace progress {
constexpr uint16_t InTheMiddle = 1, Leaves = 2, Gone = 4;
}
constexpr uint16_t kStep = 0x10, kMiddle = 0x83, kHold = 0x80;
constexpr uint16_t kColumn = 0x01F0, kGoneColumn = 0x01A0;

constexpr uint32_t kPalette = 0x7E2420, kPaletteBytes = 0x200;
constexpr uint32_t kPictureColours = kPalette + 0x100, kPictureColourBytes = 0x20;

namespace rom {
constexpr uint32_t kAnimations = 0xC1D056;   // 3 bytes a stage: its picture's list of animations
constexpr uint32_t kNumbers = 0xC1CF96;      // a word a stage: the number in it
constexpr uint32_t kColours = 0xC1D886;
}  // namespace rom

Object picture() { return Object(kPicture); }

void make_current() {
    wram::u16(kCurrentObject) = kPicture;
    wram::u8(kCurrentObject + 2) = 0x7E;
}

void prepare() {
    core::end_frame_wait();
    core::Screen::set_mode(kScreenMode);
    load_intro_tiles();
    object_list::reset();
    place_picture();
    load_palette();
    play_intro_music();
    wram::u16(addr::NmiOff) = 0;
    core::begin_frame_wait(kFrameWait);
}

// True when the introduction goes on in the caller at once.
bool start() {
    wram::u16(addr::PlayerCutsceneLock) = 0;
    if ((wram::u16(addr::CurrentStage) & kLevel) == kBossLevel) return true;
    wram::u16(addr::NmiOff) = kLoading;
    core::take_interrupts();
    reset_for_stage();
    WriteLong8(kScreenDisplay, kScreenOff);
    core::begin_frame_wait(kScreenOffWait);
    return false;
}

bool run_frame() {
    core::end_frame_wait();
    wram::u16(addr::LogicDone) = 0;
    core::take_interrupts();
    core::Screen::fade_up_step();
    slide_picture();
    draw_picture();
    ++wram::u16(addr::LogicDone);
    if (picture().u16(kProgress) & progress::Gone) return CallLongC(kFadeOut, uint32_t(At::FadedOut));
    core::begin_frame_wait(kFrameWait);
    return false;
}

}  // namespace

void place_picture() {
    make_current();
    const Object p = picture();
    p.clear();
    p.u16(Object::State) = kState;
    p.u16(Object::Flags) = kFlags;
    p.u16(Object::X) = kStartX;
    p.u16(Object::Y) = kY;
    const uint16_t stage = wram::u16(addr::CurrentStage);
    p.set_ai(wram::rom24(rom::kAnimations + 3u * stage));
    p.u16(Object::AnimNumber) = uint16_t(wram::rom16(rom::kNumbers + 2u * stage) << 1);
}

void load_palette() {
    for (uint32_t i = 0; i < kPaletteBytes; i += 2) wram::u16(kPalette + i) = 0;
    for (uint32_t i = 0; i < kPictureColourBytes; i += 2) wram::u16(kPictureColours + i) = wram::rom16(rom::kColours + i);
}

void slide_picture() {
    if (!core::Screen::is_lit()) return;
    const Object p = picture();
    auto progress = p.u16(kProgress);
    if (!(progress & progress::Leaves)) {
        if (progress & progress::InTheMiddle) {
            if (++p.u16(kFramesHeld) < kHold) return;
            progress |= progress::Leaves;
        } else {
            p.u16(Object::X) -= kStep;
            if (p.u16(Object::X) < kMiddle) progress |= progress::InTheMiddle;
            return;
        }
    }
    p.u16(Object::X) -= kStep;
    if ((p.u16(Object::X) & kColumn) == kGoneColumn) progress |= progress::Gone;
}

void draw_picture() {
    sprites::clear();
    make_current();
    const Object p = picture();
    p.restart_own_animation();
    p.animate_own();
    sprites::draw_enemy(p);
}

}  // namespace stage::intro

extern "C" {

void StageIntro_Step(void) {
    using namespace stage::intro;
    SetM8(0);
    SetX8(0);
    switch (At(g_entry_pc)) {
    case At::Start: if (start()) Ret_RTL(); return;
    case At::ScreenOff: return prepare();
    case At::Frame: if (run_frame()) Ret_RTL(); return;
    case At::FadedOut: return Ret_RTL();
    }
}

void StageIntro_PlacePicture(void) { stage::intro::place_picture(); Ret_RTL(); }
void StageIntro_LoadPalette(void) { stage::intro::load_palette(); Ret_RTL(); }
void StageIntro_SlidePicture(void) { stage::intro::slide_picture(); Ret_RTL(); }
void StageIntro_DrawPicture(void) { stage::intro::draw_picture(); SetM8(0); Ret_RTL(); }

}
