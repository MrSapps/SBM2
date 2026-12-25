// The battle results (CC:4904-5212). After a battle with a winner ($7E5C3E, set at CC:27C2) the winner's bomber flies
// up, falls back onto its place in the row of trophies and gets one more, and the four players' trophies are drawn.
// When the winner has the trophies the match needs ($7E5C5A) the champion screen follows, else the next battle.
#include "character_colours.hpp"
#include "core.hpp"
#include "menu.hpp"
#include "scene.hpp"
#include "scene_codes.hpp"
#include "scene_motion.hpp"
#include "scene_screen.hpp"
#include "scene_tasks.hpp"
#include "sound.hpp"
#include "tiles.hpp"
#include "shared_constants.hpp"

namespace {

using scene::Task;

namespace code {
constexpr uint16_t kWait = 0x4BE7, kLeave = 0x4C5B, kWinner = 0x4D16, kTrophies = 0x4F2A, kWinnerRise = 0x4E43,
                   kWinnerFall = 0x4EB5, kWinnerLanded = 0x4F25, kTrophiesTeam = 0x4F72, kTrophiesSingle = 0x4FAD,
                   kSpark = 0x5062, kSparkRun1 = 0x50B1, kSparkRun2 = 0x50C3, kSparkRun3 = 0x50D5, kPanel = 0x51E1;
constexpr uint16_t kPanels[] = {0x50E0, 0x5100, 0x512F, 0x515E};
}  // namespace code

constexpr uint32_t kModePlayed = 0x001CAD;
constexpr uint32_t kTrophies = 0x7E5E66;              // a word a player
constexpr uint32_t kTrophiesToWin = 0x7E5C5A;
constexpr uint32_t kBackdropScroll = 0x7F4026, kScrollY = 0x7F4028, kAllHaveTrophies = 0x7F402A;

constexpr scene::Graphics kGraphics = {0xCC6EEA, 0xCC6EBA, 0xCC4CD8};
constexpr scene::Graphics kTeamGraphics = {0xCC6EEA, 0xCC6EBA, 0xCC4CF7};
constexpr uint16_t kScrollTop = 0x30;
constexpr uint16_t kFrames = 0x0140, kSkippableFrom = 0x0110, kFadeFrames = 0x20;

// The tally line of tiles drawn once every player has a trophy: two tiles at each place of the map.
struct TallyPair { uint16_t vram; uint8_t tile; };
constexpr TallyPair kTally[] = {{0x4044, 0x95}, {0x4064, 0x97}, {0x4084, 0x99}, {0x40A4, 0x97}, {0x40C4, 0x99},
                                {0x40E4, 0x97}, {0x4104, 0x99}, {0x4124, 0x97}, {0x4144, 0x9B}};
constexpr uint32_t kTallyTiles = 0xCC9575;

// Where the winner's bomber and its new trophy go: a word a player (a team battle: a team), from the tables.
constexpr uint32_t kWinnerX = 0xCC4E2B, kWinnerY = 0xCC4E33, kWinnerFrames = 0xCC4E3B;
constexpr uint16_t kTrophySpacing = 0x20;
constexpr uint32_t kWinnerScript = 0xC77D06, kWinnerLandScript = 0xC77D0B, kSparkScript = 0xC77D24;
constexpr uint32_t kPanelScript = 0xC77CE4, kPanelWinnerScript = 0xC77CFD;
constexpr uint8_t kLook = 0x30;
constexpr uint16_t kWinnerPull = 0x20, kWinnerFallSpeed = 0xFE00, kWinnerFallFrames = 0x20, kWinnerDrift = 0xFF40;
constexpr uint16_t kPanelY = 0xC0, kPanelRaise = 8;
constexpr uint16_t kTrophiesX = 0x4C, kTeamRowY[] = {0x58, 0x78}, kSingleRowY = 0x38, kSingleRowStep = 0x20;

bool team_battle() { return wram::u16(kModePlayed) & game_mode::TeamBattle; }
unsigned winner() { return wram::u16(wram::addr::Winner) & 3; }

// ---- the tally line ----

// CC:4B72
void draw_tally_pair(uint16_t vram, uint8_t tile) {
    core::Vram::seek(vram);
    core::Vram::write_word(wram::rom16(kTallyTiles + 2u * tile));
    core::Vram::write_word(wram::rom16(kTallyTiles + 2u * uint8_t(tile + 1)));
}

// CC:4BB8  $7F402A tells whether all four players hold a trophy.
bool all_have_trophies() {
    wram::u16(kAllHaveTrophies) = 0;
    for (unsigned player = 0; player < kPlayers; player++)
        if (!wram::u16(kTrophies + 2 * player)) return false;
    wram::u16(kAllHaveTrophies) = 1;
    return true;
}

// CC:4ACD
void draw_tally() {
    if (!all_have_trophies()) return;
    core::Vram::set_word_increment();
    for (const TallyPair &p : kTally) draw_tally_pair(p.vram, p.tile);
}

// ---- the screen ----

void open(Task t, bool team) {
    scene_screen::turn_off();
    scene::load_graphics(team ? kTeamGraphics : kGraphics);
    wram::u16(kScrollY) = kScrollTop;
    t.start(scene::kFadeIn);
    t.u16(Task::Wait) = kFrames;
    t.start(code::kWinner);
    t.start(code::kTrophies);
    if (team) wram::u16(kAllHaveTrophies) = 0;
    else draw_tally();
    for (const uint16_t c : code::kPanels) t.start(c);
    character_colours::set_names(character_colours::Of::Characters);
    character_colours::set_small_sprites(team ? character_colours::Of::Teams : character_colours::Of::Characters);
    t.go_on_at(code::kWait);
}

// Every fourth frame the backdrop scrolls a line.
void scroll_backdrop() {
    if (!(scene::frame_count() & 3)) wram::u16(kBackdropScroll) += 1;
}

void wait(Task t) {
    scroll_backdrop();
    if (scene::fading()) return;
    if (t.u16(Task::Wait) < kSkippableFrom && scene::confirmed()) t.u16(Task::Wait) = 1;
    if (!t.waited()) return;
    t.u16(Task::Wait) = kFadeFrames;
    t.start(scene::kFadeOut);
    sound::send_volume();
    t.go_on_at(code::kLeave);
}

// The winner's trophy is counted: the champion screen, or the next battle.
void leave(Task t) {
    scroll_backdrop();
    if (!t.waited()) return;
    const uint16_t count = uint16_t(wram::u16(kTrophies + 2 * winner()) + 1);
    wram::u16(kTrophies + 2 * winner()) = count;
    if (count < wram::u16(kTrophiesToWin)) return t.hand_over(scene::to::kStageRestart);
    scene_task::TaskList::clear();
    t.go_on_at(scene::to::kChampion);
}

// ---- the winner ----

// The table entry of the winner (a team battle: its team, 1 or 2).
uint16_t winner_entry() {
    return uint16_t((team_battle() ? (wram::u16(wram::addr::Winner) & 1) + 1 : winner()) << 1);
}

uint16_t from_table(uint32_t table) { return wram::rom16(table + winner_entry()); }

void winner_open(Task t) {
    const uint16_t trophies = wram::u16(kTrophies + 2 * winner());
    t.u16(Task::X) = uint16_t(from_table(kWinnerX) + ((trophies & 7) << 5));
    t.u16(Task::Wait) = from_table(kWinnerFrames);
    t.u16(Task::Y) = from_table(kWinnerY);
    t.u8(Task::Flags) = kLook;
    t.u16(scene::kPull) = kWinnerPull;
    t.u16(scene::kSpeed) = 0;
    t.show(kWinnerScript);
    t.go_on_at(code::kWinnerRise);
}

// One frame of its flight; true when its frames ran out.
bool fly(Task t) {
    if (!(scene::frame_count() & 1)) t.start(code::kSpark);
    scene::accelerate(t);
    const menu::TaskPosition position(t.record());
    position.move_y(t.u16(scene::kSpeed));
    position.move_x(kWinnerDrift);
    t.draw();
    return t.waited();
}

void rise(Task t) {
    if (!fly(t)) return;
    t.u16(scene::kPull) = kWinnerPull;
    t.u16(scene::kSpeed) = kWinnerFallSpeed;
    t.u16(Task::Wait) = kWinnerFallFrames;
    t.go_on_at(code::kWinnerFall);
}

void fall(Task t) {
    if (!fly(t)) return;
    t.show(kWinnerLandScript);
    sound::play(sound::Effect::CueRecordStart);
    t.go_on_at(code::kWinnerLanded);
}

// ---- the trophies ----

void trophies_open(Task t) {
    t.u8(Task::Flags) = kLook;
    t.show(kWinnerScript);
    t.go_on_at(team_battle() ? code::kTrophiesTeam : code::kTrophiesSingle);
}

// CC:5032  `count` trophies in a row from the record's x; once every player holds one ($7F402A) the first place
// is left out.
void draw_trophies(Task t, uint16_t count) {
    bool skip = wram::u16(kAllHaveTrophies);
    for (; count; count--) {
        if (!skip) scene_task::Animation(t.record()).draw_pieces();
        skip = false;
        t.u16(Task::X) += kTrophySpacing;
    }
}

void trophies_team(Task t) {
    for (unsigned team = 0; team < 2; team++) {
        // (the team rows keep the high bytes of the position)
        t.u8(Task::X) = uint8_t(kTrophiesX);
        t.u8(Task::Y) = uint8_t(kTeamRowY[team]);
        draw_trophies(t, wram::u16(kTrophies + 2 * team));
    }
}

void trophies_single(Task t) {
    for (unsigned player = 0; player < kPlayers; player++) {
        t.place(kTrophiesX, uint16_t(kSingleRowY + kSingleRowStep * player));
        draw_trophies(t, wram::u16(kTrophies + 2 * player));
    }
}

// ---- sparks and panels ----

// A spark beside the winner, a little off by the record it has.
void spark_open(Task t) {
    const uint16_t offset = uint16_t(((t.record() & 0xC0) >> 4) - 2);
    t.u16(Task::X) += offset;
    t.u16(Task::Y) += offset;
    t.u8(Task::Flags) = kLook;
    t.show(kSparkScript);
    t.go_on_at(code::kSparkRun1);
}

void spark_run1(Task t) { t.go_on_at(code::kSparkRun2); }
void spark_run2(Task t) { t.go_on_at(code::kSparkRun3); }
void spark_last(Task t) { if (t.draw()) t.end(); }

// A player's panel (a team battle: its team's, `team` unless it is the first); the winner's is raised.
constexpr uint8_t kNoTeam = 0xFF;
void panel_open(Task t, uint16_t x, uint8_t look, uint8_t player, uint8_t team) {
    t.place(x, kPanelY);
    t.u8(Task::Flags) = look;
    const unsigned mine = (team != kNoTeam && team_battle() ? team : player) & 3;
    if (mine == winner()) {
        t.show(kPanelWinnerScript);
        t.u16(Task::Y) += kPanelRaise;
    } else {
        t.show(kPanelScript);
    }
    t.go_on_at(code::kPanel);
}

void panel1(Task t) { panel_open(t, 0x38, 0x31, 0, kNoTeam); }
void panel2(Task t) { panel_open(t, 0x68, 0x33, 1, 0); }
void panel3(Task t) { panel_open(t, 0x98, 0x35, 2, 1); }
void panel4(Task t) { panel_open(t, 0xC8, 0x37, 3, 1); }

}  // namespace

