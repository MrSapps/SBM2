// The continue screen (CC:41D5-4676). After the last life is lost the game shows the password of the world and asks
// whether to go on, counting down from 10. Start or A chooses, left and right move the cursor between continuing and
// ending; when the count runs out the game is over. Continuing starts the stage again with four lives, ending goes
// back to the start.
#include "menu.hpp"
#include "menu_input.hpp"
#include "password_screen.hpp"
#include "scene.hpp"
#include "scene_codes.hpp"
#include "scene_screen.hpp"
#include "sound.hpp"

namespace {

using scene::Task;
namespace to = scene::to;
namespace addr = wram::addr;

namespace code {
constexpr uint16_t kChoose = 0x42F1, kFade = 0x4362, kLeave = 0x439E;
constexpr uint16_t kTitleWait = 0x45B3, kAnswerEnd = 0x460B, kAnswerContinue = 0x4610, kAnswerRise = 0x4648;
constexpr uint16_t kTitle = 0x4578;
}  // namespace code

constexpr uint32_t kSongs = 0xC3A267;
constexpr uint8_t kTune = 4;
constexpr scene::Graphics kGraphics = {0xCC6F6E, 0xCC6F3E, 0xCC4667};

// The screen's own task: the frames left, then what was chosen (and what the cursor is on).
constexpr uint16_t kChosen = 0x30, kCursor = 0x32;
enum Choice : uint16_t { Waiting = 0, Continue = 1, End = 2 };
constexpr uint32_t kRecords = 0x7F0000;
constexpr uint16_t kFrames = 0x02C4, kFadeWait = 0x80, kFadeFrames = 0x20, kRedrawMask = 0x3F, kLives = 4;

// The world's password, shown as the password screen shows what is typed (the digits are kept for it as well).
constexpr uint32_t kDigitWords = addr::PasswordDigits, kLastEntered = 0x001C60;   // (password_screen.cpp)
constexpr uint32_t kRowCells = 0xCC1B32, kRowTiles = 0xCC1B4A;
constexpr uint16_t kFirstWorld = 0x10, kWorldMask = 0x70, kPasswordBytes = 4;

// "Continue?" at the bottom, which becomes the answer: "game over" stays, "continue" shows and then rises off the screen.
constexpr uint32_t kQuestionScript = 0xC6F031, kEndScript = 0xC6F04E, kContinueScript = 0xC6F0EB, kRiseScript = 0xC6F100;
constexpr uint16_t kTitleX = 0x80, kTitleY = 0xC8, kRiseFirst = 0x10, kRiseStep = 8, kGone = 0xFFE0;
constexpr uint8_t kTitleLook = 0x30;

// The password of the world the player lost in: four digits, 4 bytes a world from the second.
void show_password() {
    const uint16_t world = uint16_t(wram::u16(addr::CurrentStage) - kFirstWorld);
    const uint16_t first = uint16_t((world & kWorldMask) >> 2);
    for (unsigned k = 0; k < password_screen::kDigits; k++) {
        const uint16_t digit = wram::rom8(password_screen::kPasswords + first + k);
        wram::u16(kDigitWords + 2 * k) = digit;
        wram::u16(kLastEntered + 2 * k) = digit;
    }
    password_screen::draw_digits(kRowCells, kRowTiles);
}

void open(Task t) {
    scene::play_music(kSongs, kTune);
    scene_screen::turn_off();
    scene::load_graphics(kGraphics);
    scenes::MenuCursor::set_limits(0, Continue);
    t.start(scene::kFadeIn);
    t.u16(Task::Wait) = kFrames;
    t.u16(kChosen) = Waiting;
    t.u16(kCursor) = 0;
    show_password();
    t.start(code::kTitle);
    t.go_on_at(code::kChoose);
}

void wait_to_fade(Task t) {
    t.u16(Task::Wait) = kFadeWait;
    t.go_on_at(code::kFade);
}

void choose(Task t) {
    if (scene::fading()) return;
    if (scene::confirmed()) {
        t.u16(kChosen) = uint16_t(t.u16(kCursor) + 1);
        sound::play(sound::Effect::MenuConfirm);
        return wait_to_fade(t);
    }
    if (t.waited()) {                                  // the count ran out
        t.u16(kChosen) = End;
        return wait_to_fade(t);
    }
    if (!(t.u16(Task::Wait) & kRedrawMask)) menu::draw_countdown(t.u16(Task::Wait));
    scenes::MenuCursor(kRecords + t.record() + kCursor).run(scenes::MenuCursor::Axis::Horizontal, menu::ChoiceColumn::draw);
}

void fade(Task t) {
    if (!t.waited()) return;
    t.u16(Task::Wait) = kFadeFrames;
    sound::send_volume();
    t.start(scene::kFadeOut);
    t.go_on_at(code::kLeave);
}

void leave(Task t) {
    if (!t.waited()) return;
    const uint16_t chosen = t.u16(kChosen);
    if (chosen == Waiting || chosen == End) return t.hand_over(to::kRestart);
    wram::u16(addr::Lives) = kLives;
    t.hand_over(to::kStageStart);
}

// ---- the question and its answer ----

void ask(Task t) {
    t.place(kTitleX, kTitleY);
    t.u8(Task::Flags) = kTitleLook;
    t.show(kQuestionScript);
    t.go_on_at(code::kTitleWait);
}

void wait_for_answer(Task t) {
    t.draw();
    const uint16_t chosen = Task(0).u16(kChosen);
    if (chosen == Waiting) return;
    if (chosen == End) {
        t.show(kEndScript);
        t.go_on_at(code::kAnswerEnd);
    } else {
        t.show(kContinueScript);
        t.go_on_at(code::kAnswerContinue);
    }
}

// "Continue" has been shown: it rises off the screen.
void answer(Task t) {
    if (!t.draw()) return;
    t.show(kRiseScript);
    t.u16(Task::Y) = uint16_t(t.u16(Task::Y) - kRiseFirst);
    t.go_on_at(code::kAnswerRise);
}

void rise(Task t) {
    t.draw();
    const uint16_t y = uint16_t(t.u16(Task::Y) - kRiseStep);
    t.u16(Task::Y) = y;
    if (y & 0x8000 && y < kGone) t.end();
}

}  // namespace

extern "C" {
void Scenes_ContinueOpen(void) { scene::run(open); }
void Scenes_ContinueChoose(void) { scene::run(choose); }
void Scenes_ContinueFade(void) { scene::run(fade); }
void Scenes_ContinueLeave(void) { scene::run(leave); }
void Scenes_ContinueTitle(void) { scene::run(ask); }
void Scenes_ContinueTitleWait(void) { scene::run(wait_for_answer); }
void Scenes_ContinueAnswer(void) { scene::run(answer); }
void Scenes_ContinueRise(void) { scene::run(rise); }
}
