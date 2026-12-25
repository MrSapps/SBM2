// The way of the game outside its scenes: see game_flow.hpp.
#include "game_flow.hpp"

#include <cstring>

#include "battle_arena.hpp"
#include "battle_frame.hpp"
#include "blocks.hpp"
#include "bombs.hpp"
#include "boss_engine.hpp"
#include "core.hpp"
#include "enemies.hpp"
#include "field_items.hpp"
#include "frame_wait.hpp"
#include "hud.hpp"
#include "match.hpp"
#include "object_list.hpp"
#include "pads.hpp"
#include "palette.hpp"
#include "random.hpp"
#include "screen.hpp"
#include "scroll.hpp"
#include "sound.hpp"
#include "special_cells.hpp"
#include "sprites.hpp"
#include "stage_frame.hpp"
#include "stage_objects.hpp"
#include "stage_setup.hpp"
#include "stage_start.hpp"
#include "switch_panels.hpp"
#include "tile_animation.hpp"
#include "tiles.hpp"
#include "wram.hpp"

namespace core {
namespace {

namespace addr = wram::addr;

// Where the flow is entered: from the reset vector and the scenes, after a wait, and at the return of a
// routine that may wait.
enum class At : uint32_t {
    PowerOn = 0x00FA00,
    LeaveScenes = 0xC0FA82,
    AfterBattleScenes = 0xC0FBD1,
    StartStage = 0xC0FD7C,
    IntroShown = 0xC0FC1C,
    StageScreenOff = 0xC0FC3D,
    StageFrame = 0xC0FCA4,
    StageBossesRan = 0xC0FCE1,
    StagePauseRan = 0xC0FD09,
    StageFadedOut = 0xC0FD57,
    StageLeft = 0xC0FD6A,
    BattleScreenOff = 0xC0FACA,
    BattleFrame = 0xC0FB20,
    BattlePauseRan = 0xC0FB85,
    BattleFadedOut = 0xC0FBB3,
    BattleLeft = 0xC0FBC6,
};

// The loops that wait for the next frame.
namespace wait {
constexpr uint32_t kStageScreenOff = 0xC0FC35, kStageFrame = 0xC0FC9C, kStageLeft = 0xC0FD62;
constexpr uint32_t kBattleScreenOff = 0xC0FAC2, kBattleFrame = 0xC0FB18, kBattleLeft = 0xC0FBBE;
}  // namespace wait

// Routines that may wait, and the scenes the flow goes on to.
constexpr uint32_t kStageIntro = 0xC10CE6, kPause = 0xC10971, kBossEngine = 0xCCEAC4, kFadeOut = 0xC00BD6;
constexpr uint32_t kTitleScene = 0xCC0157, kScenesAfterStage = 0xCC273E;
// Not converted yet: the arrival of the battle's players and their marks.
constexpr uint32_t kBattleArrival = 0xC10C3C, kBattleMarks = 0xC10CAF;

// Direct page.
constexpr uint32_t kBattleGoesOn = 0xBE;               // the end of a battle waits for this
constexpr uint32_t kSceneShown = 0xC0;                 // (nmi.cpp)

constexpr uint32_t kStageShown = 0x7E5D42;             // the stage the game wants (stage_reset.cpp)
constexpr uint32_t kDemoStage = 0x7E5C6E;
constexpr uint16_t kDemoStages = 4;
constexpr uint32_t kSetUpAgain = 0x7E5C40;             // the scenes ask for the title's set-up (scenes.cpp)
constexpr uint32_t kPlayerFlags = addr::Player1 + 2;
constexpr uint16_t kPlayerStageLeft = 0x4000;

constexpr uint16_t kLoading = 0xFFFF;                  // NmiOff
constexpr uint16_t kPlayScreenMode = 1;
constexpr uint32_t kLowMemory = 0x2000, kAllMemory = 0x20000;

// Hardware registers.
constexpr uint16_t kPpu = 0x2100, kCpu = 0x4200, kNmiEnable = 0x4200, kDmaStart = 0x420B, kLineTablesOn = 0x420C;
constexpr uint16_t kScreenDisplay = 0x2100;
constexpr uint8_t kScreenOff = 0x80, kScreenOffBright = 0x8F;
constexpr uint32_t kCpuStart = 0xC5FBCD, kPpuStart = 0xC5FB4F;   // (ROM) pairs of register and value

void reg(uint16_t r, uint8_t v) { WriteLong8(uint32_t(g_cpu->db) << 16 | r, v); }

void write_start_values(uint32_t pairs, uint16_t first_register) {
    constexpr uint8_t kEnd = 0xFF;
    for (; wram::rom8(pairs) != kEnd; pairs += 2) reg(first_register + wram::rom8(pairs), wram::rom8(pairs + 1));
}

void screen_off() { reg(kScreenDisplay, kScreenOff); }

void clear_screen() {
    screen_off();
    Vram::clear_all();
    Palette::clear_screen_colours();
    sprites::clear();
}

void read_pads() {
    Pads::update();
    take_interrupts();
}

void begin_logic() {
    wram::u16(addr::LogicDone) = 0;
    take_interrupts();
}

void begin_loading() {
    wram::u16(addr::NmiOff) = kLoading;
    take_interrupts();
}

// What a stage and a battle load alike.
void load_field() {
    take_interrupts();
    Screen::set_mode(kPlayScreenMode);
    stage::load_object_tiles();
    stage::load_background();
    stage::build_field();
    object_list::reset();
    wram::u16(addr::NmiFrames) = 0;
    read_pads();
    object_list::create_stage_objects();
}

// The map is held and the screen goes dark. False while that waits for frames: `returns` is then where the
// flow goes on.
bool fade_out(At returns) {
    wram::u16(addr::GameModeFlags) |= game_mode::MapHeld;
    wram::u16(addr::LogicDone) = 0;
    return CallLongC(kFadeOut, uint32_t(returns));
}

void show_scene_colours() {
    ++wram::u16(addr::LogicDone);
    ++wram::u16(kSceneShown);
    take_interrupts();
}

}  // namespace

// ---- power on and title ----

void GameFlow::power_on() {
    constexpr uint16_t kStackTop = 0x02FF;
    Cpu *c = g_cpu;
    c->e = 0;
    c->p = FI;
    c->sp = kStackTop;
    c->db = 0;
    reg(kNmiEnable, 0);
    reg(kLineTablesOn, 0);
    reg(kDmaStart, 0);
    reg(kScreenDisplay, kScreenOffBright);
    std::memset(g_ram, 0, kAllMemory);
    start_over();
}

void GameFlow::start_over() {
    std::memset(g_ram, 0, kLowMemory);
    sound::upload_boot();
    show_title();
}

void GameFlow::show_title() {
    write_start_values(kCpuStart, kCpu);
    write_start_values(kPpuStart, kPpu);
    begin_loading();
    begin_logic();
    clear_screen();
    SetFlag(FI, 0);
    wram::u16(addr::GameModeFlags) = game_mode::Demo;
    wram::u16(addr::CurrentStage) = 0;
    match::reset();
    show_scene_colours();
    wram::u16(addr::NmiOff) = 0;
    JumpLong(kTitleScene);
}

// ---- between the scenes and the play ----

void GameFlow::leave_scenes() {
    const uint16_t mode = wram::u16(addr::GameModeFlags);
    if (mode & game_mode::Battle) {
        wram::u16(kSceneShown) = 0;
        clear_screen();
        return start_battle();
    }
    wram::u16(addr::GameModeFlags) = 0;
    wram::u16(kStageShown) = mode;
    start_stage();
}

void GameFlow::after_battle_scenes() {
    wram::u16(kSceneShown) = 0;
    if (wram::u16(addr::GameModeFlags) & game_mode::Demo) {
        wram::u16(kDemoStage) = uint16_t((wram::u16(kDemoStage) + 1) % kDemoStages);
        return start_over();
    }
    if (wram::u16(kSetUpAgain)) return show_title();
    start_battle();
}

// ---- a stage ----

void GameFlow::start_stage() {
    wram::u16(kSceneShown) = 0;
    clear_screen();
    wram::u16(addr::NmiOff) = kLoading;
    if (CallLongC(kStageIntro, uint32_t(At::IntroShown))) set_up_stage();
}

void GameFlow::set_up_stage() {
    begin_loading();
    stage::reset_for_stage();
    screen_off();
    begin_frame_wait(wait::kStageScreenOff);
}

void GameFlow::enter_stage() {
    load_field();
    stage::place_player();
    stage::place_exit_gate();
    stage::spawn_level_objects();
    stage::TileAnimation::load_for_stage();
    Palette::load_stage();
    stage::clear_blast_map();
    stage::find_special_cells();
    stage::play_stage_music();
    Screen::open_window();
    wram::u16(addr::NmiOff) = 0;
    wram::u16(addr::BossObj) = 0;
    begin_frame_wait(wait::kStageFrame);
}

void GameFlow::begin_stage_frame() {
    begin_logic();
    Screen::fade_up_step();
    stage::Camera::follow();
    Screen::show_world();
    blocks::regrowth::update();
    read_pads();
    stage_frame::update_player();
    enemy::update_objects();
    sprites::draw_all();
    if (CallLongC(kBossEngine, uint32_t(At::StageBossesRan))) go_on_after_bosses();
}

void GameFlow::go_on_after_bosses() {
    blocks::update_dissolving();
    bombs::update_all();
    blocks::update_animated_cells();
    Palette::animate();
    match::swap_diseases();
    stage::TileAnimation::update();
    stage::SwitchPanels::check();
    hud::Clock::tick();
    hud::Score::update_glyphs();
    if (CallLongC(kPause, uint32_t(At::StagePauseRan))) finish_stage_frame();
}

void GameFlow::finish_stage_frame() {
    stage::Camera::drift();
    Random::next_frame();
    const uint16_t wanted = wram::u16(kStageShown);
    if (wanted != wram::u16(addr::CurrentStage)) {
        wram::u16(addr::CurrentStage) = uint16_t(wanted - 1);   // (the scenes after a stage count on)
        wram::u16(kPlayerFlags) |= kPlayerStageLeft;
        return end_stage();
    }
    match::check_stage_over();
    ++wram::u16(addr::LogicDone);
    if (wram::u16(addr::GameModeFlags) & game_mode::BombsWait) return end_stage();
    begin_frame_wait(wait::kStageFrame);
}

void GameFlow::end_stage() {
    BossEngine::end_invulnerability();
    stage::keep_kit();
    if (fade_out(At::StageFadedOut)) leave_stage();
}

void GameFlow::leave_stage() {
    show_scene_colours();
    begin_frame_wait(wait::kStageLeft);
}

// ---- a battle ----

void GameFlow::start_battle() {
    begin_loading();
    stage::reset_for_battle();
    screen_off();
    begin_frame_wait(wait::kBattleScreenOff);
}

void GameFlow::enter_battle() {
    load_field();
    match::crown_last_winner();
    stage::place_players_for_battle();
    stage::TileAnimation::load_for_battle();
    Palette::load_stage();
    stage::clear_blast_map();
    stage::play_battle_music();
    Screen::open_window();
    wram::u16(addr::NmiOff) = 0;
    begin_frame_wait(wait::kBattleFrame);
}

void GameFlow::begin_battle_frame() {
    begin_logic();
    Screen::fade_up_step();
    Screen::show_world();
    read_pads();
    blocks::regrowth::update();
    CallLong(kBattleArrival);
    blocks::closing_arena::update();
    battle_arena::update_frame();
    battle_frame::update_objects();
    CallLong(kBattleMarks);
    blocks::update_dissolving();
    bombs::update_all();
    blocks::closing_arena::sweep_blast_marks();
    blocks::update_animated_cells();
    Palette::animate();
    match::swap_diseases();
    stage::TileAnimation::update();
    field_items::put_next();
    hud::Clock::tick();
    if (CallLongC(kPause, uint32_t(At::BattlePauseRan))) finish_battle_frame();
}

void GameFlow::finish_battle_frame() {
    Random::next_frame();
    match::check_battle_over();
    ++wram::u16(addr::LogicDone);
    const bool over = wram::u16(addr::GameModeFlags) & game_mode::BombsWait;
    if (over && !wram::u16(kBattleGoesOn)) return end_battle();
    begin_frame_wait(wait::kBattleFrame);
}

void GameFlow::end_battle() {
    if (!fade_out(At::BattleFadedOut)) return;
    show_scene_colours();
    begin_frame_wait(wait::kBattleLeft);
}

}  // namespace core

