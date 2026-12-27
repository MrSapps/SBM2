// The continue screen. After the last life is lost the game shows the password of the world and asks
// whether to go on, counting down from 10. Start or A chooses, left and right move the cursor between continuing and
// ending; when the count runs out the game is over. Continuing starts the stage again with four lives, ending goes
// back to the start.
#include "menu.hpp"
#include "menu_input.hpp"
#include "password_screen.hpp"
#include "scene.hpp"
#include "screens.hpp"
#include "scene_screen.hpp"
#include "sound.hpp"
#include "state.hpp"
#include "data.hpp"

namespace {

using scene::Task;

// The steps that others go on to.
void ask(Task t), choose(Task t), fade(Task t), leave(Task t), wait_for_answer(Task t), answer(Task t);
void rise(Task t);

constexpr sound::Music kSongs = sound::Music::Menus;
constexpr int kTune = 3;
constexpr scene::Graphics kGraphics = {data::Name::SceneBanksContinue, data::Name::ScenePalettesContinue, data::Name::SceneBlocksContinue};

// What was chosen (and what the cursor is on).
enum Choice : uint16_t { Waiting = 0, Continue = 1, End = 2 };
struct Asked { uint16_t chosen, cursor; };
Asked &own(Task t) { return t.own<Asked>(); }
constexpr uint16_t kFrames = 0x02C4, kFadeWait = 0x80, kFadeFrames = 0x20, kRedrawMask = 0x3F, kLives = 4;

// The world's password, shown as the password screen shows what is typed, which starts with it.
constexpr data::Ref kRowCells = data::Name::ContinueRowCells, kRowTiles = data::Name::ContinueRowTiles;
constexpr uint16_t kFirstWorld = 0x10, kWorldMask = 0x70;

// "Continue?" at the bottom, which becomes the answer: "game over" stays, "continue" shows and then rises off the screen.
constexpr data::Ref kQuestionScript = data::Name::ContinueQuestionScript, kEndScript = data::Name::ContinueEndScript, kContinueScript = data::Name::ContinueScript, kRiseScript = data::Name::ContinueRiseScript;
constexpr uint16_t kTitleX = 0x80, kTitleY = 0xC8, kRiseFirst = 0x10, kRiseStep = 8, kGone = 0xFFE0;
constexpr uint8_t kTitleLook = 0x30;

// The password of the world the player lost in: four digits, 4 bytes a world from the second.
void show_password() {
    const uint16_t world = uint16_t(g_state->stage.number - kFirstWorld);
    const uint16_t first = uint16_t((world & kWorldMask) >> 2);
    for (unsigned k = 0; k < password_screen::kDigits; k++)
        g_state->password.last_entered[k] = data::byte(password_screen::kPasswords + first + k);
    password_screen::draw_digits(g_state->password.last_entered, kRowCells, kRowTiles);
}

void open(Task t) {
    scene::play_music(kSongs, kTune);
    scene_screen::turn_off();
    scene::load_graphics(kGraphics);
    scenes::MenuCursor::set_limits(0, Continue);
    t.start(scene::fade_in);
    t->wait = kFrames;
    own(t).chosen = Waiting;
    own(t).cursor = 0;
    show_password();
    t.start(ask);
    t.go_on(choose);
}

void wait_to_fade(Task t) {
    t->wait = kFadeWait;
    t.go_on(fade);
}

void choose(Task t) {
    if (scene::fading()) return;
    if (scene::confirmed()) {
        own(t).chosen = uint16_t(own(t).cursor + 1);
        sound::play(sound::Effect::MenuConfirm);
        return wait_to_fade(t);
    }
    if (t.waited()) {                                  // the count ran out
        own(t).chosen = End;
        return wait_to_fade(t);
    }
    if (!(t->wait & kRedrawMask)) menu::draw_countdown(t->wait);
    scenes::MenuCursor(own(t).cursor).run(scenes::MenuCursor::Axis::Horizontal, menu::ChoiceColumn::draw);
}

void fade(Task t) {
    if (!t.waited()) return;
    t->wait = kFadeFrames;
    sound::fade_out_music();
    t.start(scene::fade_out);
    t.go_on(leave);
}

void leave(Task t) {
    if (!t.waited()) return;
    const uint16_t chosen = own(t).chosen;
    if (chosen == Waiting || chosen == End) {
        t->next = scene::Next::Restart;
        return;
    }
    g_state->mode.lives = kLives;
    t->next = scene::Next::Stage;
}

// ---- the question and its answer ----

void ask(Task t) {
    t.place(kTitleX, kTitleY);
    t->look = kTitleLook;
    t.show(kQuestionScript);
    t.go_on(wait_for_answer);
}

void wait_for_answer(Task t) {
    t.draw();
    const uint16_t chosen = own(scene::screen_task()).chosen;
    if (chosen == Waiting) return;
    if (chosen == End) {
        t.show(kEndScript);
        t.go_on(scene::show);
    } else {
        t.show(kContinueScript);
        t.go_on(answer);
    }
}

// "Continue" has been shown: it rises off the screen.
void answer(Task t) {
    if (!t.draw()) return;
    t.show(kRiseScript);
    t->y = uint16_t(t->y - kRiseFirst);
    t.go_on(rise);
}

void rise(Task t) {
    t.draw();
    const uint16_t y = uint16_t(t->y - kRiseStep);
    t->y = y;
    if (y & 0x8000 && y < kGone) t.end();
}

}  // namespace

void screens::continue_game(Task t) { open(t); }
