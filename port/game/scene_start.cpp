// Between the play and its scenes: see scene_start.hpp.
#include "scene_start.hpp"

#include "battle_settings.hpp"
#include "frame_wait.hpp"
#include "next_stage.hpp"
#include "palette_fades.hpp"
#include "scene_graphics.hpp"
#include "scene_loop.hpp"
#include "scene_screen.hpp"
#include "scene_tasks.hpp"
#include "tiles.hpp"
#include "wram.hpp"

namespace scene_start {
namespace {

namespace addr = wram::addr;
namespace settings = battle_settings;

enum class At : uint32_t {
    Title = 0xCC0157,
    TitleScreenOff = 0xCC017F,
    AfterStage = 0xCC273E,
    AfterStageScreenOff = 0xCC277F,
};
constexpr uint32_t kTitleWait = 0xCC0177, kAfterStageWait = 0xCC2777;

constexpr uint32_t kPlay = 0xC0FA82, kNextStage = 0xCC26E9, kStageAgain = 0xCC270F;   // (game_flow.cpp, this file)

// The code of a screen's own task.
constexpr uint32_t kScreenTask = 0x7F0000;
constexpr uint32_t kIntro = 0xCC03F4, kDraw = 0xCC4677, kResults = 0xCC49EB, kResultsOfTeams = 0xCC4904, kContinue = 0xCC41D5;

constexpr uint32_t kSecondBossCode = 0x001001;        // (cleared with the first word)
constexpr uint32_t kDemoRuns = 0x001CB3, kModePlayed = 0x001CAD;
constexpr uint32_t kRandomWalk = 0x7F4008, kRandomMix = 0x7F400A, kFrameCount = 0x7F4006;   // (scene_random.cpp)
constexpr uint32_t kContinues = 0x7E5DCC;
constexpr uint32_t kPlayerFlags = addr::Player1 + 2;
constexpr uint16_t kStageLeft = 0x4000;               // the player went through the exit

// Parts of CurrentStage.
constexpr uint16_t kWorld = 0x00F0, kLevel = 0x000F, kBossLevel = 7, kLevelBeforeBoss = 6, kLastStage = 0x60;

namespace rom {
constexpr uint32_t kMapAfterWorld = 0xCC28A9;         // 3 bytes a world: its story map, the ending after the last
constexpr uint32_t kDemoArenas = 0xCC02A8;            // words
constexpr uint32_t kArenas = 0xCC03E4;                // a byte an entry of the menu
constexpr uint16_t kDemos = 3;
}  // namespace rom

void set_word(uint32_t menu, uint32_t battle, uint16_t v) {
    wram::u16(menu) = v;
    wram::u16(battle) = v;
}

void first_characters(uint32_t words) {
    for (unsigned n = 0; n < settings::kPlayers; n++) settings::of_player(words, n) = uint16_t(n);
}

void go_on_with(uint32_t screen) {
    wram::u16(kScreenTask) = uint16_t(screen);
    wram::u8(kScreenTask + 2) = uint8_t(screen >> 16);
    scene_loop::wait_for_frame();
}

void clear_boss() {
    wram::u16(addr::BossObj) = 0;
    wram::u16(kSecondBossCode) = 0;
}

void clear_scenes() {
    scene_screen::turn_off();
    scene_graphics::Loader::write_registers();
    scene_screen::clear_sprites();
    scene_task::TaskList::clear();
    palette_fades::reset();
}

// ---- the title ----

void open_title() {
    wram::u16(addr::GameModeFlags) = game_mode::Demo;
    wram::u16(addr::LogicDone) = 0;
    clear_boss();
    core::begin_frame_wait(kTitleWait);
}

void show_title() {
    core::end_frame_wait();
    clear_scenes();
    first_characters(settings::menu::kPicks);
    first_characters(settings::menu::kCharacters);
    first_characters(settings::kCharacters);
    const uint16_t frame = wram::u16(kFrameCount), start = (frame & 0x3F) >> 1;
    wram::u16(kRandomWalk) = start;
    wram::u16(kRandomMix) = uint16_t(start + frame);
    go_on_with(kIntro);
}

// ---- after a stage or a battle ----

void leave_play() {
    if (wram::u16(kDemoRuns)) return open_title();
    wram::u16(kModePlayed) = uint16_t(wram::u16(addr::GameModeFlags));
    wram::u16(addr::GameModeFlags) = game_mode::Demo;
    wram::u16(settings::kPrize) = uint16_t(wram::u16(settings::menu::kPrize));
    wram::u16(settings::kChampion) = uint16_t(wram::u16(settings::menu::kChampion));
    wram::u16(addr::LogicDone) = 0;
    core::begin_frame_wait(kAfterStageWait);
}

void show_story() {
    const uint32_t entry = rom::kMapAfterWorld + 3u * ((wram::u16(addr::CurrentStage) & 0x70) >> 4);
    go_on_with(wram::rom24(entry));
}

// The stage is won: the next one, or the story when that is in another world.
void go_on_after_win() {
    const uint16_t world = wram::u16(addr::CurrentStage) & kWorld;
    wram::u16(addr::BossStageClear) = 0;
    stage::NextStage::advance();
    if ((wram::u16(addr::CurrentStage) & kWorld) == world) return JumpLong(kNextStage);
    show_story();
}

void after_stage() {
    wram::u16(addr::BossTouchP1) = 0;
    auto stage = wram::u16(addr::CurrentStage);
    if (stage == kLastStage) return show_story();
    if (wram::u16(addr::BossStageClear)) return go_on_after_win();
    const bool left = wram::u16(kPlayerFlags) & kStageLeft;
    if (!left && (stage & kLevel) == kBossLevel) stage = uint16_t((stage & kWorld) | kLevelBeforeBoss);
    if (left) return go_on_after_win();
    if (--wram::u16(addr::Lives)) return JumpLong(kNextStage);
    wram::u16(kContinues) = 0;
    go_on_with(kContinue);
}

void after_play() {
    core::end_frame_wait();
    clear_boss();
    clear_scenes();
    const uint16_t mode = wram::u16(kModePlayed);
    if (mode & game_mode::Demo) return JumpLong(kStageAgain);
    if (!(mode & game_mode::Battle)) return after_stage();
    if (wram::u16(settings::kWinner) == settings::kNone) return go_on_with(kDraw);
    go_on_with(mode & game_mode::TeamBattle ? kResultsOfTeams : kResults);
}

// ---- into the play ----

void start_play(uint16_t mode) {
    wram::u16(addr::GameModeFlags) = mode;
    JumpLong(kPlay);
}

void start_demo() {
    wram::u16(kDemoRuns) = 0xFFFF;
    for (unsigned n = 0; n < settings::kPlayers; n++) settings::of_player(settings::kPlayedBy, n) = settings::Computer;
    first_characters(settings::kCharacters);
    wram::u16(settings::kBattlesToWin) = 3;
    wram::u16(settings::kLevelOfComputers) = 3;
    wram::u16(settings::kTimeLimit) = 0;
    wram::u16(settings::kGoldenBomber) = 0;
    wram::u16(settings::kPrize) = settings::kNone;
    wram::u16(settings::kChampion) = settings::kNone;
    constexpr uint32_t kDemo = 0x001CD3;
    const uint16_t next = uint16_t(wram::u16(kDemo) + 1);
    const uint16_t demo = next < rom::kDemos ? next : 0;
    wram::u16(kDemo) = demo;
    wram::u16(addr::CurrentStage) = wram::rom16(rom::kDemoArenas + 2u * (demo & 3));
    start_play(game_mode::Battle | game_mode::Demo);
}

void start_new_game() {
    wram::u16(kDemoRuns) = 0;
    start_play(0);
}

void start_battle() {
    namespace menu = settings::menu;
    for (unsigned n = 0; n < settings::kPlayers; n++) {
        const uint16_t pick = settings::of_player(menu::kPicks, n);
        settings::of_player(menu::kCharacters, n) = pick;
        settings::of_player(settings::kCharacters, n) = pick;
    }
    wram::u16(kDemoRuns) = 0;
    const bool teams = wram::u16(menu::kMatch) != menu::Single;
    if (teams) {
        first_characters(menu::kCharacters);
        first_characters(settings::kCharacters);
        set_word(menu::kChampion, settings::kChampion, settings::kNone);
        set_word(menu::kPrize, settings::kPrize, settings::kNone);
    }
    for (unsigned n = 0; n < settings::kPlayers; n++)
        settings::of_player(settings::kPlayedBy, n) = uint16_t(settings::of_player(menu::kPlayedBy, n));
    wram::u16(settings::kBattlesToWin) = uint16_t(wram::u16(menu::kBattlesToWin) + 1);
    wram::u16(settings::kLevelOfComputers) = uint16_t(wram::u16(menu::kLevelOfComputers));
    wram::u16(settings::kTimeLimit) = uint16_t(wram::u16(menu::kTimeLimit));
    const uint16_t golden = wram::u16(menu::kGoldenBomber);
    wram::u16(settings::kGoldenBomber) = golden;
    if (golden) {
        wram::u16(settings::kPrize) = uint16_t(wram::u16(menu::kPrize));
        wram::u16(settings::kChampion) = uint16_t(wram::u16(menu::kChampion));
    } else {
        set_word(menu::kPrize, settings::kPrize, settings::kNone);
        set_word(menu::kChampion, settings::kChampion, settings::kNone);
    }
    wram::u16(addr::CurrentStage) = wram::rom8(rom::kArenas + (wram::u16(menu::kArena) & 0x0F)) & 0x0F;
    start_play(teams ? game_mode::Battle | game_mode::TeamBattle : uint16_t(game_mode::Battle));
}

// ---- into the stage ----

// CC:26E9, 26FC, 270F  The scenes run in the game mode of the scenes; the mode that was played is put back and
// the stage code goes on: with the next stage, or with the same stage or battle again (the registers of the
// picture chip are set up again for the last).
constexpr uint32_t kStageNextCode = 0xC0FD7C, kStageAgainCode = 0xC0FBD1;
constexpr uint32_t kRegistersSetUp = 0x7E5C40;

void return_to_play(uint32_t code, bool set_up_registers) {
    wram::u16(kRegistersSetUp) = set_up_registers ? 1 : 0;
    wram::u16(addr::GameModeFlags) = uint16_t(wram::u16(kModePlayed));
    JumpLong(code);
}

}  // namespace
}  // namespace scene_start

extern "C" {

void SceneStart_Step(void) {
    using namespace scene_start;
    SetM8(0);
    SetX8(0);
    switch (At(g_entry_pc)) {
    case At::Title: return open_title();
    case At::TitleScreenOff: return show_title();
    case At::AfterStage: return leave_play();
    case At::AfterStageScreenOff: return after_play();
    }
}

void SceneStart_Demo(void) { SetM8(0); SetX8(0); scene_start::start_demo(); }
void SceneStart_NewGame(void) { SetM8(0); SetX8(0); scene_start::start_new_game(); }
void SceneStart_Battle(void) { SetM8(0); SetX8(0); scene_start::start_battle(); }

void Scenes_StageStart(void) { SetM8(0); SetX8(0); scene_start::return_to_play(scene_start::kStageNextCode, false); }
void Scenes_StageRestart(void) { SetM8(0); SetX8(0); scene_start::return_to_play(scene_start::kStageAgainCode, false); }
void Scenes_StageRestartSetup(void) { SetM8(0); SetX8(0); scene_start::return_to_play(scene_start::kStageAgainCode, true); }

}
