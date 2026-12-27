// A stage's introduction: see stage_intro.hpp.
#include "stage_intro.hpp"

#include "flow.hpp"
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

constexpr uint16_t kLevel = 0x000F, kBossLevel = 7;    // of CurrentStage; a boss has no introduction
constexpr uint16_t kLoading = 0xFFFF;                  // NmiOff
constexpr uint32_t kScreenDisplay = 0x2100;
constexpr uint8_t kScreenOff = 0x80;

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

}  // namespace

void start() {
    wram::u16(addr::PlayerCutsceneLock) = 0;
    if ((wram::u16(addr::CurrentStage) & kLevel) == kBossLevel) return;
    wram::u16(addr::NmiOff) = kLoading;
    reset_for_stage();
    core::Screen::show(core::Screen::kOff);
    flow::next_frame(flow::Step::IntroPrepare);
}

void prepare() {
    core::Screen::set_up_field();
    load_intro_tiles();
    object_list::reset();
    place_picture();
    load_palette();
    play_intro_music();
    wram::u16(addr::NmiOff) = 0;
    flow::next_frame(flow::Step::IntroFrame);
}

void run_frame() {
    wram::u16(addr::LogicDone) = 0;
    core::Screen::fade_up_step();
    slide_picture();
    draw_picture();
    ++wram::u16(addr::LogicDone);
    if (picture().u16(kProgress) & progress::Gone) return core::Screen::fade_out();
    flow::next_frame(flow::Step::IntroFrame);
}

void place_picture() {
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
    const Object p = picture();
    p.restart_own_animation();
    p.animate_own();
    sprites::draw_enemy(p);
}

}  // namespace stage::intro
