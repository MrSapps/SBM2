// The menu before a battle: see battle_menu.hpp.
#include "battle_menu.hpp"

#include "battle_settings.hpp"
#include "character_colours.hpp"
#include "menu_input.hpp"
#include "scene.hpp"
#include "scene_graphics.hpp"
#include "scene_screen.hpp"
#include "sound.hpp"

namespace battle_menu {
namespace {

using scene::Task;
using scenes::MenuCursor;
using scenes::OptionRows;
using Column = menu::PointerColumn::Where;
using Pictures = menu::OptionPictures::Where;
namespace settings = battle_settings;
namespace choice = battle_settings::menu;

namespace code {
constexpr uint16_t kDrawPointers = 0x1EDB, kDrawPlayers = 0x1EF5, kDrawTeams = 0x1F0B, kDrawRules = 0x1F21;
constexpr uint16_t kMatch = 0x1F52, kShowTeams = 0x1FCA, kTeams = 0x2002, kShowPlayers = 0x20BE, kPlayers = 0x20F6;
constexpr uint16_t kOpenRules = 0x2286, kShowRules = 0x22D5, kRules = 0x22F7, kArena = 0x2399;
constexpr uint16_t kArrows[] = {0x24F8, 0x267F, 0x261B};   // (scenes.cpp)
}  // namespace code

constexpr uint32_t kSongs = 0xC3A267;
constexpr uint8_t kTune = 3;
constexpr scene::Graphics kGraphics = {0xCC6EEA, 0xCC6EBA, 0xCC6DD2};
constexpr uint32_t kSmallBlocks = 0xCC6E37;

// The lists lie beside each other on one large map: a screen of the menu is a place it scrolls to.
constexpr uint32_t kScrollX = 0x7F4022, kScrollY = 0x7F4024, kSkyX = 0x7F4026, kSkyY = 0x7F4028;
constexpr uint16_t kSkyStart = 0x03C0;
constexpr uint16_t kMatchCells = 0, kTeamCells = 0x0600, kPlayerCells = 0x0010, kRuleCells = 0x0400;
constexpr uint16_t kLastRow = 3;

constexpr OptionRows::Lists kPlayerValues = {0xCC682A, 0xCC681E}, kRuleValues = {0xCC684C, 0xCC6840};

void scroll_to(uint16_t x, uint16_t y) {
    wram::u16(kScrollX) = x;
    wram::u16(kScrollY) = y;
}

bool tag_match() { return wram::u16(choice::kMatch) == choice::Tag; }
bool plays(unsigned player) { return settings::of_player(choice::kPlayedBy, player) != settings::Nobody; }

void confirm(Task t, uint16_t next) {
    t.go_on_at(next);
    sound::send_effect(sound::Effect::MenuConfirm);
}

// ---- it opens ----

// Where no pad is plugged in, the computer plays.
void give_padless_to_computer() {
    constexpr uint32_t kPads = 0x0000CD;               // a byte a pad: its kind
    constexpr uint8_t kKind = 0x1F, kStandardPad = 1;
    for (unsigned n = 0; n < settings::kPlayers; n++) {
        auto played_by = settings::of_player(settings::kPlayedBy, n);
        if ((wram::u8(kPads + n) & kKind) != kStandardPad && played_by == settings::Person) played_by = settings::Computer;
    }
}

// The menu starts with what the last battle was played with.
void take_last_settings() {
    for (unsigned n = 0; n < settings::kPlayers; n++) {
        settings::of_player(settings::kWins, n) = 0;
        settings::of_player(choice::kPlayedBy, n) = uint16_t(settings::of_player(settings::kPlayedBy, n));
    }
    const uint16_t battles = wram::u16(settings::kBattlesToWin);
    wram::u16(choice::kBattlesToWin) = battles ? uint16_t(battles - 1) : uint16_t(0);
    wram::u16(choice::kLevelOfComputers) = uint16_t(wram::u16(settings::kLevelOfComputers));
    wram::u16(choice::kTimeLimit) = uint16_t(wram::u16(settings::kTimeLimit));
    wram::u16(choice::kGoldenBomber) = uint16_t(wram::u16(settings::kGoldenBomber));
}

void draw_pointers(Task t) {
    scene_graphics::Loader::clear_scroll();
    menu::OptionPictures::draw_pointers();
    t.go_on_at(code::kDrawPlayers);
}
void draw_players(Task t) {
    menu::OptionPictures::draw_first();
    t.go_on_at(code::kDrawTeams);
}
void draw_teams(Task t) {
    menu::OptionPictures::draw_second();
    t.go_on_at(code::kDrawRules);
}
void draw_rules(Task t) {
    menu::OptionPictures::draw_third();
    scene_screen::turn_off();
    wram::u16(kSkyY) = kSkyStart;
    MenuCursor::set_limits(choice::Single, choice::Tag);
    t.go_on_at(code::kMatch);
}

void open(Task t) {
    give_padless_to_computer();
    scene::play_music(kSongs, kTune);
    scene_screen::turn_off();
    take_last_settings();
    scene::load_graphics(kGraphics);
    menu::TileBlocks::draw_list_small(kSmallBlocks);
    t.start(scene::kFadeIn);
    for (const uint16_t arrow : code::kArrows) t.start(arrow);
    draw_pointers(t);
}

// ---- the kind of match ----

void pick_match(Task t) {
    if (scene::frame_count() % 4 == 0) ++wram::u16(kSkyX);
    if (scene::fading()) return;
    if (scene::confirmed()) return confirm(t, tag_match() ? code::kShowTeams : code::kShowPlayers);
    MenuCursor(choice::kMatch).run_rows(Column::Menu, kMatchCells);
}

// ---- who plays ----

void run_player_rows(Column column, Pictures pictures, uint16_t cells) {
    MenuCursor(choice::kPlayerRow).run_rows(column, cells);
    OptionRows(choice::kPlayerRow, kPlayerValues, OptionRows::Rule::PersonNeedsPad).run(pictures, cells);
}

void show_teams(Task t) {
    scene_screen::turn_off();
    character_colours::reset_names();
    scroll_to(0x0200, 0x0100);
    MenuCursor::set_limits(0, kLastRow);
    t.go_on_at(code::kTeams);
}

void pick_teams(Task t) {
    if (scene::confirmed()) {
        if ((plays(0) || plays(1)) && (plays(2) || plays(3))) return confirm(t, code::kOpenRules);
        sound::send_effect(sound::Effect::PasswordRejected);
    } else if (scenes::pressed(scenes::Pad::B)) {
        return t.go_on_at(code::kDrawPointers);
    }
    run_player_rows(Column::List, Pictures::Shifted, kTeamCells);
}

void show_players(Task t) {
    scene_screen::turn_off();
    character_colours::set_names(character_colours::Of::Picks);
    scroll_to(0x0100, 0);
    MenuCursor::set_limits(0, kLastRow);
    t.go_on_at(code::kPlayers);
}

void pick_players(Task t) {
    constexpr uint32_t kPressedByPlayer = 0x7F4032;    // a pad has 6 bytes
    if (scene::confirmed()) {
        unsigned players = 0;
        for (unsigned n = 0; n < settings::kPlayers; n++) players += plays(n);
        if (players >= 2) return confirm(t, code::kOpenRules);
        sound::send_effect(sound::Effect::PasswordRejected);
    }
    for (unsigned n = 0; n < settings::kPlayers; n++) {
        if (!(wram::u16(kPressedByPlayer + 6 * n) & uint16_t(scenes::Pad::Select))) continue;
        scenes::pick_next_character(choice::kPicks + 2 * n);
        character_colours::set_names(character_colours::Of::Picks);
    }
    if (scenes::pressed(scenes::Pad::B)) return t.go_on_at(code::kDrawPointers);
    run_player_rows(Column::Menu, Pictures::Plain, kPlayerCells);
}

// ---- the rules ----

// A tag match has no golden bomber: its row, the last, is not there.
void open_rules(Task t) {
    scene_screen::turn_off();
    MenuCursor::set_limits(0, kLastRow);
    if (tag_match()) {
        wram::u16(choice::kGoldenBomber) = 0;
        if (wram::u16(choice::kRuleRow) == kLastRow) wram::u16(choice::kRuleRow) = kLastRow - 1;
        MenuCursor::set_limits(0, kLastRow - 1);
        menu::OptionPictures::draw_third();
    }
    t.go_on_at(code::kShowRules);
}

void show_rules(Task t) {
    scroll_to(0x0200, 0);
    t.go_on_at(code::kRules);
}

void pick_rules(Task t) {
    if (scene::confirmed()) return confirm(t, code::kArena);
    if (scenes::pressed(scenes::Pad::B)) return t.go_on_at(tag_match() ? code::kShowTeams : code::kShowPlayers);
    MenuCursor(choice::kRuleRow).run_rows(Column::Menu, kRuleCells);
    OptionRows(choice::kRuleRow, kRuleValues, OptionRows::Rule::Wrap).run(Pictures::Plain, kRuleCells);
}

}  // namespace
}  // namespace battle_menu

extern "C" {
using namespace battle_menu;
void BattleMenu_Open(void) { scene::run(battle_menu::open); }
void BattleMenu_DrawPointers(void) { scene::run(draw_pointers); }
void BattleMenu_DrawPlayers(void) { scene::run(draw_players); }
void BattleMenu_DrawTeams(void) { scene::run(draw_teams); }
void BattleMenu_DrawRules(void) { scene::run(draw_rules); }
void BattleMenu_Match(void) { scene::run(pick_match); }
void BattleMenu_ShowTeams(void) { scene::run(show_teams); }
void BattleMenu_Teams(void) { scene::run(pick_teams); }
void BattleMenu_ShowPlayers(void) { scene::run(show_players); }
void BattleMenu_Players(void) { scene::run(pick_players); }
void BattleMenu_OpenRules(void) { scene::run(open_rules); }
void BattleMenu_ShowRules(void) { scene::run(show_rules); }
void BattleMenu_Rules(void) { scene::run(pick_rules); }
}
