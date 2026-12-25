// The draw screen (CC:4677-48DE). When a battle ends with no winner four bombers stand, turn and fly off, and then the
// same battle is played again.
#include "character_colours.hpp"
#include "menu.hpp"
#include "scene.hpp"
#include "scene_codes.hpp"
#include "scene_screen.hpp"
#include "sound.hpp"
#include "tiles.hpp"

namespace {

using scene::Task;

namespace code {
constexpr uint16_t kWait = 0x474E, kLeave = 0x47AE, kBomberTurn = 0x487E, kBomberFly = 0x48BD;
}  // namespace code

constexpr uint32_t kSongs = 0xC3A267;
constexpr uint8_t kTune = 2;
constexpr scene::Graphics kGraphics = {0xCC6F2C, 0xCC6EFC, 0xCC48F4};
constexpr uint16_t kBombers[] = {0x47CE, 0x47F1, 0x4812, 0x4833};
constexpr uint32_t kModePlayed = 0x001CAD;
constexpr uint16_t kFrames = 0x0140, kSkippableFrom = 0x0110, kFadeFrames = 0x20;

// A bomber stands, then flies off to the side its speed points to for 128 frames.
struct Bomber { uint16_t x, speed; uint8_t look; };
constexpr Bomber kBomber[] = {{0x50, 0xFEC0, 0x30}, {0x70, 0xFEC0, 0x34}, {0x90, 0x0140, 0x38}, {0xB0, 0x0140, 0x3C}};
constexpr uint16_t kBomberY = 0xA0, kFlyFrames = 0x80;
constexpr uint16_t kSpeed = 0x30, kFlyLeft = 0x32;
constexpr uint32_t kStandScript = 0xC6F2EB, kFlyRightScript = 0xC6F2CA, kFlyLeftScript = 0xC6F2F0;

void open(Task t) {
    scene::play_music(kSongs, kTune);
    scene_screen::turn_off();
    scene::load_graphics(kGraphics);
    t.start(scene::kFadeIn);
    t.u16(Task::Wait) = kFrames;
    for (const uint16_t c : kBombers) t.start(c);
    character_colours::set_large_sprites(character_colours::Of::Characters);
    if (wram::u16(kModePlayed) & game_mode::TeamBattle) character_colours::set_large_sprites(character_colours::Of::Teams);
    t.go_on_at(code::kWait);
}

// 320 frames; Start or A cuts them short once 48 have run.
void wait(Task t) {
    if (scene::fading()) return;
    if (t.u16(Task::Wait) < kSkippableFrom && scene::confirmed()) t.u16(Task::Wait) = 1;
    if (!t.waited()) return;
    t.u16(Task::Wait) = kFadeFrames;
    sound::send_volume();
    t.start(scene::kFadeOut);
    t.go_on_at(code::kLeave);
}

void leave(Task t) {
    if (t.waited()) t.hand_over(scene::to::kStageRestart);
}

template <unsigned n> void stand(Task t) {
    const Bomber &b = kBomber[n - 1];
    t.place(b.x, kBomberY);
    t.u16(kSpeed) = b.speed;
    t.u8(Task::Flags) = b.look;
    t.u16(kFlyLeft) = kFlyFrames;
    t.show(kStandScript);
    t.go_on_at(code::kBomberTurn);
}

void turn(Task t) {
    if (!t.draw()) return;
    t.show(t.u16(kSpeed) & 0x8000 ? kFlyLeftScript : kFlyRightScript);
    t.go_on_at(code::kBomberFly);
}

void fly(Task t) {
    menu::TaskPosition(t.record()).move_x(t.u16(kSpeed));
    t.draw();
    if (t.waited(kFlyLeft)) t.end();
}

}  // namespace

extern "C" {
void Scenes_TieOpen(void) { scene::run(open); }
void Scenes_TieWait(void) { scene::run(wait); }
void Scenes_TieLeave(void) { scene::run(leave); }
void Scenes_TieBomber1(void) { scene::run(stand<1>); }
void Scenes_TieBomber2(void) { scene::run(stand<2>); }
void Scenes_TieBomber3(void) { scene::run(stand<3>); }
void Scenes_TieBomber4(void) { scene::run(stand<4>); }
void Scenes_TieBomberTurn(void) { scene::run(turn); }
void Scenes_TieBomberFly(void) { scene::run(fly); }
}
