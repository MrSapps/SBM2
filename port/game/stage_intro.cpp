// A stage's introduction: see stage_intro.hpp.
#include "stage_intro.hpp"
#include "palette.hpp"

#include "flow.hpp"
#include "object_list.hpp"
#include "objects.hpp"
#include "screen.hpp"
#include "sprites.hpp"
#include "stage_setup.hpp"
#include "stage_start.hpp"
#include "state.hpp"
#include "data.hpp"

namespace stage::intro {
namespace {

constexpr uint16_t kLevel = 0x000F, kBossLevel = 7;    // of CurrentStage; a boss has no introduction
constexpr uint16_t kLoading = 0xFFFF;                  // the frame sends nothing

// The picture's object, in the first slot of the spawned ones.
constexpr uint16_t kPicture = 0x8500;
constexpr uint16_t kState = 0x9000, kFlags = 0x0C00;
constexpr uint16_t kStartX = 0x0140, kY = 0x0070;

// Its slide.
namespace progress {
constexpr uint16_t InTheMiddle = 1, Leaves = 2, Gone = 4;
}
constexpr uint16_t kStep = 0x10, kMiddle = 0x83, kHold = 0x80;
constexpr uint16_t kColumn = 0x01F0, kGoneColumn = 0x01A0;

constexpr int kPictureRow = 8;

namespace tables {
constexpr data::Ref kAnimations = data::Name::StageIntroAnimations;   // 3 bytes a stage: its picture's list of animations
constexpr data::Ref kNumbers = data::Name::StageIntroNumbers;      // a word a stage: the number in it
constexpr data::Ref kColours = data::Name::StageIntroColours;
}  // namespace tables

Object picture() { return Object(kPicture); }

}  // namespace

void start() {
    g_state->player.held = 0;
    if ((g_state->stage.number & kLevel) == kBossLevel) return;
    g_state->frame.loading = kLoading;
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
    g_state->frame.loading = 0;
    flow::next_frame(flow::Step::IntroFrame);
}

void run_frame() {
    g_state->frame.logic_done = 0;
    core::Screen::fade_up_step();
    slide_picture();
    draw_picture();
    ++g_state->frame.logic_done;
    if (picture()->progress & progress::Gone) return core::Screen::fade_out();
    flow::next_frame(flow::Step::IntroFrame);
}

void place_picture() {
    const Object p = picture();
    p.clear();
    p->state = kState;
    p->flags = kFlags;
    p->x = kStartX;
    p->y = kY;
    const uint16_t stage = g_state->stage.number;
    p.set_animation(data::place(tables::kAnimations + 3u * stage));
    p->animation_number = uint16_t(data::word(tables::kNumbers + 2u * stage) << 1);
}

void load_palette() {
    for (uint16_t &colour : g_state->graphics.colours) colour = 0;
    core::Palette::set_row(kPictureRow, tables::kColours);
}

void slide_picture() {
    if (!core::Screen::is_lit()) return;
    const Object p = picture();
    uint16_t &progress = p->progress;
    if (!(progress & progress::Leaves)) {
        if (progress & progress::InTheMiddle) {
            if (++p->frames_held < kHold) return;
            progress |= progress::Leaves;
        } else {
            p->x -= kStep;
            if (p->x < kMiddle) progress |= progress::InTheMiddle;
            return;
        }
    }
    p->x -= kStep;
    if ((p->x & kColumn) == kGoneColumn) progress |= progress::Gone;
}

void draw_picture() {
    sprites::clear();
    const Object p = picture();
    p.restart_own_animation();
    p.animate_own();
    sprites::draw_enemy(p);
}

}  // namespace stage::intro
