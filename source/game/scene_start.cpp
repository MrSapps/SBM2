// Between the play and its scenes: see scene_start.hpp.
#include "scene_start.hpp"

#include <cassert>

#include "boss_engine.hpp"
#include "flow.hpp"
#include "game_flow.hpp"
#include "next_stage.hpp"
#include "palette_fades.hpp"
#include "scene_graphics.hpp"
#include "screen.hpp"
#include "scene_loop.hpp"
#include "scene_screen.hpp"
#include "scene_tasks.hpp"
#include "screens.hpp"
#include "tiles.hpp"
#include "state.hpp"
#include "shared_constants.hpp"
#include "data.hpp"

namespace scene_start {
namespace {

constexpr uint16_t kStageLeft = 0x4000;               // the player went through the exit

// Parts of CurrentStage.
constexpr uint16_t kWorld = 0x00F0, kLevel = 0x000F, kBossLevel = 7, kLevelBeforeBoss = 6, kLastStage = 0x60;

namespace tables {
constexpr data::Ref kDemoArenas = data::Name::SceneStartDemoArenas;            // words
constexpr data::Ref kArenas = data::Name::SceneStartArenas;                // a byte an entry of the menu
constexpr uint16_t kDemos = 3;
}  // namespace tables

// Nobody is the champion, nothing was won.
void forget_champion() {
    for (BattleOptions *options : {&g_state->battle.options, &g_state->menu.options})
        options->champion = options->prize = BattleOptions::kNone;
}

void first_characters(uint16_t (&of_players)[kMostPlayers]) {
    for (unsigned n = 0; n < kPlayers; n++) of_players[n] = uint16_t(n);
}

// What is left of the play goes: the screen may lead to another world.
void go_on_with(scene::Task::State screen) {
    for (BombRecord &bomb : g_state->bombs.records) bomb = {};
    scene::screen_task().go_on(screen);
    scene_loop::wait_for_frame();
}

void clear_scenes() {
    scene_screen::turn_off();
    core::Screen::set_up_scene();
    scene_screen::clear_sprites();
    scene_task::TaskList::clear();
    palette_fades::reset();
    g_state->field.grow_places[0] = {};       // (the next stage may have no blocks that grow back)
    g_state->field.growing = {};
}

// The scenes run in the game mode of the scenes; the mode that was played is put back and the play goes on: with the
// next stage, or with the same stage or battle again (the picture is set up from the start for the last).
void return_to_play(void (*go_on)(), bool set_up_picture) {
    g_state->stage.set_up_again = set_up_picture ? 1 : 0;
    g_state->mode.flags = g_state->menu.mode_played;
    go_on();
}

}  // namespace

// ---- the title ----

void open_title() {
    g_state->mode.flags = game_mode::Demo;
    g_state->frame.logic_done = 0;
    BossEngine::stop();
    flow::next_frame(flow::Step::TitleScreenOff);
}

void show_title() {
    clear_scenes();
    first_characters(g_state->menu.picks);
    first_characters(g_state->menu.options.characters);
    first_characters(g_state->battle.options.characters);
    const uint16_t frame = g_state->scene.frame, start = (frame & 0x3F) >> 1;
    g_state->scene.random_place = start;
    g_state->scene.random_behind = uint16_t(start + frame);
    go_on_with(screens::intro);
}

// ---- after a stage or a battle ----

void leave_play() {
    if (g_state->title.demo_runs) return open_title();
    g_state->menu.mode_played = g_state->mode.flags;
    g_state->mode.flags = game_mode::Demo;
    g_state->battle.options.prize = g_state->menu.options.prize;
    g_state->battle.options.champion = g_state->menu.options.champion;
    g_state->frame.logic_done = 0;
    flow::next_frame(flow::Step::AfterPlayScreenOff);
}

namespace {
// The story of the world that has just been won, or the ending.
void show_story() {
    using namespace screens;
    constexpr scene::Task::State kStories[] = {story_after_world1, story_after_world1, story_after_world1, story_after_world2,
                                               story_after_world3, story_after_world4, ending, ending};
    go_on_with(kStories[(g_state->stage.number & 0x70) >> 4]);
}

// The stage is won: the next one, or the story when that is in another world.
void go_on_after_win() {
    const uint16_t world = g_state->stage.number & kWorld;
    g_state->boss.beaten = 0;
    stage::NextStage::advance();
    if ((g_state->stage.number & kWorld) == world) return return_to_play(core::GameFlow::start_stage, false);
    show_story();
}

void after_stage() {
    g_state->boss.touches_player = 0;
    auto &stage = g_state->stage.number;
    if (stage == kLastStage) return show_story();
    if (g_state->boss.beaten) return go_on_after_win();
    const bool left = g_state->objects.records[0].mode & kStageLeft;
    if (!left && (stage & kLevel) == kBossLevel) stage = uint16_t((stage & kWorld) | kLevelBeforeBoss);
    if (left) return go_on_after_win();
    if (--g_state->mode.lives) return return_to_play(core::GameFlow::start_stage, false);
    g_state->player.continues = 0;
    go_on_with(screens::continue_game);
}

}  // namespace

void after_play() {
    BossEngine::stop();
    clear_scenes();
    const uint16_t mode = g_state->menu.mode_played;
    if (mode & game_mode::Demo) return return_to_play(core::GameFlow::after_battle_scenes, true);
    if (!(mode & game_mode::Battle)) return after_stage();
    if (g_state->battle.winner == BattleOptions::kNone) return go_on_with(screens::tie);
    go_on_with(mode & game_mode::TeamBattle ? screens::results_of_teams : screens::results);
}

// ---- into the play ----

namespace {

void start_play(uint16_t mode) {
    g_state->mode.flags = mode;
    core::GameFlow::leave_scenes();
}

void start_demo() {
    g_state->title.demo_runs = 0xFFFF;
    for (unsigned n = 0; n < kPlayers; n++) g_state->battle.options.played_by[n] = BattleOptions::Computer;
    first_characters(g_state->battle.options.characters);
    g_state->battle.options.battles_to_win = 3;
    g_state->battle.options.level_of_computers = 3;
    g_state->battle.options.time_limit = 0;
    g_state->battle.options.golden_bomber = 0;
    g_state->battle.options.prize = BattleOptions::kNone;
    g_state->battle.options.champion = BattleOptions::kNone;
    const uint16_t next = uint16_t(g_state->title.demo_on + 1);
    const uint16_t demo = next < tables::kDemos ? next : 0;
    g_state->title.demo_on = demo;
    g_state->stage.number = data::word(tables::kDemoArenas + 2u * (demo & 3));
    start_play(game_mode::Battle | game_mode::Demo);
}

void start_new_game() {
    g_state->title.demo_runs = 0;
    start_play(0);
}

void start_battle() {
    for (unsigned n = 0; n < kPlayers; n++) {
        const uint16_t pick = g_state->menu.picks[n];
        g_state->menu.options.characters[n] = pick;
        g_state->battle.options.characters[n] = pick;
    }
    g_state->title.demo_runs = 0;
    const bool teams = g_state->menu.match != kSingleMatch;
    if (teams) {
        first_characters(g_state->menu.options.characters);
        first_characters(g_state->battle.options.characters);
        forget_champion();
    }
    for (unsigned n = 0; n < kPlayers; n++)
        g_state->battle.options.played_by[n] = g_state->menu.options.played_by[n];
    g_state->battle.options.battles_to_win = uint16_t(g_state->menu.options.battles_to_win + 1);
    g_state->battle.options.level_of_computers = g_state->menu.options.level_of_computers;
    g_state->battle.options.time_limit = g_state->menu.options.time_limit;
    const uint16_t golden = g_state->menu.options.golden_bomber;
    g_state->battle.options.golden_bomber = golden;
    if (golden) {
        g_state->battle.options.prize = g_state->menu.options.prize;
        g_state->battle.options.champion = g_state->menu.options.champion;
    } else {
        forget_champion();
    }
    g_state->stage.number = data::byte(tables::kArenas + (g_state->menu.arena & 0x0F)) & 0x0F;
    start_play(teams ? game_mode::Battle | game_mode::TeamBattle : uint16_t(game_mode::Battle));
}

}  // namespace

void go_on_to(scene::Next next) {
    using scene::Next;
    switch (next) {
    case Next::Restart: return open_title();
    case Next::Demo: return start_demo();
    case Next::NewGame: return start_new_game();
    case Next::Battle: return start_battle();
    case Next::Stage: return return_to_play(core::GameFlow::start_stage, false);
    case Next::StageAgain: return return_to_play(core::GameFlow::after_battle_scenes, false);
    case Next::None: break;
    }
    assert(false);
}

}  // namespace scene_start
