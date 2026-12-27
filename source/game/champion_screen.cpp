// The champion screen. The player (or team) that has won the match is shown: a banner spelt out a column a frame,
// confetti, and the four bombers cheering or sulking (champion_crowd.cpp). Then the lottery follows, when the match
// is played with it, or the battle menu.
#include "champion_screen.hpp"

#include "character_colours.hpp"
#include "tile_memory.hpp"
#include "menu.hpp"
#include "scene.hpp"
#include "screens.hpp"
#include "scene_graphics.hpp"
#include "screen.hpp"
#include "scene_screen.hpp"
#include "sound.hpp"
#include "state.hpp"
#include "scene_tasks.hpp"
#include "data.hpp"

namespace {

using scene::Task;

void play(Task t), show_banner(Task t), leave(Task t);

constexpr sound::Music kSongs = sound::Music::Prizes;
constexpr int kTune = 0;
constexpr data::Ref kBanks = data::Name::ChampionBanks, kMap = data::Name::ChampionMap, kPalettes = data::Name::ChampionPalettes, kBlocks = data::Name::ChampionBlocks;
constexpr uint16_t kScroll = 8, kConfettiPerBatch = 12;
constexpr uint16_t kShowFrames = 0x01C0, kScriptEnd = 0x0FFC, kFadeFrames = 0x20;
constexpr data::Ref kScript = data::Name::ChampionScript;                 // the backdrop's

// What the screen's task keeps: where the backdrop's script is and the frames it waits; then the next column of
// the banner.
struct Progress {
    uint16_t script_at, script_wait;
    uint16_t banner_wait, blank_columns, column;
};
Progress &own(Task t) { return t.own<Progress>(); }

// ---- the banner ----

// A column of the banner is eight tiles; the first five columns are blank, then come 17 of letters.
constexpr data::Ref kBlank = data::Name::ChampionBlank, kLetters = data::Name::ChampionLetters, kLetterTiles = data::Name::ChampionLetterTiles;
constexpr uint16_t kBlankColumns = 5, kColumns = 17, kBannerPlace = 0x4000, kRowStep = 0x10, kRows = 0x80;
constexpr uint16_t kPaletteBits = 0x1C00, kPaletteShift = 10;
constexpr uint16_t kBannerDone = 0xFFFF;               // as its wait: longer than the screen is there

uint16_t letter_tile(uint8_t letter) {
    const uint16_t tile = data::word(kLetterTiles + 2u * letter) & ~kPaletteBits;
    return uint16_t(tile | (((g_state->battle.winner & 3) + 1) << kPaletteShift));
}

// A column of the banner every second call.
void banner_step(Task t) {
    Progress &p = own(t);
    if (p.banner_wait) {
        --p.banner_wait;
        return;
    }
    p.banner_wait = 1;
    const bool blank = p.blank_columns < kBlankColumns;
    for (uint16_t row = 0; row < kRows; row += kRowStep) {
        const uint8_t letter = data::byte(blank ? kBlank + p.blank_columns : kLetters + uint16_t(row + p.column));
        core::TileMemory::seek(uint16_t((row << 1) + p.column + kBannerPlace));
        core::TileMemory::put(letter_tile(letter));
    }
    if (blank) ++p.blank_columns;
    else p.blank_columns = 0;
    if (blank || ++p.column < kColumns) return;
    p.banner_wait = kBannerDone;
    p.column = 0;
}

// ---- the backdrop's script ----

// Four tiles of the scene's, two and two below them.
void copy_picture(int tile, uint16_t to) {
    constexpr int kNextRow = 16, kWords = 2 * GraphicsState::kTileWords;
    const uint16_t *const tiles = g_state->graphics.scene_tiles + tile * GraphicsState::kTileWords;
    core::TileMemory::copy(to, tiles, kWords);
    core::TileMemory::copy(to + kNextRow * GraphicsState::kTileWords, tiles + kNextRow * GraphicsState::kTileWords, kWords);
}

// The script's entries are three bytes: a word and a kind. Kind 0 waits that many frames, kind 1 starts it again,
// any other is the high byte of the source address of a copy's entry (where the original had the tiles, and where they go).
constexpr uint8_t kWaitKind = 0, kRestartKind = 1;
constexpr uint16_t kFirstTile = 0x2000, kTileBytes = 0x20;
constexpr uint16_t kEntrySize = 3;

// One frame of it.
void script_step(Task t) {
    Progress &p = own(t);
    while (!p.script_wait) {
        const uint32_t at = kScript + p.script_at;
        const uint16_t word = data::word(at);
        const uint8_t kind = data::byte(at + 2);
        if (kind == kWaitKind) {
            p.script_wait = word;
            break;
        }
        if (kind == kRestartKind) {
            p.script_at = 0;
            continue;
        }
        const uint32_t entry = uint32_t(kind) << 16 | word;
        copy_picture((data::word(entry) - kFirstTile) / kTileBytes, data::word(entry + 3));
        break;
    }
    if (p.script_wait && --p.script_wait) return;
    p.script_at += kEntrySize;
}

// ---- the screen ----

void start_confetti(Task t) {
    for (unsigned n = 0; n < kConfettiPerBatch; n++) t.start(champion::confetti);
}

void open(Task t) {
    scene::play_music(kSongs, kTune);
    sound::stop_effects();
    scene_screen::turn_off();
    scene::load_banks(kBanks);
    scene_graphics::Loader::unpack_runs(kMap);
    scene::load_palettes(kPalettes);
    menu::TileBlocks::draw_list_coloured(kBlocks);
    scene_graphics::Loader::clear_scroll();
    g_state->scene.scroll1_x = kScroll;
    g_state->scene.scroll2_x = kScroll;
    character_colours::set_backgrounds();
    character_colours::set_large_sprites(character_colours::Of::Characters);
    start_confetti(t);
    for (const Task::State bomber : {champion::bomber<0>, champion::bomber<1>, champion::bomber<2>, champion::bomber<3>})
        t.start(bomber);
    t.start(champion::cheer);
    start_confetti(t);
    t.start(scene::fade_in);
    t->wait = kShowFrames;
    own(t) = {};
    t.go_on(play);
}

void go_dark(Task t) {
    t->wait = kFadeFrames;
    t.start(scene::fade_out);
    sound::fade_out_music();
    t.go_on(leave);
}

void play(Task t) {
    if (scene::fading()) return;
    if (scene::confirmed()) return go_dark(t);
    script_step(t);
    if (own(t).script_wait != kScriptEnd) return;
    own(t).banner_wait = 1;
    t.go_on(show_banner);
}

void show_banner(Task t) {
    if (scene::confirmed()) t->wait = 1;
    banner_step(t);
    if (t.waited()) go_dark(t);
}

void leave(Task t) {
    if (!t.waited()) return;
    const bool lottery = g_state->battle.options.golden_bomber;
    scene_task::TaskList::clear();
    if (lottery) return t.go_on(screens::lottery);
    core::Screen::set_up_scene();
    t.go_on(screens::battle_menu);
}

}  // namespace

void screens::champion(Task t) { open(t); }
