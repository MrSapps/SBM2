// The ending's shower of sprites (CC:3E7A-400B). For 48 frames a new sprite starts every frame in the middle of the
// screen and flies out by speeds picked at random; once it has left the screen it starts again.
//   CC:3E7A open  CC:3E94 run  CC:3F17 launch  CC:3FAA fly
#include "scene_steps.hpp"
#include "ending_codes.hpp"
#include "menu.hpp"
#include "scene.hpp"
#include "scene_random.hpp"

namespace {

using scene::Task;

namespace code {
constexpr uint16_t kRun = 0x3E94, kLaunch = 0x3F17, kFly = 0x3FAA;
}  // namespace code

constexpr uint16_t kFrames = 0x30;

// A sprite of the shower: 16 entries of a script and a table of speeds (a pair of words each).
constexpr uint32_t kCast = 0xCC3EB7;
constexpr unsigned kEntries = 16, kEntryBytes = 6;
constexpr uint16_t kStartX = 0x80, kStartY = 0x70;
constexpr uint16_t kSpeedPick = 0x3C, kSpreadMask = 0x7F, kSpreadCentre = 0x40;
constexpr uint16_t kFlightWait = 0x30, kWaitFrames = 0x20;       // (frames it is still hidden)
constexpr uint16_t kSpeedX = 0x22, kSpeedY = 0x24;
// A coordinate is on screen while it is between -$10 and $110 (as the original adds $1000 and compares).
constexpr uint16_t kBias = 0x1000, kOffLow = 0x0FF0, kOffHigh = 0x1110;

// Every frame a new sprite; after 48 frames the task is over.
void run(Task t) {
    t.start(code::kLaunch);
    if (t.waited()) t.end();
}

void open(Task t) {
    t.u16(Task::Wait) = kFrames;
    t.go_on_at(code::kRun);
    run(t);
}

// The sprite starts in the middle: a script and a table of speeds picked from the cast, a speed picked from the
// table, a little spread added to the y speed.
void launch(Task t) {
    t.place(kStartX, kStartY);
    const uint32_t entry = kCast + kEntryBytes * (scene_random::next() & (kEntries - 1));
    t.show(wram::rom24(entry));
    const uint32_t speeds = wram::rom24(entry + 3);
    const uint16_t pick = scene_random::next() & kSpeedPick;
    t.u16(kSpeedX) = wram::rom16(speeds + pick);
    t.u16(kSpeedY) = wram::rom16(speeds + pick + 2);
    const uint16_t spread = uint16_t((scene_random::next() & kSpreadMask) - kSpreadCentre);
    t.u16(kSpeedY) = uint16_t(spread + t.u16(kSpeedY));
    t.u16(kFlightWait) = kWaitFrames;
    t.go_on_at(code::kFly);
}

bool on_screen(uint16_t at) {
    const uint16_t shifted = uint16_t(at + kBias);
    return shifted >= kOffLow && shifted < kOffHigh;
}

void fly(Task t) {
    const menu::TaskPosition position(t.record());
    position.move_x(t.u16(kSpeedX));
    position.move_y(t.u16(kSpeedY));
    if (t.u16(kFlightWait)) t.u16(kFlightWait) -= 1;
    else t.draw();
    if (!on_screen(t.u16(Task::X)) || !on_screen(t.u16(Task::Y))) launch(t);
}

}  // namespace

namespace {
constexpr scene::Step kSteps[] = {
    {0x3E7A, open},
    {code::kRun, run},
    {code::kLaunch, launch},
    {code::kFly, fly},
};
}  // namespace
const scene::Steps scene::steps::kEndingCast(kSteps);
