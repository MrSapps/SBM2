// The lottery (CC:5B0E-60FF). After the champion screen of a match with the lottery on ($7E5C5C) a wheel (mode 7) spins and
// slows; six prizes light up in turn until the roll stops, and the prize it stops on ($7F0034, a handicap for the next
// match) is kept at $7E5C42 / $1CB1. Then the battle menu comes back (CC:1D6E).
//   CC:5B0E open   CC:5C0A spin   CC:5CC2 stop   CC:5D1E wait   CC:5D9B roll   CC:5E3D rolled   CC:5E60 blink
//   CC:5F4A leave  CC:5FA4 arrow  CC:5FE4 buttons CC:6033 prize CC:609A prize lit
#include "menu.hpp"
#include "scene.hpp"
#include "scene_codes.hpp"
#include "scene_graphics.hpp"
#include "scene_plane.hpp"
#include "scene_random.hpp"
#include "scene_screen.hpp"
#include "scene_tasks.hpp"
#include "sound.hpp"

namespace {

using scene::Task;

namespace code {
constexpr uint16_t kSpin = 0x5C0A, kStop = 0x5CC2, kWait = 0x5D1E, kRoll = 0x5D9B, kRolled = 0x5E3D, kBlink = 0x5E60,
                   kLeave = 0x5F4A, kPrize = 0x6033, kPrizeLit = 0x609A, kArrow = 0x5FA4, kButtons = 0x5FE4,
                   kButtonsRun = 0x601F, kArrowRun = 0x5FDF;
}  // namespace code

constexpr uint32_t kSongs = 0xC3A2F7;
constexpr uint8_t kTune = 2;
constexpr uint32_t kBanks = 0xCC60F3, kTiles = 0xC4CB55, kMap = 0xC4EFC3, kPalettes = 0xCC617A;
constexpr uint32_t kStoppedColour = 0xC4F3C3;       // the backdrop's colour once the wheel stands
constexpr uint32_t kWinner = 0x7E5C3E;
constexpr uint32_t kLuckyFlags = 0x7F4050;          // a word a player: the champion's roll is shorter when set (CC:681E)
constexpr uint32_t kPrizeKept[] = {0x7E5C42, 0x001CB1}, kChampionKept[] = {0x001CAF, 0x7E5C3C};

// The wheel: the plane's centre and settings, its first matrix, how fast it turns and where it starts (degrees).
constexpr uint16_t kCentre = 0x80, kSettings = 0xC0, kFirstMatrix = 0x7F00;
constexpr uint16_t kSpinStart = 0x1000, kAngleStart = 0x86, kSpinStop = 0xD0, kAngleWrap = 0x0169, kWheelScale = 0xD0;
constexpr uint16_t kPrizes = 6, kNoPrize = 0x0F;

// What the task keeps. While the wheel turns: its speed and angle. Afterwards: the prize that is lit, the frames
// between two steps and the length of a step, the steps left when the roll ends, the frames left of the roll. When
// the roll is over: the blinking frame and the prize.
constexpr uint16_t kSpeed = 0x30, kAngle = 0x32;
constexpr uint16_t kLit = 0x30, kStepWait = 0x32, kStepLength = 0x34, kLastSteps = 0x36, kRollWait = 0x38;
constexpr uint16_t kBlinkFrame = 0x32, kPrize = 0x34, kFadeFrames = 0x22;

constexpr uint16_t kRollBase = 0x0200, kLuckyRoll = 0x40, kFirstStep = 2, kSlowStep = 0x0C, kSlowerBy = 8, kLastStepsBase = 0x0A;
constexpr uint16_t kStopWait = 0x40, kFirstLit = 8;
constexpr uint16_t kBlinkEnd = 0xE8, kBlinkSkipFrom = 0x40, kBlinkSkipTo = 0xE7, kFadeOutFrames = 0x20;

// ---- opening and the wheel ----

void open(Task t) {
    scene::play_music(kSongs, kTune);
    sound::send_fade();
    scene_screen::turn_off();
    scene::load_banks(kBanks);
    scene_graphics::Loader::unpack_nibbles(kTiles);
    scene_graphics::Loader::copy_rows(kMap);
    scene::load_palettes(kPalettes);
    wram::u16(scene::kPaletteBuffer) = 0;
    t.start(scene::kFadeIn);
    scene_graphics::Loader::clear_scroll();
    scene_plane::enter();
    scene_plane::zoom_about(kFirstMatrix, kCentre, kCentre);
    scene_plane::set_settings(kSettings);
    scene_plane::set_turn(0, 0);
    t.u16(kSpeed) = kSpinStart;
    t.u16(kAngle) = kAngleStart;
    sound::play(sound::Effect::CueAccepted);
    t.go_on_at(code::kSpin);
}

// The faster it turns the more it slows: by an eighth below $100, a sixteenth below $200, a 32nd below $400,
// else a 64th.
unsigned slowing_shift(uint16_t speed) {
    return speed < 0x100 ? 3 : speed < 0x200 ? 4 : speed < 0x400 ? 5 : 6;
}

void start_prizes(Task t) {
    for (uint16_t prize = 0; prize < kPrizes; prize++)
        if (const auto task = t.start(code::kPrize, scene_task::TaskList::kDefaultPriority)) task->u16(kLit) = prize;
    t.u16(kLit) = scene_random::next() & 3;
    t.u16(kStepWait) = kFirstStep;
    t.u16(kStepLength) = kFirstStep;
    t.go_on_at(code::kStop);
}

void spin(Task t) {
    scene_screen::turn_plane(t.u16(kSpeed), t.u16(kAngle));
    const uint16_t speed = t.u16(kSpeed);
    const uint16_t slower = uint16_t(speed - (speed >> slowing_shift(speed)));
    t.u16(kSpeed) = slower;
    if (slower < kSpinStop) return start_prizes(t);
    uint16_t angle = uint16_t((slower >> 5) + t.u16(kAngle));
    if (angle >= kAngleWrap) angle -= kAngleWrap;
    t.u16(kAngle) = angle;
}

void stop(Task t) {
    scene_screen::turn_plane(kWheelScale, 0);
    wram::u16(scene::kPaletteBuffer) = wram::rom16(kStoppedColour);
    t.u16(kRollWait) = kStopWait;
    t.u16(kLit) = kFirstLit;
    t.start(code::kArrow);
    t.start(code::kButtons);
    t.go_on_at(code::kWait);
}

// ---- the roll ----

// A press or the wait starts the roll; the champion's lucky flag makes it shorter.
void wait(Task t) {
    if (!scene::confirmed_on_any_pad() && !t.waited(kRollWait)) return;
    t.u16(kLastSteps) = 0;
    t.u16(kRollWait) = uint16_t((scene_random::next() & 0x1F) + kRollBase);
    if (wram::u16(kLuckyFlags + 2 * (wram::u16(kWinner) & 3)))
        t.u16(kRollWait) = uint16_t(t.u16(kRollWait) - kRollBase + kLuckyRoll);
    t.go_on_at(code::kRoll);
}

// The light moves on one prize; with the steps left running out the roll is over.
void light_moves_on(Task t) {
    t.u16(kStepWait) = t.u16(kStepLength);
    uint16_t lit = uint16_t(t.u16(kLit) + 1);
    if (lit >= kPrizes) {
        if (t.u16(kStepLength) >= kSlowStep) t.u16(kStepLength) += kSlowerBy;
        lit = 0;
    }
    t.u16(kLit) = lit;
    if (t.u16(kLastSteps) && t.waited(kLastSteps)) {
        sound::play(sound::Effect::CueCountdownEnd);
        return t.go_on_at(code::kRolled);
    }
    sound::play(sound::Effect::CueCountdown);
}

void roll(Task t) {
    if (t.waited(kStepWait)) light_moves_on(t);
    if (t.u16(kStepLength) >= kSlowStep) return;
    if (!t.waited(kRollWait) && !scene::confirmed_on_any_pad()) return;
    // the roll ends: a few last steps, slow ones
    t.u16(kStepWait) = kSlowStep;
    t.u16(kStepLength) = kSlowStep;
    t.u16(kLastSteps) = uint16_t((scene_random::next() & 1) + kLastStepsBase);
}

void rolled(Task t) {
    t.u16(kBlinkFrame) = 0;
    t.u16(kPrize) = t.u16(kLit);
    t.go_on_at(code::kBlink);
}

// The prize lights at frames 8, $18, $30, $50 ... $D0 and goes dark at $10, $20, $40 ... $E0 (the sixteen switches).
constexpr uint16_t kSwitches[] = {0x08, 0x10, 0x18, 0x20, 0x30, 0x40, 0x50, 0x60,
                                  0x70, 0x80, 0x90, 0xA0, 0xB0, 0xC0, 0xD0, 0xE0};

void blink(Task t) {
    if (t.u16(kBlinkFrame) >= kBlinkSkipFrom && scene::confirmed_on_any_pad()) t.u16(kBlinkFrame) = kBlinkSkipTo;
    const uint16_t frame = ++t.u16(kBlinkFrame);
    for (unsigned k = 0; k < sizeof kSwitches / sizeof *kSwitches; k++) {
        if (frame != kSwitches[k]) continue;
        t.u16(kLit) = k % 2 == 0 ? t.u16(kPrize) : kNoPrize;
        return;
    }
    if (frame != kBlinkEnd) return;
    t.u16(kFadeFrames) = kFadeOutFrames;
    sound::send_volume();
    t.start(scene::kFadeOut);
    t.go_on_at(code::kLeave);
}

void leave(Task t) {
    if (!t.waited(kFadeFrames)) return;
    for (const uint32_t at : kPrizeKept) wram::u16(at) = t.u16(kPrize);
    for (const uint32_t at : kChampionKept) wram::u16(at) = wram::u16(kWinner) & 3;
    scene_task::TaskList::clear();
    scene_graphics::Loader::write_registers();
    t.go_on_at(scene::to::kBattleMenu);
}

// ---- the arrow, the buttons and the prizes ----

constexpr uint8_t kLook = 0x30;
constexpr uint32_t kArrowScript = 0xC77F29, kButtonsScript = 0xC77F20;

void sprite(Task t, uint16_t x, uint16_t y, uint32_t script, uint16_t next_code) {
    t.place(x, y);
    t.u8(Task::Flags) = kLook;
    t.show(script);
    t.go_on_at(next_code);
}

void arrow(Task t) { sprite(t, 0x88, 0x30, kArrowScript, code::kArrowRun); }
void buttons_open(Task t) { sprite(t, 0x80, 0xC8, kButtonsScript, code::kButtonsRun); }

// The buttons are shown until the roll has begun to end (the screen's task knows).
void buttons(Task t) {
    if (Task(0).u16(kStepLength) >= kSlowStep) return t.end();
    t.draw();
}

// A prize (its number in +$30): its picture and its place round the wheel; lit while it is the roll's.
constexpr uint32_t kPrizeScripts = 0xCC60DB, kPrizePlaces = 0xCC60BB;
constexpr uint8_t kDarkLook = 0x02, kLitLook = 0x00;
constexpr uint16_t kNumberMask = 7;

void prize_open(Task t) {
    const uint16_t number = t.u16(kLit) & kNumberMask;
    t.show(wram::rom24(kPrizeScripts + 3u * number));
    t.place(wram::rom16(kPrizePlaces + 4u * number), wram::rom16(kPrizePlaces + 4u * number + 2));
    t.go_on_at(code::kPrizeLit);
}

void prize_lit(Task t) {
    t.u8(Task::Flags) = Task(0).u16(kLit) == t.u16(kLit) ? kLitLook : kDarkLook;
    t.draw();
}

}  // namespace

extern "C" {
void Scenes_LotteryOpen(void) { scene::run(open); }
void Scenes_LotterySpin(void) { scene::run(spin); }
void Scenes_LotteryStop(void) { scene::run(stop); }
void Scenes_LotteryWait(void) { scene::run(wait); }
void Scenes_LotteryRoll(void) { scene::run(roll); }
void Scenes_LotteryRolled(void) { scene::run(rolled); }
void Scenes_LotteryBlink(void) { scene::run(blink); }
void Scenes_LotteryLeave(void) { scene::run(leave); }
void Scenes_LotteryArrow(void) { scene::run(arrow); }
void Scenes_LotteryButtonsOpen(void) { scene::run(buttons_open); }
void Scenes_LotteryButtons(void) { scene::run(buttons); }
void Scenes_PrizeOpen(void) { scene::run(prize_open); }
void Scenes_PrizeLit(void) { scene::run(prize_lit); }
}
