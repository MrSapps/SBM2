// The champion screen's bombers and confetti. The champion (a team battle: its team) cheers, the others
// sulk facing it; confetti in the champion's colour falls and sways.
#include "champion_screen.hpp"

#include "menu.hpp"
#include "scene.hpp"
#include "scene_motion.hpp"
#include "scene_random.hpp"
#include "sound.hpp"
#include "tiles.hpp"
#include "state.hpp"
#include "data.hpp"

namespace {

using scene::Task;

void confetti_falls(Task t);

constexpr uint16_t kBomberY = 0xC0, kCheerRaise = 8, kMiddle = 0x80;
constexpr data::Ref kCheerScript = data::Name::ChampionCrowdCheerScript, kCheerLeftScript = data::Name::ChampionCrowdCheerLeftScript, kSulkAfterScript = data::Name::ChampionCrowdSulkAfterScript,
                   kSulkBeforeScript = data::Name::ChampionCrowdSulkBeforeScript;
constexpr uint8_t kLook = 0x30;

bool team_battle() { return g_state->menu.mode_played & game_mode::TeamBattle; }
uint16_t winner() { return g_state->battle.winner; }

// ---- the bombers ----

// `after`, `before`: how far it steps aside when it stands after the champion or before it.
struct Bomber { uint16_t x, after, before; uint8_t look; bool opponents; };
constexpr Bomber kBombers[] = {
    {0x4C, 0x0000, 0xFFD0, 0x30, true},  {0x64, 0x003C, 0xFFD8, 0x34, false},
    {0x9C, 0x0028, 0xFFC4, 0x38, false}, {0xB4, 0x0030, 0x0000, 0x3C, true},
};

// The champion (`won`: its team) cheers, 8 pixels higher, and the others sulk facing it. In a battle of teams the
// bomber on the left half cheers facing the middle.
void pose(Task t, const Bomber &b, bool won, bool stands_after, bool faces_left) {
    if (won) {
        t->y -= kCheerRaise;
        t.show(faces_left ? kCheerLeftScript : kCheerScript);
    } else {
        t->x += stands_after ? b.after : b.before;
        t.show(stands_after ? kSulkAfterScript : kSulkBeforeScript);
    }
    t.go_on(scene::show);
}

// ---- the confetti ----

constexpr data::Ref kScripts = data::Name::ChampionCrowdScripts;
constexpr uint16_t kFallSpeed = 0x0380, kBottom = 0xE0;

uint16_t random_below(uint16_t mask) { return scene_random::next() & mask; }
uint16_t random_pull() { return uint16_t(random_below(0x1F) - 0x10); }

void confetti_falls(Task t) {
    scene::Flight &flight = t.own<scene::Flight>();
    scene::accelerate(flight);
    t.move_x(flight.speed);
    t.move_y(kFallSpeed);
    t.draw();
    t->x &= 0xFF;
    const uint16_t y = t->y;
    if ((y & 0x8000) || y < kBottom) return;
    // below the screen: again from the top somewhere
    t->x = random_below(0xFF);
    t->y = uint16_t(random_below(0x1F) - 0x20);
    flight = {0, random_pull()};
}

}  // namespace

// The crowd's sound every 128 frames; the fanfare when the random wait runs out, and at frame 0x70 of every 256.
void champion::cheer(Task t) {
    constexpr uint16_t kCrowdEvery = 0x7F, kFanfareAt = 0x70;
    const uint16_t frame = scene::frame_count();
    if (!(frame & kCrowdEvery)) sound::play(sound::Effect::CuePasswordIdle);
    if ((frame & 0xFF) != kFanfareAt) {
        t->wait = (t->wait - 1) & 0xFF;
        if (t->wait) return;
        t->wait = scene_random::next();
    }
    sound::play(sound::Effect::PasswordChecked);
}

// In a team battle a bomber takes its team's look: the champion's team's, or the opponents'.
template <unsigned n> void champion::bomber(Task t) {
    const Bomber &b = kBombers[n];
    t.place(b.x, kBomberY);
    if (team_battle()) {
        const unsigned team = (winner() + (b.opponents ? 1 : 0)) & 1;
        t->look = uint8_t(team << 2 | kLook);
        pose(t, b, team == (winner() & 1), b.x >= kMiddle, b.x < kMiddle);
    } else {
        const unsigned won = winner() & 3;
        t->look = b.look;
        pose(t, b, n == won, n > won, false);
    }
}
template void champion::bomber<0>(Task);
template void champion::bomber<1>(Task);
template void champion::bomber<2>(Task);
template void champion::bomber<3>(Task);

void champion::confetti(Task t) {
    const uint16_t pick = random_below(0xE);
    t.show(data::place(kScripts + uint16_t((pick >> 1) + pick)));
    t->x = random_below(0xFF);
    t->y = random_below(0xFF);
    t->look = uint8_t(((winner() & 3) << 2) | kLook);
    const uint16_t pull = random_pull();
    t.own<scene::Flight>() = {0, pull};
    t->picture = uint8_t(random_below(3));
    t->picture_frames = uint8_t(random_below(3));
    t.go_on(confetti_falls);
}
