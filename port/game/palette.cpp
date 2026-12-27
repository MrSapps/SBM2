// The colours: see palette.hpp.
#include "palette.hpp"

#include <algorithm>
#include <iterator>

#include "picture.hpp"
#include "player.hpp"
#include "tiles.hpp"
#include "special_cells.hpp"
#include "wram.hpp"
#include "shared_constants.hpp"
#include "data.hpp"

namespace core {
namespace {

constexpr uint16_t kColoursPerRow = 16, kRowBytes = 32;

// Which rows hold what.
constexpr int kTextRow = 0, kPanelRow = 1, kStageRow = 2, kLevel7Row = 4, kStatusRow = 5, kBattleStageRow = 6;
constexpr int kPlayerRow = 8, kStageSpriteRow = 12, kWorldSpriteRow = 13;

// ROM colours. The tables hold 16-bit addresses in bank $C1.
constexpr uint32_t kBank = 0xC10000;
constexpr data::Ref kTextColours = data::Name::PaletteTextColours, kStatusColours = data::Name::PaletteStatusColours;
constexpr data::Ref kGoldenPanel = data::Name::PaletteGoldenPanel, kGoldenPlayer = data::Name::PaletteGoldenPlayer, kGoldenSick = data::Name::PaletteGoldenSick;
constexpr data::Ref kCharacterPanels = data::Name::PaletteCharacterPanels, kCharacters = data::Name::PaletteCharacters, kSickCharacters = data::Name::PaletteSickCharacters;
constexpr data::Ref kTeamPlayers = data::Name::PaletteTeamPlayers;             // by player
constexpr data::Ref kCharacterMarks = data::Name::PaletteCharacterMarks;          // one colour a character
constexpr data::Ref kBattleStages = data::Name::PaletteBattleStages, kBattleSprites = data::Name::PaletteBattleSprites;   // by stage
constexpr data::Ref kWorlds = data::Name::PaletteWorlds;                  // by world: a table by level
constexpr data::Ref kWorldSprites = data::Name::PaletteWorldSprites, kWorldSpriteRows = data::Name::PaletteWorldSpriteRows;   // (the second: a row a world)
constexpr data::Ref kLevel7Rows = data::Name::PaletteLevel7Rows;              // by world, 24-bit addresses
constexpr data::Ref kLightsOutColours = data::Name::PaletteLightsOutColours, kLightsOnColours = data::Name::PaletteLightsOnColours;   // seven rows
constexpr int kLightRow = 1, kLightRows = 7;
constexpr uint16_t kLightIsOn = 0x0001, kLightIsOff = 0x0002;

constexpr uint16_t kTeamBattle = 0x2000;                // GameModeFlags
constexpr uint16_t kLevel7 = 6;                         // the level that has colours of its own
constexpr uint16_t kLightSwitchStage = 0x05;            // world 0, level 6: no game reaches it

constexpr uint16_t kGoldenBomber = 0x0100;              // player flag: won the last battle

// The colours that blink (animate).
constexpr uint16_t kExitLit = 0x0010, kLooksSick = 0x0008;
constexpr uint16_t kLooksHealthy = 0x0800;              // a healthy player's own colours are in place
constexpr int kExitColour = 0x5F;
constexpr uint16_t kExitBright = 0x7D83, kExitDark = 0x00BF;
constexpr uint16_t kExitBlinkFrames = 1, kSickBlinkFrames = 3;

uint16_t &colour(int index) { return g_state->graphics.colours[index]; }

void copy_rows(int row, uint32_t source, int rows = 1) {
    for (int i = 0; i < rows * kColoursPerRow; i++) colour(row * kColoursPerRow + i) = wram::rom16(source + i * 2u);
}

// Entry `index` of a table of addresses in bank $C1.
uint32_t entry(uint32_t table, uint16_t index) { return kBank | wram::rom16(table + index * 2u); }

bool in_battle() { return g_state->mode.flags & game_mode::Battle; }
bool in_team_battle() { return g_state->mode.flags & kTeamBattle; }
uint16_t stage() { return g_state->stage.number; }
uint16_t world() { return (stage() & 0xF0) >> 4; }
uint16_t level() { return stage() & 0x0F; }

player::Player player_at(int n) { return player::Player::numbered(uint8_t(n)); }
uint16_t character_of(int n) { return g_state->battle.options.characters[n]; }
bool is_golden(int n) { return player_at(n)->flags & kGoldenBomber; }

// C0:0FB0  The shadow colours of the stage are the players' panels' too.
void share_shadow_colours() {
    constexpr int kStageShadows = 0x6B, kPanelShadows = 0x1B, kShadows = 3;
    const int panels = in_battle() ? kPlayers : 1;
    for (int n = 0; n < panels; n++)
        for (int i = 0; i < kShadows; i++)
            colour(kPanelShadows + n * kColoursPerRow + i) = colour(kStageShadows + i);
}

// C0:101C / 1037 (and the same for the other players)  The colours a player normally has.
void load_player(int n) {
    copy_rows(kPlayerRow + n, is_golden(n)       ? kGoldenPlayer
                              : in_team_battle() ? entry(kTeamPlayers, n)
                                                 : entry(kCharacters, character_of(n)));
}

// C0:0676 / 0691  ... and those it blinks to while it has a disease.
void load_sick_player(int n) {
    copy_rows(kPlayerRow + n, is_golden(n) ? kGoldenSick : entry(kSickCharacters, character_of(n)));
}

// C0:107E / 113E / 11FE / 12BE  A player and its status panel (in a team battle: the team's).
void load_player_and_panel(int n) {
    copy_rows(kPanelRow + n, is_golden(n) ? kGoldenPanel
                                          : entry(kCharacterPanels, in_team_battle() ? n / 2 : character_of(n)));
    load_player(n);
}

// C0:13D8
void load_text() {
    copy_rows(kTextRow, kTextColours);
    copy_rows(kStatusRow, kStatusColours);
}

// C0:140D  The colour of each player's mark in the status bar: its character's.
void load_player_marks() {
    constexpr int kMarks[kPlayers] = {1, 2, 5, 6};
    for (int n = 0; n < kPlayers; n++) colour(kMarks[n]) = wram::rom16(kCharacterMarks + character_of(n) * 2u);
}

// C0:0F5E
void load_battle_stage() {
    copy_rows(kBattleStageRow, entry(kBattleStages, stage()), 2);
    copy_rows(kStageSpriteRow, entry(kBattleSprites, stage()), 4);
    for (int n = 0; n < kPlayers; n++) load_player_and_panel(n);
    share_shadow_colours();
}

// C0:131C (with C0:139E, the sprites)
void load_world_stage() {
    copy_rows(kStageRow, entry(entry(kWorlds, world()), level()), 6);
    load_player_and_panel(0);
    share_shadow_colours();
    copy_rows(kWorldSpriteRow, kWorldSprites, 3);
    copy_rows(kWorldSpriteRow, kWorldSpriteRows + world() * kRowBytes);
}

// C0:1467-1497  An unused stage with a light switch like world 5's: it starts dark.
void load_light_switch() {
    if (stage() != kLightSwitchStage) return;
    stage::find_light_switch();
    if (!(g_state->field.light_switch[0].state & 0x8000)) copy_rows(kLightRow, kLightsOutColours, kLightRows);
}

// C0:062C  The exit's colour changes every other time.
void blink_exit() {
    if (g_state->colours.exit_blink_wait) {
        --g_state->colours.exit_blink_wait;
        return;
    }
    g_state->colours.exit_blink_wait = kExitBlinkFrames;
    g_state->colours.blink ^= kExitLit;
    colour(kExitColour) = g_state->colours.blink & kExitLit ? kExitBright : kExitDark;
}

// C0:06B7 / 076B / 081D / 08CF  A player with a disease blinks; a healthy one gets its own colours back once.
void animate_player(int n) {
    auto &state = g_state->colours.blink;
    auto &wait = g_state->colours.sick_wait[n];
    const uint16_t looks_healthy = kLooksHealthy >> n, looks_sick = kLooksSick >> n;

    if (player_at(n)->kit.disease == 0) {
        if (state & looks_healthy) return;
        state |= looks_healthy;
        load_player(n);
        return;
    }
    state &= uint16_t(~looks_healthy);
    if (wait) {
        --wait;
        return;
    }
    wait = kSickBlinkFrames;
    state ^= looks_sick;
    if (state & looks_sick) load_sick_player(n);
    else load_player(n);
}

}  // namespace

void Palette::set_row(int row, uint32_t source) { copy_rows(row, source); }

void Palette::send() {
    constexpr uint16_t kBits = 0x7FFF;
    for (unsigned i = 0; i < video::kColours; i++) picture().colours[i] = colour(int(i)) & kBits;
}

void Palette::blacken_screen() { std::fill(std::begin(picture().colours), std::end(picture().colours), uint16_t(0)); }

void Palette::load_stage() {
    if (in_battle()) {
        load_text();
        load_player_marks();
        load_battle_stage();
        return;
    }
    load_world_stage();
    load_text();
    if (level() == kLevel7) copy_rows(kLevel7Row, wram::rom24(kLevel7Rows + world() * 4u));
    load_light_switch();
}

void Palette::animate() {
    if (!(g_state->frame.shown & 1)) return;
    blink_exit();
    const int players = in_battle() ? kPlayers : 1;
    for (int n = 0; n < players; n++) animate_player(n);
}

void Palette::set_light(bool on) {
    const uint16_t wanted = on ? kLightIsOn : kLightIsOff;
    if (g_state->colours.light & wanted) return;
    g_state->colours.light = wanted;
    copy_rows(kLightRow, on ? kLightsOnColours : kLightsOutColours, kLightRows);
}

}  // namespace core