extern "C" {
void Scenes_ResultsOpenTeam(void) { scene::run([](Task t) { open(t, true); }); }
void Scenes_ResultsOpen(void) { scene::run([](Task t) { open(t, false); }); }
void Scenes_ResultsTally(void) { scene::run([](Task) { draw_tally(); }); }
void Scenes_TallyPair(void) { scene::run([](Task) { draw_tally_pair(wram::u16(0x42), wram::u8(0x44)); }); }
void Scenes_CountAllTrophies(void) { scene::run([](Task) { all_have_trophies(); }); }
void Scenes_ResultsWait(void) { scene::run(wait); }
void Scenes_ResultsLeave(void) { scene::run(leave); }
void Scenes_WinnerOpen(void) { scene::run(winner_open); }
void Scenes_WinnerRise(void) { scene::run(rise); }
void Scenes_WinnerFall(void) { scene::run(fall); }
void Scenes_TrophiesOpen(void) { scene::run(trophies_open); }
void Scenes_TrophiesTeam(void) { scene::run(trophies_team); }
void Scenes_TrophiesSingle(void) { scene::run(trophies_single); }
void Scenes_TrophiesDraw(void) {
    scene::run([](Task t) { draw_trophies(t, wram::rom16(wram::ptr24(0x6A))); });
}
void Scenes_SparkOpen(void) { scene::run(spark_open); }
void Scenes_SparkRun1(void) { scene::run(spark_run1); }
void Scenes_SparkRun2(void) { scene::run(spark_run2); }
void Scenes_SparkLast(void) { scene::run(spark_last); }
void Scenes_Panel1(void) { scene::run(panel1); }
void Scenes_Panel2(void) { scene::run(panel2); }
void Scenes_Panel3(void) { scene::run(panel3); }
void Scenes_Panel4(void) { scene::run(panel4); }
}
