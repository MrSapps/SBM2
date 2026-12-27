// The battle results. After a battle with a winner the winner's bomber flies up, falls back onto its place in the row of
// trophies and gets one more, and the four players' trophies are drawn. When the winner has the trophies the match
// needs the champion screen follows, else the next battle.
#include "character_colours.hpp"
#include "tile_memory.hpp"
#include "menu.hpp"
#include "scene.hpp"
#include "screens.hpp"
#include "scene_motion.hpp"
#include "scene_screen.hpp"
#include "scene_tasks.hpp"
#include "sound.hpp"
#include "tiles.hpp"
#include "shared_constants.hpp"
#include "wram.hpp"
#include "data.hpp"

namespace {

using scene::Task;

// The steps that others go on to.
void winner_open(Task t), trophies_open(Task t), wait(Task t), leave(Task t), rise(Task t), spark_open(Task t);
void fall(Task t), trophies_team(Task t), trophies_single(Task t), spark_run1(Task t), spark_run2(Task t);
void spark_last(Task t);

void panel1(Task t), panel2(Task t), panel3(Task t), panel4(Task t);
constexpr Task::State kPanels[] = {panel1, panel2, panel3, panel4};

constexpr scene::Graphics kGraphics = {data::Name::SceneBanksBattle, data::Name::ScenePalettesBattle, data::Name::SceneBlocksResults};
constexpr scene::Graphics kTeamGraphics = {data::Name::SceneBanksBattle, data::Name::ScenePalettesBattle, data::Name::SceneBlocksTeamResults};
constexpr uint16_t kScrollTop = 0x30;
constexpr uint16_t kFrames = 0x0140, kSkippableFrom = 0x0110, kFadeFrames = 0x20;

// The tally line of tiles drawn once every player has a trophy: two tiles at each place of the map.
struct TallyPair { uint16_t vram; uint8_t tile; };
constexpr TallyPair kTally[] = {{0x4044, 0x95}, {0x4064, 0x97}, {0x4084, 0x99}, {0x40A4, 0x97}, {0x40C4, 0x99},
                                {0x40E4, 0x97}, {0x4104, 0x99}, {0x4124, 0x97}, {0x4144, 0x9B}};
constexpr data::Ref kTallyTiles = data::Name::MenuTiles;

// Where the winner's bomber and its new trophy go: a word a player (a team battle: a team), from the tables.
constexpr data::Ref kWinnerX = data::Name::ResultsWinnerX, kWinnerY = data::Name::ResultsWinnerY, kWinnerFrames = data::Name::ResultsWinnerFrames;
constexpr uint16_t kTrophySpacing = 0x20;
constexpr data::Ref kWinnerScript = data::Name::ResultsWinnerScript, kWinnerLandScript = data::Name::ResultsWinnerLandScript, kSparkScript = data::Name::ResultsSparkScript;
constexpr data::Ref kPanelScript = data::Name::ResultsPanelScript, kPanelWinnerScript = data::Name::ResultsPanelWinnerScript;
constexpr uint8_t kLook = 0x30;
constexpr uint16_t kWinnerPull = 0x20, kWinnerFallSpeed = 0xFE00, kWinnerFallFrames = 0x20, kWinnerDrift = 0xFF40;
constexpr uint16_t kPanelY = 0xC0, kPanelRaise = 8;
constexpr uint16_t kTrophiesX = 0x4C, kTeamRowY[] = {0x58, 0x78}, kSingleRowY = 0x38, kSingleRowStep = 0x20;

bool team_battle() { return g_state->menu.mode_played & game_mode::TeamBattle; }
unsigned winner() { return g_state->battle.winner & 3; }

// ---- the tally line ----

void draw_tally_pair(uint16_t vram, uint8_t tile) {
    core::TileMemory::seek(vram);
    core::TileMemory::put(wram::rom16(kTallyTiles + 2u * tile));
    core::TileMemory::put(wram::rom16(kTallyTiles + 2u * uint8_t(tile + 1)));
}

// All four players hold a trophy.
bool all_have_trophies() {
    g_state->scene.all_have_trophies = 0;
    for (unsigned player = 0; player < kPlayers; player++)
        if (!g_state->battle.wins[player]) return false;
    g_state->scene.all_have_trophies = 1;
    return true;
}

void draw_tally() {
    if (!all_have_trophies()) return;
    for (const TallyPair &p : kTally) draw_tally_pair(p.vram, p.tile);
}

// ---- the screen ----

void open(Task t, bool team) {
    scene_screen::turn_off();
    scene::load_graphics(team ? kTeamGraphics : kGraphics);
    g_state->scene.scroll2_y = kScrollTop;
    t.start(scene::fade_in);
    t->wait = kFrames;
    t.start(winner_open);
    t.start(trophies_open);
    if (team) g_state->scene.all_have_trophies = 0;
    else draw_tally();
    for (const Task::State c : kPanels) t.start(c);
    character_colours::set_names(character_colours::Of::Characters);
    character_colours::set_small_sprites(team ? character_colours::Of::Teams : character_colours::Of::Characters);
    t.go_on(wait);
}

// Every fourth frame the backdrop scrolls a line.
void scroll_backdrop() {
    if (!(scene::frame_count() & 3)) g_state->scene.scroll2_x += 1;
}

void wait(Task t) {
    scroll_backdrop();
    if (scene::fading()) return;
    if (t->wait < kSkippableFrom && scene::confirmed()) t->wait = 1;
    if (!t.waited()) return;
    t->wait = kFadeFrames;
    t.start(scene::fade_out);
    sound::fade_out_music();
    t.go_on(leave);
}

// The winner's trophy is counted: the champion screen, or the next battle.
void leave(Task t) {
    scroll_backdrop();
    if (!t.waited()) return;
    const uint16_t count = uint16_t(g_state->battle.wins[winner()] + 1);
    g_state->battle.wins[winner()] = count;
    if (count < g_state->battle.options.battles_to_win) {
        t->next = scene::Next::StageAgain;
        return;
    }
    scene_task::TaskList::clear();
    t.go_on(screens::champion);
}

// ---- the winner ----

// The table entry of the winner (a team battle: its team, 1 or 2).
uint16_t winner_entry() {
    return uint16_t((team_battle() ? (g_state->battle.winner & 1) + 1 : winner()) << 1);
}

uint16_t from_table(uint32_t table) { return wram::rom16(table + winner_entry()); }

void winner_open(Task t) {
    const uint16_t trophies = g_state->battle.wins[winner()];
    t->x = uint16_t(from_table(kWinnerX) + ((trophies & 7) << 5));
    t->wait = from_table(kWinnerFrames);
    t->y = from_table(kWinnerY);
    t->look = kLook;
    t.own<scene::Flight>() = {0, kWinnerPull};
    t.show(kWinnerScript);
    t.go_on(rise);
}

// One frame of its flight; true when its frames ran out.
bool fly(Task t) {
    if (!(scene::frame_count() & 1)) t.start(spark_open);
    scene::accelerate(t.own<scene::Flight>());
    t.move_y(t.own<scene::Flight>().speed);
    t.move_x(kWinnerDrift);
    t.draw();
    return t.waited();
}

void rise(Task t) {
    if (!fly(t)) return;
    t.own<scene::Flight>() = {kWinnerFallSpeed, kWinnerPull};
    t->wait = kWinnerFallFrames;
    t.go_on(fall);
}

void fall(Task t) {
    if (!fly(t)) return;
    t.show(kWinnerLandScript);
    sound::play(sound::Effect::CueRecordStart);
    t.go_on(scene::show);
}

// ---- the trophies ----

void trophies_open(Task t) {
    t->look = kLook;
    t.show(kWinnerScript);
    t.go_on(team_battle() ? trophies_team : trophies_single);
}

// `count` trophies in a row from the task's x; once every player holds one the first place
// is left out.
void draw_trophies(Task t, uint16_t count) {
    bool skip = g_state->scene.all_have_trophies;
    for (; count; count--) {
        if (!skip) scene_task::Animation(t).draw_pieces();
        skip = false;
        t->x += kTrophySpacing;
    }
}

void trophies_team(Task t) {
    for (unsigned team = 0; team < 2; team++) {
        // (a row that went past the right edge leaves the next one there: the high byte stays)
        t.place(uint16_t((t->x & 0xFF00) | kTrophiesX), kTeamRowY[team]);
        draw_trophies(t, g_state->battle.wins[team]);
    }
}

void trophies_single(Task t) {
    for (unsigned player = 0; player < kPlayers; player++) {
        t.place(kTrophiesX, uint16_t(kSingleRowY + kSingleRowStep * player));
        draw_trophies(t, g_state->battle.wins[player]);
    }
}

// ---- sparks and panels ----

// A spark beside the winner, a little off by the record it has.
void spark_open(Task t) {
    const uint16_t offset = uint16_t((t.number() & 3) * 4 - 2);
    t->x += offset;
    t->y += offset;
    t->look = kLook;
    t.show(kSparkScript);
    t.go_on(spark_run1);
}

void spark_run1(Task t) { t.go_on(spark_run2); }
void spark_run2(Task t) { t.go_on(spark_last); }
void spark_last(Task t) { if (t.draw()) t.end(); }

// A player's panel (a team battle: its team's, `team` unless it is the first); the winner's is raised.
constexpr uint8_t kNoTeam = 0xFF;
void panel_open(Task t, uint16_t x, uint8_t look, uint8_t player, uint8_t team) {
    t.place(x, kPanelY);
    t->look = look;
    const unsigned mine = (team != kNoTeam && team_battle() ? team : player) & 3;
    if (mine == winner()) {
        t.show(kPanelWinnerScript);
        t->y += kPanelRaise;
    } else {
        t.show(kPanelScript);
    }
    t.go_on(scene::show);
}

void panel1(Task t) { panel_open(t, 0x38, 0x31, 0, kNoTeam); }
void panel2(Task t) { panel_open(t, 0x68, 0x33, 1, 0); }
void panel3(Task t) { panel_open(t, 0x98, 0x35, 2, 1); }
void panel4(Task t) { panel_open(t, 0xC8, 0x37, 3, 1); }

}  // namespace

void screens::results(Task t) { open(t, false); }
void screens::results_of_teams(Task t) { open(t, true); }
