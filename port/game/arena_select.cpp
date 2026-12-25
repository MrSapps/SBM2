// The arena select (CC:2399-26E8): the battle menu's arena row leads here. A count of the arenas steps with left and
// right (the arena's picture changes with it, arena_preview.cpp); Start or A chooses, B goes back to the rules. Two
// arrows beside the count blink.
#include "arena_preview.hpp"
#include "battle_settings.hpp"
#include "menu.hpp"
#include "menu_input.hpp"
#include "scene.hpp"
#include "scene_codes.hpp"
#include "scene_screen.hpp"
#include "sound.hpp"

namespace {

using scene::Task;
namespace to = scene::to;

namespace code {
constexpr uint16_t kChoosing = 0x242A, kConfirmed = 0x247D, kFlashing = 0x249C, kLeaving = 0x24D8;
constexpr uint16_t kArrowBlink = 0x2550, kArrowDraw = 0x2616;
// The two arrows' tasks are found by the code they run; blinking switches their animations.
constexpr uint16_t kArrowA = 0x26E4, kArrowB = 0x26E3;
constexpr uint16_t kArrowAStart = 0x261B, kArrowAShown = 0x2659, kArrowBStart = 0x267F, kArrowBShown = 0x26BD;
}  // namespace code

constexpr uint32_t kArena = battle_settings::menu::kArena, kExtraArenas = 0x001CB5;
constexpr uint16_t kHighest = 9, kHighestWithExtras = 11;        // the last count; the extra stages add two
constexpr uint32_t kLastCount = 0x7F401E, kFirstCount = 0x7F4020;
constexpr uint32_t kRepeatTimer = 0x7F404E;
constexpr uint32_t kPadNew = 0x7F402E;
constexpr uint32_t kDrawOffset = 0x46;
constexpr uint16_t kCountAt = 0x0410;                            // where the count's column is drawn
constexpr uint16_t kSelectScrollBase = 0x03E0;

constexpr uint16_t kConfirmFrames = 0x60, kFlashFrames = 0x40;
constexpr uint32_t kArrowsAppearScript = 0xC77CDF, kArrowAScript = 0xC77C94, kArrowBScript = 0xC77CB5;

// The arrows: where they are, how they look, how fast they blink.
constexpr uint8_t kArrowALook = 0x31, kArrowBLook = 0x73, kBlinkFlag = 0x40, kPhaseFlag = 0x80;
constexpr uint16_t kArrowAX = 0x3C, kArrowBX = 0xC4, kArrowY = 0xC4, kArrowsX = 0x40, kArrowsSpeed = 0x0500;
constexpr uint16_t kBlinkFrames = 0x1A;
constexpr uint16_t kPhase = 0x1F, kSpeed = Task::Wait, kBlinkLeft = 0x22, kBlinkEvery = 0x24;

// ---- the count ----

// CC:61AA  The count steps up and down with right and left, round and round, a step a frame while held. The screen's
// task then goes on at the arena's change (arena_preview.cpp) and keeps its own code.
void step_count(Task t) {
    using Poll = scenes::RepeatingPad::Poll;
    const Poll input = scenes::RepeatingPad({kRepeatTimer, 1, 1}).poll(scenes::Pad::Left | scenes::Pad::Right,
                                                                     uint16_t(scenes::Pad::Left)).poll;
    if (input == Poll::Waiting || input == Poll::Idle) return;
    const uint16_t highest = wram::u16(kLastCount);
    auto count = wram::u16(kArena);
    if (input == Poll::Higher) count = count == highest ? uint16_t(0) : uint16_t(count + 1);
    else count = count == 0 ? highest : uint16_t(count - 1);
    menu::CountColumn::draw(kCountAt, count);
    t.keep_code();
    t.go_on_at(arena_preview::kChange);
}

void draw_count() {
    wram::u16(kDrawOffset) = kCountAt;
    menu::CountColumn::draw(kCountAt, wram::u16(kArena));
}

// ---- choosing ----

void open(Task t) {
    scene_screen::turn_off();
    wram::u16(kLastCount) = wram::u16(kExtraArenas) ? kHighestWithExtras : kHighest;
    wram::u16(kFirstCount) = 0;
    arena_preview::aim_scroll(wram::u16(kArena), kSelectScrollBase);
    draw_count();
    t.keep_code(code::kChoosing);
    t.go_on_at(arena_preview::kChange);
}

void choose(Task t) {
    const uint16_t pressed = wram::u16(kPadNew);
    if (pressed & (scenes::Pad::Start | scenes::Pad::A)) return t.go_on_at(code::kConfirmed);
    if (pressed & uint16_t(scenes::Pad::B)) return t.go_on_at(to::kBattleRules);
    draw_count();
    step_count(t);
}

void confirm(Task t) {
    sound::play(sound::Effect::MenuConfirm);
    t.u16(Task::Wait) = kConfirmFrames;
    t.go_on_at(code::kFlashing);
}

// The arrows stay lit while the music fades.
void flash(Task t) {
    if (!t.waited()) return;
    t.u16(Task::Wait) = kFlashFrames;
    t.start(scene::kFadeOut);
    sound::send_volume();
    t.go_on_at(code::kLeaving);
}

void leave(Task t) {
    if (t.waited()) t.hand_over(to::kBattle);
}

// ---- the arrows ----

void open_arrows(Task t) {
    t.show(kArrowsAppearScript);
    t.u8(Task::Flags) = kArrowALook;
    t.place(kArrowsX, kArrowY);
    t.u16(kSpeed) = kArrowsSpeed;
    t.u16(kBlinkLeft) = kBlinkFrames;
    t.u16(kBlinkEvery) = kBlinkFrames;
    t.u8(kPhase) = 0;
    t.go_on_at(code::kArrowBlink);
}

// The task that runs `code` runs `then`.
void retarget(uint16_t from, uint16_t then) {
    if (const auto arrow = scene::find(from)) arrow->go_on_at(then);
}

void run_arrows(Task t) {
    if (Task(0).u16(0) == code::kFlashing) {           // the screen is leaving: both arrows stay lit
        retarget(code::kArrowA, code::kArrowAShown);
        retarget(code::kArrowB, code::kArrowBShown);
        t.go_on_at(code::kArrowDraw);
    }
    t.draw();
    menu::TaskPosition(t.record()).move_x_mirrored(t.u16(kSpeed));
    if (!t.waited(kBlinkLeft)) return;
    t.u16(kBlinkLeft) = t.u16(kBlinkEvery);
    t.u8(Task::Flags) ^= kBlinkFlag;
    t.u8(kPhase) ^= kPhaseFlag;
    if (t.u8(kPhase) & kPhaseFlag) retarget(code::kArrowB, code::kArrowBStart);
    else retarget(code::kArrowA, code::kArrowAStart);
}

// An arrow starts an animation (the look and the place only the first time), runs `then` and draws.
void start_arrow(Task t, uint32_t script, uint8_t look, uint16_t x, uint16_t then) {
    t.show(script);
    if (look) {
        t.u8(Task::Flags) = look;
        t.place(x, kArrowY);
    }
    t.go_on_at(then);
    t.draw();
}
void arrow_a_starts(Task t) { start_arrow(t, kArrowAScript, kArrowALook, kArrowAX, code::kArrowA); }
void arrow_a_shown(Task t) { start_arrow(t, kArrowBScript, 0, 0, code::kArrowA); }
void arrow_b_starts(Task t) { start_arrow(t, kArrowAScript, kArrowBLook, kArrowBX, code::kArrowB); }
void arrow_b_shown(Task t) { start_arrow(t, kArrowBScript, 0, 0, code::kArrowB); }

}  // namespace

extern "C" {
void Scenes_StageSelectOpen(void) { scene::run(open); }
void Scenes_StageSelectChoose(void) { scene::run(choose); }
void Scenes_StageSelectConfirm(void) { scene::run(confirm); }
void Scenes_StageSelectFlash(void) { scene::run(flash); }
void Scenes_StageSelectLeave(void) { scene::run(leave); }
void Scenes_StageSelectArrowsAppear(void) { scene::run(open_arrows); }
void Scenes_StageSelectArrows(void) { scene::run(run_arrows); }
void Scenes_ArrowAStart(void) { scene::run(arrow_a_starts); }
void Scenes_ArrowAShown(void) { scene::run(arrow_a_shown); }
void Scenes_ArrowBStart(void) { scene::run(arrow_b_starts); }
void Scenes_ArrowBShown(void) { scene::run(arrow_b_shown); }
}
