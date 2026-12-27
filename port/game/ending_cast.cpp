// The ending's shower of sprites. For 48 frames a new sprite starts every frame in the middle of the screen and flies
// out by speeds picked at random; once it has left the screen it starts again.
#include "ending.hpp"
#include "menu.hpp"
#include "scene.hpp"
#include "scene_random.hpp"
#include "wram.hpp"
#include "data.hpp"

namespace {

using scene::Task;

// The steps that others go on to.
void launch(Task t), run(Task t), fly(Task t);

constexpr uint16_t kFrames = 0x30;

// A sprite of the shower: 16 entries of a script and a table of speeds (a pair of words each).
constexpr data::Ref kCast = data::Name::EndingCast;
constexpr unsigned kEntries = 16, kEntryBytes = 6;
constexpr uint16_t kStartX = 0x80, kStartY = 0x70;
constexpr uint16_t kSpeedPick = 0x3C, kSpreadMask = 0x7F, kSpreadCentre = 0x40;
constexpr uint16_t kWaitFrames = 0x20;       // (frames it is still hidden)
struct Flight { uint16_t speed_x, speed_y; };
Flight &own(Task t) { return t.own<Flight>(); }
// A coordinate is on screen while it is between -$10 and $110 (as the original adds $1000 and compares).
constexpr uint16_t kBias = 0x1000, kOffLow = 0x0FF0, kOffHigh = 0x1110;

// Every frame a new sprite; after 48 frames the task is over.
void run(Task t) {
    t.start(launch);
    if (t.waited()) t.end();
}

// The sprite starts in the middle: a script and a table of speeds picked from the cast, a speed picked from the
// table, a little spread added to the y speed.
void launch(Task t) {
    t.place(kStartX, kStartY);
    const uint32_t entry = kCast + kEntryBytes * (scene_random::next() & (kEntries - 1));
    t.show(wram::rom24(entry));
    const uint32_t speeds = wram::rom24(entry + 3);
    const uint16_t pick = scene_random::next() & kSpeedPick;
    own(t).speed_x = wram::rom16(speeds + pick);
    own(t).speed_y = wram::rom16(speeds + pick + 2);
    const uint16_t spread = uint16_t((scene_random::next() & kSpreadMask) - kSpreadCentre);
    own(t).speed_y = uint16_t(spread + own(t).speed_y);
    t->wait = kWaitFrames;
    t.go_on(fly);
}

bool on_screen(uint16_t at) {
    const uint16_t shifted = uint16_t(at + kBias);
    return shifted >= kOffLow && shifted < kOffHigh;
}

void fly(Task t) {
    t.move_x(own(t).speed_x);
    t.move_y(own(t).speed_y);
    if (t->wait) t->wait -= 1;
    else t.draw();
    if (!on_screen(t->x) || !on_screen(t->y)) launch(t);
}

}  // namespace

void ending::start_cast(Task t) {
    t->wait = kFrames;
    t.go_on(run);
    run(t);
}
