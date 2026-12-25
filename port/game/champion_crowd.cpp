// The champion screen's bombers and confetti (CC:56AC-5A60). The champion (a team battle: its team) cheers, the others
// sulk facing it; confetti in the champion's colour falls and sways.
#include "champion_screen.hpp"

#include "menu.hpp"
#include "scene.hpp"
#include "scene_motion.hpp"
#include "scene_random.hpp"
#include "sound.hpp"
#include "tiles.hpp"

namespace {

using scene::Task;
using namespace champion;

constexpr uint32_t kModePlayed = 0x001CAD, kWinner = 0x7E5C3E;
constexpr uint16_t kFanfareWait = 0x30;   // the cheering task: frames to the next fanfare (a random number)
constexpr uint16_t kBomberY = 0xC0, kCheerRaise = 8, kMiddle = 0x80;
// the bomber's own: how far it steps aside, when it stands after the champion (its number is higher) or before it
constexpr uint16_t kShiftAfter = 0x30, kShiftBefore = 0x32;
constexpr uint32_t kCheerScript = 0xC6EF2E, kCheerLeftScript = 0xC6F12A, kSulkAfterScript = 0xC6EF9C,
                   kSulkBeforeScript = 0xC6EF7B;
constexpr uint8_t kLook = 0x30, kTeamLook = 0x04;

bool team_battle() { return wram::u16(kModePlayed) & game_mode::TeamBattle; }
uint16_t winner() { return wram::u16(kWinner); }

// The crowd's sound every 128 frames; the fanfare when the random wait runs out, and at frame $70 of every 256.
void cheer(Task t) {
    constexpr uint16_t kCrowdEvery = 0x7F, kFanfareAt = 0x70;
    const uint16_t frame = scene::frame_count();
    if (!(frame & kCrowdEvery)) sound::play(sound::Effect::CuePasswordIdle);
    if ((frame & 0xFF) != kFanfareAt) {
        t.u16(kFanfareWait) = (t.u16(kFanfareWait) - 1) & 0xFF;
        if (t.u16(kFanfareWait)) return;
        t.u16(kFanfareWait) = scene_random::next();
    }
    sound::play(sound::Effect::PasswordChecked);
}

// ---- the bombers ----

// `mine` is the bomber's player (a team battle: team), `won` the champion's; `faces_left` is for the team bomber
// on the left half.
void pose(Task t, unsigned mine, unsigned won, bool after, bool faces_left, uint16_t next_code) {
    uint16_t shift = 0;
    uint32_t script;
    if (mine == won) {
        script = faces_left ? kCheerLeftScript : kCheerScript;
        t.u16(Task::Y) -= kCheerRaise;
    } else if (after) {
        script = kSulkAfterScript;
        shift = t.u16(kShiftAfter);
    } else {
        script = kSulkBeforeScript;
        shift = t.u16(kShiftBefore);
    }
    t.u16(Task::X) += shift;
    t.show(script);
    t.go_on_at(next_code);
}

// The single battle: the champion cheers (8 pixels higher), the others sulk facing it.
void pose_single(Task t, unsigned player) {
    const unsigned won = winner() & 3;
    pose(t, player, won, player > won, false, code::kBomberSingle);
}

// The team battle: the champion's team cheers (facing the middle), the other sulks.
void pose_team(Task t, unsigned team) {
    const unsigned won = winner() & 1;
    pose(t, team, won, t.u16(Task::X) >= kMiddle, t.u16(Task::X) < kMiddle, code::kBomberTeam);
}

struct Bomber { uint16_t x, after, before; uint8_t look; bool opponents; };
constexpr Bomber kBombers[] = {
    {0x4C, 0x0000, 0xFFD0, 0x30, true},  {0x64, 0x003C, 0xFFD8, 0x34, false},
    {0x9C, 0x0028, 0xFFC4, 0x38, false}, {0xB4, 0x0030, 0x0000, 0x3C, true},
};

// In a team battle a bomber takes its team's look: the champion's team's, or the opponents' (CC:56E7, CC:5708).
template <unsigned n> void bomber(Task t) {
    const Bomber &b = kBombers[n];
    t.place(b.x, kBomberY);
    t.u16(kShiftAfter) = b.after;
    t.u16(kShiftBefore) = b.before;
    t.u8(Task::Flags) = b.look;
    if (!team_battle()) return pose_single(t, n);
    const unsigned team = (winner() + (b.opponents ? 1 : 0)) & 1;
    t.u8(Task::Flags) = uint8_t(team << 2 | kLook);
    pose_team(t, team);
}

// ---- the confetti ----

constexpr uint32_t kScripts = 0xCC593F;
constexpr uint16_t kFallSpeed = 0x0380, kBottom = 0xE0;
constexpr uint16_t kSwayField1 = 0x0C, kSwayField2 = 0x0D;

uint16_t random_below(uint16_t mask) { return scene_random::next() & mask; }

void confetti_open(Task t) {
    const uint16_t pick = random_below(0xE);
    t.show(wram::rom24(kScripts + uint16_t((pick >> 1) + pick)));
    t.u16(Task::X) = random_below(0xFF);
    t.u16(Task::Y) = random_below(0xFF);
    t.u8(Task::Flags) = uint8_t(((winner() & 3) << 2) | kLook);
    t.u16(scene::kSpeed) = 0;
    t.u16(scene::kPull) = uint16_t(random_below(0x1F) - 0x10);
    t.u8(kSwayField1) = uint8_t(random_below(3));
    t.u8(kSwayField2) = uint8_t(random_below(3));
    t.go_on_at(code::kConfettiFall);
}

void confetti_fall(Task t) {
    scene::accelerate(t);
    const menu::TaskPosition position(t.record());
    position.move_x(t.u16(scene::kSpeed));
    position.move_y(kFallSpeed);
    t.draw();
    t.u16(Task::X) &= 0xFF;
    const uint16_t y = t.u16(Task::Y);
    if ((y & 0x8000) || y < kBottom) return;
    // below the screen: again from the top somewhere
    t.u16(Task::X) = random_below(0xFF);
    t.u16(Task::Y) = uint16_t(random_below(0x1F) - 0x20);
    t.u16(scene::kSpeed) = 0;
    t.u16(scene::kPull) = uint16_t(random_below(0x1F) - 0x10);
}

}  // namespace

extern "C" {
void Scenes_ChampionCheer(void) { scene::run(cheer); }
void Scenes_ChampionBomber1(void) { scene::run(bomber<0>); }
void Scenes_ChampionBomber2(void) { scene::run(bomber<1>); }
void Scenes_ChampionBomber3(void) { scene::run(bomber<2>); }
void Scenes_ChampionBomber4(void) { scene::run(bomber<3>); }
void Scenes_ConfettiOpen(void) { scene::run(confetti_open); }
void Scenes_ConfettiFall(void) { scene::run(confetti_fall); }
}