// The flow's one hook: the step that belongs to the place it is entered at.
extern "C" void GameFlow_Step(void) {
    using namespace core;
    const auto after_wait = [](void (*step)()) { end_frame_wait(); step(); };
    const At at = At(g_entry_pc);
    if (at != At::PowerOn) { SetM8(0); SetX8(0); }
    switch (at) {
    case At::PowerOn: return GameFlow::power_on();
    case At::LeaveScenes: return GameFlow::leave_scenes();
    case At::AfterBattleScenes: return GameFlow::after_battle_scenes();
    case At::StartStage: return GameFlow::start_stage();
    case At::IntroShown: return GameFlow::set_up_stage();
    case At::StageScreenOff: return after_wait(GameFlow::enter_stage);
    case At::StageFrame: return after_wait(GameFlow::begin_stage_frame);
    case At::StageBossesRan: return GameFlow::go_on_after_bosses();
    case At::StagePauseRan: return GameFlow::finish_stage_frame();
    case At::StageFadedOut: return GameFlow::leave_stage();
    case At::StageLeft:
        end_frame_wait();
        wram::u16(kSceneShown) = 1;
        return JumpLong(kScenesAfterStage);
    case At::BattleScreenOff: return after_wait(GameFlow::enter_battle);
    case At::BattleFrame: return after_wait(GameFlow::begin_battle_frame);
    case At::BattlePauseRan: return GameFlow::finish_battle_frame();
    case At::BattleFadedOut:
        show_scene_colours();
        return begin_frame_wait(wait::kBattleLeft);
    case At::BattleLeft:
        end_frame_wait();
        return JumpLong(kScenesAfterStage);
    }
}
