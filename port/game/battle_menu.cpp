// The menu before a battle: the kind of match, who plays and as whom, the rules. The arena is picked after it
// (arena_select.cpp).
#include "arena_select.hpp"
#include "screens.hpp"
#include "shared_constants.hpp"
#include "character_colours.hpp"
#include "menu_input.hpp"
#include "scene.hpp"
#include "scene_graphics.hpp"
#include "scene_screen.hpp"
#include "sound.hpp"
#include "data.hpp"

namespace {

using scene::Task;
using scenes::MenuCursor;
using scenes::OptionRows;
using Column = menu::PointerColumn::Where;
using Pictures = menu::OptionPictures::Where;

// The steps that others go on to.
void draw_players(Task t), draw_teams(Task t), draw_rules(Task t), pick_match(Task t), show_teams(Task t);
void show_players(Task t), pick_teams(Task t), open_rules(Task t), draw_pointers(Task t), pick_players(Task t);
void show_rules(Task t), pick_rules(Task t);

constexpr Task::State kArrows[] = {arena_select::start_blinking, arena_select::right_arrow, arena_select::left_arrow};
constexpr sound::Music kSongs = sound::Music::Menus;
constexpr int kTune = 2;
constexpr scene::Graphics kGraphics = {data::Name::SceneBanksBattle, data::Name::ScenePalettesBattle, data::Name::SceneBlocksBattleMenu};
constexpr data::Ref kSmallBlocks = data::Name::BattleMenuSmallBlocks;

// The lists lie beside each other on one large map: a screen of the menu is a place it scrolls to.
constexpr uint16_t kSkyStart = 0x03C0;
constexpr uint16_t kMatchCells = 0, kTeamCells = 0x0600, kPlayerCells = 0x0010, kRuleCells = 0x0400;
constexpr uint16_t kLastRow = 3;

void scroll_to(uint16_t x, uint16_t y) {
    g_state->scene.scroll1_x = x;
    g_state->scene.scroll1_y = y;
}

bool tag_match() { return g_state->menu.match == kTagMatch; }
bool plays(unsigned player) { return g_state->menu.options.played_by[player] != BattleOptions::Nobody; }

void confirm(Task t, Task::State next) {
    t.go_on(next);
    sound::play(sound::Effect::MenuConfirm);
}

// ---- it opens ----

// Where no pad is plugged in, the computer plays.
void give_padless_to_computer() {
    for (unsigned n = 0; n < kPlayers; n++) {
        uint16_t &played_by = g_state->battle.options.played_by[n];
        if (!g_state->pads.plugged[n] && played_by == BattleOptions::Person) played_by = BattleOptions::Computer;
    }
}

// The menu starts with what the last battle was played with.
void take_last_settings() {
    for (unsigned n = 0; n < kPlayers; n++) {
        g_state->battle.wins[n] = 0;
        g_state->menu.options.played_by[n] = g_state->battle.options.played_by[n];
    }
    const uint16_t battles = g_state->battle.options.battles_to_win;
    g_state->menu.options.battles_to_win = battles ? uint16_t(battles - 1) : uint16_t(0);
    g_state->menu.options.level_of_computers = g_state->battle.options.level_of_computers;
    g_state->menu.options.time_limit = g_state->battle.options.time_limit;
    g_state->menu.options.golden_bomber = g_state->battle.options.golden_bomber;
}

void draw_pointers(Task t) {
    scene_graphics::Loader::clear_scroll();
    menu::OptionPictures::draw_pointers();
    t.go_on(draw_players);
}
void draw_players(Task t) {
    menu::OptionPictures::draw_first();
    t.go_on(draw_teams);
}
void draw_teams(Task t) {
    menu::OptionPictures::draw_second();
    t.go_on(draw_rules);
}
void draw_rules(Task t) {
    menu::OptionPictures::draw_third();
    scene_screen::turn_off();
    g_state->scene.scroll2_y = kSkyStart;
    MenuCursor::set_limits(kSingleMatch, kTagMatch);
    t.go_on(pick_match);
}

void open(Task t) {
    give_padless_to_computer();
    scene::play_music(kSongs, kTune);
    scene_screen::turn_off();
    take_last_settings();
    scene::load_graphics(kGraphics);
    menu::TileBlocks::draw_list_small(kSmallBlocks);
    t.start(scene::fade_in);
    for (const Task::State arrow : kArrows) t.start(arrow);
    draw_pointers(t);
}

// ---- the kind of match ----

void pick_match(Task t) {
    if (scene::frame_count() % 4 == 0) ++g_state->scene.scroll2_x;
    if (scene::fading()) return;
    if (scene::confirmed()) return confirm(t, tag_match() ? show_teams : show_players);
    MenuCursor(g_state->menu.match).run_rows(Column::Menu, kMatchCells);
}

// ---- who plays ----

void run_player_rows(Column column, Pictures pictures, uint16_t cells) {
    MenuCursor(g_state->menu.player_row).run_rows(column, cells);
    OptionRows(g_state->menu.player_row, menu::OptionPictures::players(), OptionRows::Rule::PersonNeedsPad).run(pictures, cells);
}

void show_teams(Task t) {
    scene_screen::turn_off();
    character_colours::reset_names();
    scroll_to(0x0200, 0x0100);
    MenuCursor::set_limits(0, kLastRow);
    t.go_on(pick_teams);
}

void pick_teams(Task t) {
    if (scene::confirmed()) {
        if ((plays(0) || plays(1)) && (plays(2) || plays(3))) return confirm(t, open_rules);
        sound::play(sound::Effect::PasswordRejected);
    } else if (scenes::pressed(scenes::Pad::B)) {
        return t.go_on(draw_pointers);
    }
    run_player_rows(Column::List, Pictures::Shifted, kTeamCells);
}

void show_players(Task t) {
    scene_screen::turn_off();
    character_colours::set_names(character_colours::Of::Picks);
    scroll_to(0x0100, 0);
    MenuCursor::set_limits(0, kLastRow);
    t.go_on(pick_players);
}

void pick_players(Task t) {
    if (scene::confirmed()) {
        unsigned players = 0;
        for (unsigned n = 0; n < kPlayers; n++) players += plays(n);
        if (players >= 2) return confirm(t, open_rules);
        sound::play(sound::Effect::PasswordRejected);
    }
    for (unsigned n = 0; n < kPlayers; n++) {
        if (!(g_state->scene.pads[n].pressed & uint16_t(scenes::Pad::Select))) continue;
        scenes::pick_next_character(n);
        character_colours::set_names(character_colours::Of::Picks);
    }
    if (scenes::pressed(scenes::Pad::B)) return t.go_on(draw_pointers);
    run_player_rows(Column::Menu, Pictures::Plain, kPlayerCells);
}

// ---- the rules ----

// A tag match has no golden bomber: its row, the last, is not there.
void open_rules(Task t) {
    scene_screen::turn_off();
    MenuCursor::set_limits(0, kLastRow);
    if (tag_match()) {
        g_state->menu.options.golden_bomber = 0;
        if (g_state->menu.rule_row == kLastRow) g_state->menu.rule_row = kLastRow - 1;
        MenuCursor::set_limits(0, kLastRow - 1);
        menu::OptionPictures::draw_third();
    }
    t.go_on(show_rules);
}

void show_rules(Task t) {
    scroll_to(0x0200, 0);
    t.go_on(pick_rules);
}

void pick_rules(Task t) {
    if (scene::confirmed()) return confirm(t, screens::arena_select);
    if (scenes::pressed(scenes::Pad::B)) return t.go_on(tag_match() ? show_teams : show_players);
    MenuCursor(g_state->menu.rule_row).run_rows(Column::Menu, kRuleCells);
    OptionRows(g_state->menu.rule_row, menu::OptionPictures::rules(), OptionRows::Rule::Wrap).run(Pictures::Plain, kRuleCells);
}

}  // namespace

void screens::battle_menu(Task t) { open(t); }
void screens::battle_rules(Task t) { open_rules(t); }
