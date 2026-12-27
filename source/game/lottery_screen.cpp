// The lottery. After the champion screen of a match that is played with it a wheel spins and slows; six prizes light up
// in turn until the roll stops, and the champion has the prize it stops on in the next match. Then the battle menu
// comes back.
#include "menu.hpp"
#include "scene.hpp"
#include "screens.hpp"
#include "scene_graphics.hpp"
#include "screen.hpp"
#include "scene_plane.hpp"
#include "scene_random.hpp"
#include "scene_screen.hpp"
#include "scene_tasks.hpp"
#include "sound.hpp"
#include "state.hpp"
#include "data.hpp"

namespace {

using scene::Task;

// The steps that others go on to.
void spin(Task t), prize_open(Task t), stop(Task t), arrow(Task t), buttons_open(Task t), wait(Task t);
void roll(Task t), rolled(Task t), blink(Task t), leave(Task t), buttons(Task t), prize_lit(Task t);

constexpr sound::Music kSongs = sound::Music::Prizes;
constexpr int kTune = 1;
constexpr data::Ref kBanks = data::Name::LotteryBanks, kTiles = data::Name::LotteryTiles, kMap = data::Name::LotteryMap, kPalettes = data::Name::LotteryPalettes;
constexpr data::Ref kStoppedColour = data::Name::LotteryStoppedColour;       // the backdrop's colour once the wheel stands

// The wheel: the plane's centre and settings, its first matrix, how fast it turns and where it starts (degrees).
constexpr uint16_t kCentre = 0x80, kSettings = 0xC0, kFirstMatrix = 0x7F00;
constexpr uint16_t kSpinStart = 0x1000, kAngleStart = 0x86, kSpinStop = 0xD0, kAngleWrap = 0x0169, kWheelScale = 0xD0;
constexpr uint16_t kPrizes = 6, kNoPrize = 0x0F;

struct Lottery {
    uint16_t speed, angle;             // of the wheel
    uint16_t lit;                      // the prize that is
    uint16_t step_wait, step_length;   // frames until the next one is
    uint16_t last_steps;               // left, when the roll ends
    uint16_t blink_frame, prize;       // the roll is over
};
Lottery &own(Task t) { return t.own<Lottery>(); }
struct Prize { uint16_t number; };

constexpr uint16_t kRollBase = 0x0200, kLuckyRoll = 0x40, kFirstStep = 2, kSlowStep = 0x0C, kSlowerBy = 8, kLastStepsBase = 0x0A;
constexpr uint16_t kStopWait = 0x40, kFirstLit = 8;
constexpr uint16_t kBlinkEnd = 0xE8, kBlinkSkipFrom = 0x40, kBlinkSkipTo = 0xE7, kFadeOutFrames = 0x20;

// ---- opening and the wheel ----

void open(Task t) {
    scene::play_music(kSongs, kTune);
    sound::stop_effects();
    scene_screen::turn_off();
    scene::load_banks(kBanks);
    scene_graphics::Loader::unpack_nibbles(kTiles);
    scene_graphics::Loader::copy_rows(kMap);
    scene::load_palettes(kPalettes);
    g_state->graphics.colours[0] = 0;
    t.start(scene::fade_in);
    scene_graphics::Loader::clear_scroll();
    scene_plane::enter();
    scene_plane::zoom_about(kFirstMatrix, kCentre, kCentre);
    scene_plane::set_settings(kSettings);
    scene_plane::set_turn(0, 0);
    own(t).speed = kSpinStart;
    own(t).angle = kAngleStart;
    sound::play(sound::Effect::CueAccepted);
    t.go_on(spin);
}

// The faster it turns the more it slows: by an eighth below 0x100, a sixteenth below 0x200, a 32nd below 0x400,
// else a 64th.
unsigned slowing_shift(uint16_t speed) {
    return speed < 0x100 ? 3 : speed < 0x200 ? 4 : speed < 0x400 ? 5 : 6;
}

void start_prizes(Task t) {
    for (uint16_t prize = 0; prize < kPrizes; prize++)
        if (const auto task = t.start(prize_open, scene_task::TaskList::kDefaultPriority)) task->own<Prize>().number = prize;
    own(t).lit = scene_random::next() & 3;
    own(t).step_wait = kFirstStep;
    own(t).step_length = kFirstStep;
    t.go_on(stop);
}

void spin(Task t) {
    scene_screen::turn_plane(own(t).speed, own(t).angle);
    const uint16_t speed = own(t).speed;
    const uint16_t slower = uint16_t(speed - (speed >> slowing_shift(speed)));
    own(t).speed = slower;
    if (slower < kSpinStop) return start_prizes(t);
    uint16_t angle = uint16_t((slower >> 5) + own(t).angle);
    if (angle >= kAngleWrap) angle -= kAngleWrap;
    own(t).angle = angle;
}

void stop(Task t) {
    scene_screen::turn_plane(kWheelScale, 0);
    g_state->graphics.colours[0] = data::word(kStoppedColour);
    t->wait = kStopWait;
    own(t).lit = kFirstLit;
    t.start(arrow);
    t.start(buttons_open);
    t.go_on(wait);
}

// ---- the roll ----

// A press or the wait starts the roll; the champion's lucky flag makes it shorter.
void wait(Task t) {
    if (!scene::confirmed_on_any_pad() && !t.waited()) return;
    own(t).last_steps = 0;
    t->wait = uint16_t((scene_random::next() & 0x1F) + kRollBase);
    if (g_state->menu.options.played_by[g_state->battle.winner & 3])
        t->wait = uint16_t(t->wait - kRollBase + kLuckyRoll);
    t.go_on(roll);
}

// The light moves on one prize; with the steps left running out the roll is over.
void light_moves_on(Task t) {
    own(t).step_wait = own(t).step_length;
    uint16_t lit = uint16_t(own(t).lit + 1);
    if (lit >= kPrizes) {
        if (own(t).step_length >= kSlowStep) own(t).step_length += kSlowerBy;
        lit = 0;
    }
    own(t).lit = lit;
    if (own(t).last_steps && t.waited(own(t).last_steps)) {
        sound::play(sound::Effect::CueCountdownEnd);
        return t.go_on(rolled);
    }
    sound::play(sound::Effect::CueCountdown);
}

void roll(Task t) {
    if (t.waited(own(t).step_wait)) light_moves_on(t);
    if (own(t).step_length >= kSlowStep) return;
    if (!t.waited() && !scene::confirmed_on_any_pad()) return;
    // the roll ends: a few last steps, slow ones
    own(t).step_wait = kSlowStep;
    own(t).step_length = kSlowStep;
    own(t).last_steps = uint16_t((scene_random::next() & 1) + kLastStepsBase);
}

void rolled(Task t) {
    own(t).blink_frame = 0;
    own(t).prize = own(t).lit;
    t.go_on(blink);
}

// The prize lights at frames 8, 0x18, 0x30, 0x50 ... 0xD0 and goes dark at 0x10, 0x20, 0x40 ... 0xE0 (the sixteen switches).
constexpr uint16_t kSwitches[] = {0x08, 0x10, 0x18, 0x20, 0x30, 0x40, 0x50, 0x60,
                                  0x70, 0x80, 0x90, 0xA0, 0xB0, 0xC0, 0xD0, 0xE0};

void blink(Task t) {
    if (own(t).blink_frame >= kBlinkSkipFrom && scene::confirmed_on_any_pad()) own(t).blink_frame = kBlinkSkipTo;
    const uint16_t frame = ++own(t).blink_frame;
    for (unsigned k = 0; k < sizeof kSwitches / sizeof *kSwitches; k++) {
        if (frame != kSwitches[k]) continue;
        own(t).lit = k % 2 == 0 ? own(t).prize : kNoPrize;
        return;
    }
    if (frame != kBlinkEnd) return;
    t->wait = kFadeOutFrames;
    sound::fade_out_music();
    t.start(scene::fade_out);
    t.go_on(leave);
}

void leave(Task t) {
    if (!t.waited()) return;
    for (BattleOptions *options : {&g_state->battle.options, &g_state->menu.options}) {
        options->prize = own(t).prize;
        options->champion = g_state->battle.winner & 3;
    }
    scene_task::TaskList::clear();
    core::Screen::set_up_scene();
    t.go_on(screens::battle_menu);
}

// ---- the arrow, the buttons and the prizes ----

constexpr uint8_t kLook = 0x30;
constexpr data::Ref kArrowScript = data::Name::LotteryArrowScript, kButtonsScript = data::Name::LotteryButtonsScript;

void sprite(Task t, uint16_t x, uint16_t y, uint32_t script, Task::State then) {
    t.place(x, y);
    t->look = kLook;
    t.show(script);
    t.go_on(then);
}

void arrow(Task t) { sprite(t, 0x88, 0x30, kArrowScript, scene::show); }
void buttons_open(Task t) { sprite(t, 0x80, 0xC8, kButtonsScript, buttons); }

// The buttons are shown until the roll has begun to end (the screen's task knows).
void buttons(Task t) {
    if (own(scene::screen_task()).step_length >= kSlowStep) return t.end();
    t.draw();
}

// A prize: its picture and its place round the wheel; lit while it is the roll's.
constexpr data::Ref kPrizeScripts = data::Name::LotteryPrizeScripts, kPrizePlaces = data::Name::LotteryPrizePlaces;
constexpr uint8_t kDarkLook = 0x02, kLitLook = 0x00;

void prize_open(Task t) {
    const uint16_t number = t.own<Prize>().number;
    t.show(data::place(kPrizeScripts + 3u * number));
    t.place(data::word(kPrizePlaces + 4u * number), data::word(kPrizePlaces + 4u * number + 2));
    t.go_on(prize_lit);
}

void prize_lit(Task t) {
    t->look = own(scene::screen_task()).lit == t.own<Prize>().number ? kLitLook : kDarkLook;
    t.draw();
}

}  // namespace

void screens::lottery(Task t) { open(t); }
