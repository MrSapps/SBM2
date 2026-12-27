// The draw screen. When a battle ends with no winner four bombers stand, turn and fly off, and then the
// same battle is played again.
#include "character_colours.hpp"
#include "menu.hpp"
#include "scene.hpp"
#include "screens.hpp"
#include "scene_screen.hpp"
#include "sound.hpp"
#include "tiles.hpp"
#include "data.hpp"

namespace {

using scene::Task;

// The steps that others go on to.
void wait(Task t), leave(Task t), turn(Task t), fly(Task t);

constexpr sound::Music kSongs = sound::Music::Menus;
constexpr int kTune = 1;
constexpr scene::Graphics kGraphics = {data::Name::SceneBanksTie, data::Name::ScenePalettesTie, data::Name::SceneBlocksTie};
template <unsigned n> void stand(Task t);
constexpr Task::State kBombers[] = {stand<1>, stand<2>, stand<3>, stand<4>};
constexpr uint16_t kFrames = 0x0140, kSkippableFrom = 0x0110, kFadeFrames = 0x20;

// A bomber stands, then flies off to the side its speed points to for 128 frames.
struct Bomber { uint16_t x, speed; uint8_t look; };
constexpr Bomber kBomber[] = {{0x50, 0xFEC0, 0x30}, {0x70, 0xFEC0, 0x34}, {0x90, 0x0140, 0x38}, {0xB0, 0x0140, 0x3C}};
constexpr uint16_t kBomberY = 0xA0, kFlyFrames = 0x80;
struct Flight { uint16_t speed; };
constexpr data::Ref kStandScript = data::Name::TieStandScript, kFlyRightScript = data::Name::TieFlyRightScript, kFlyLeftScript = data::Name::TieFlyLeftScript;

void open(Task t) {
    scene::play_music(kSongs, kTune);
    scene_screen::turn_off();
    scene::load_graphics(kGraphics);
    t.start(scene::fade_in);
    t->wait = kFrames;
    for (const Task::State c : kBombers) t.start(c);
    character_colours::set_large_sprites(character_colours::Of::Characters);
    if (g_state->menu.mode_played & game_mode::TeamBattle) character_colours::set_large_sprites(character_colours::Of::Teams);
    t.go_on(wait);
}

// 320 frames; Start or A cuts them short once 48 have run.
void wait(Task t) {
    if (scene::fading()) return;
    if (t->wait < kSkippableFrom && scene::confirmed()) t->wait = 1;
    if (!t.waited()) return;
    t->wait = kFadeFrames;
    sound::fade_out_music();
    t.start(scene::fade_out);
    t.go_on(leave);
}

void leave(Task t) {
    if (t.waited()) t->next = scene::Next::StageAgain;
}

template <unsigned n> void stand(Task t) {
    const Bomber &b = kBomber[n - 1];
    t.place(b.x, kBomberY);
    t.own<Flight>().speed = b.speed;
    t->look = b.look;
    t->wait = kFlyFrames;
    t.show(kStandScript);
    t.go_on(turn);
}

void turn(Task t) {
    if (!t.draw()) return;
    t.show(t.own<Flight>().speed & 0x8000 ? kFlyLeftScript : kFlyRightScript);
    t.go_on(fly);
}

void fly(Task t) {
    t.move_x(t.own<Flight>().speed);
    t.draw();
    if (t.waited()) t.end();
}

}  // namespace

void screens::tie(Task t) { open(t); }
