// The way of the game outside its scenes: see game_flow.hpp.
#include "game_flow.hpp"

#include <cstring>

#include "battle_arena.hpp"
#include "battle_frame.hpp"
#include "blocks.hpp"
#include "bombs.hpp"
#include "boss_engine.hpp"
#include "tile_memory.hpp"
#include "enemies.hpp"
#include "extra_objects.hpp"
#include "field_items.hpp"
#include "flow.hpp"
#include "hud.hpp"
#include "hurry_up.hpp"
#include "match.hpp"
#include "object_list.hpp"
#include "pads.hpp"
#include "palette.hpp"
#include "pause.hpp"
#include "random.hpp"
#include "screen.hpp"
#include "scene_start.hpp"
#include "scroll.hpp"
#include "sound.hpp"
#include "special_cells.hpp"
#include "sprites.hpp"
#include "stage_frame.hpp"
#include "stage_intro.hpp"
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

// Direct page.
constexpr uint32_t kBattleGoesOn = 0xBE;               // the end of a battle waits for this
constexpr uint32_t kSceneShown = 0xC0;                 // (nmi.cpp)

constexpr uint32_t kStageShown = 0x7E5D42;             // the stage the game wants (stage_reset.cpp)
constexpr uint32_t kDemoStage = 0x7E5C6E;
constexpr uint16_t kDemoStages = 4;
constexpr uint32_t kSetUpAgain = 0x7E5C40;             // the scenes ask for the title's set-up
constexpr uint32_t kPlayerFlags = addr::Player1 + 2;
constexpr uint16_t kPlayerStageLeft = 0x4000;

constexpr uint16_t kLoading = 0xFFFF;                  // NmiOff
constexpr uint32_t kLowMemory = 0x2000, kAllMemory = 0x20000;

void clear_screen() {
    Screen::show(Screen::kOff);
    TileMemory::clear_all();
    Palette::blacken_screen();
    sprites::clear();
}

void read_pads() {
    Pads::update();
}

void begin_logic() {
    wram::u16(addr::LogicDone) = 0;
}

void begin_loading() {
    wram::u16(addr::NmiOff) = kLoading;
}

// What a stage and a battle load alike.
void load_field() {
    Screen::set_up_field();
    stage::load_object_tiles();
    stage::load_background();
    stage::build_field();
    object_list::reset();
    wram::u16(addr::NmiFrames) = 0;
    read_pads();
    object_list::create_stage_objects();
}

// The map is held and the screen goes dark; then `then`.
void fade_out(flow::Step then) {
    wram::u16(addr::GameModeFlags) |= game_mode::MapHeld;
    wram::u16(addr::LogicDone) = 0;
    flow::then(then);
    Screen::fade_out();
}

void show_scene_colours() {
    ++wram::u16(addr::LogicDone);
    ++wram::u16(kSceneShown);
}

}  // namespace

// ---- power on and title ----

void GameFlow::power_on() {
    std::memset(g_ram, 0, kAllMemory);
    start_over();
}

void GameFlow::start_over() {
    std::memset(g_ram, 0, kLowMemory);
    flow::clear();
    sound::upload_boot();
    show_title();
}

void GameFlow::show_title() {
    Screen::reset();
    begin_loading();
    begin_logic();
    clear_screen();
    wram::u16(addr::GameModeFlags) = game_mode::Demo;
    wram::u16(addr::CurrentStage) = 0;
    match::reset();
    show_scene_colours();
    wram::u16(addr::NmiOff) = 0;
    scene_start::open_title();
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
    flow::then(flow::Step::SetUpStage);
    stage::intro::start();
}

void GameFlow::set_up_stage() {
    begin_loading();
    stage::reset_for_stage();
    Screen::show(Screen::kOff);
    flow::next_frame(flow::Step::EnterStage);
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
    Screen::frame();
    wram::u16(addr::NmiOff) = 0;
    wram::u16(addr::BossObj) = 0;
    flow::next_frame(flow::Step::StageFrame);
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
    flow::then(flow::Step::StageFrameAfterBosses);
    BossEngine::run_frame();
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
    flow::then(flow::Step::EndStageFrame);
    pause::check();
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
    flow::next_frame(flow::Step::StageFrame);
}

void GameFlow::end_stage() {
    BossEngine::end_invulnerability();
    stage::keep_kit();
    fade_out(flow::Step::LeaveStage);
}

void GameFlow::leave_stage() {
    show_scene_colours();
    flow::next_frame(flow::Step::AfterStage);
}

void GameFlow::after_stage() {
    wram::u16(kSceneShown) = 1;
    scene_start::leave_play();
}

// ---- a battle ----

void GameFlow::start_battle() {
    begin_loading();
    stage::reset_for_battle();
    Screen::show(Screen::kOff);
    flow::next_frame(flow::Step::EnterBattle);
}

void GameFlow::enter_battle() {
    load_field();
    match::crown_last_winner();
    stage::place_players_for_battle();
    stage::TileAnimation::load_for_battle();
    Palette::load_stage();
    stage::clear_blast_map();
    stage::play_battle_music();
    Screen::frame();
    wram::u16(addr::NmiOff) = 0;
    flow::next_frame(flow::Step::BattleFrame);
}

void GameFlow::begin_battle_frame() {
    begin_logic();
    Screen::fade_up_step();
    Screen::show_world();
    read_pads();
    blocks::regrowth::update();
    stage::HurryUp::tick();
    blocks::closing_arena::update();
    battle_arena::update();
    battle_frame::update_objects();
    stage::ExtraObjects::run();
    blocks::update_dissolving();
    bombs::update_all();
    blocks::closing_arena::sweep_blast_marks();
    blocks::update_animated_cells();
    Palette::animate();
    match::swap_diseases();
    stage::TileAnimation::update();
    field_items::put_next();
    hud::Clock::tick();
    flow::then(flow::Step::EndBattleFrame);
    pause::check();
}

void GameFlow::finish_battle_frame() {
    Random::next_frame();
    match::check_battle_over();
    ++wram::u16(addr::LogicDone);
    const bool over = wram::u16(addr::GameModeFlags) & game_mode::BombsWait;
    if (over && !wram::u16(kBattleGoesOn)) return end_battle();
    flow::next_frame(flow::Step::BattleFrame);
}

void GameFlow::end_battle() {
    fade_out(flow::Step::LeaveBattle);
}

void GameFlow::leave_battle() {
    show_scene_colours();
    flow::next_frame(flow::Step::AfterBattle);
}

void GameFlow::after_battle() { scene_start::leave_play(); }

}  // namespace core
