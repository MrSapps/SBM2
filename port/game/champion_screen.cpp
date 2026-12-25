// The champion screen (CC:5213-5A60). The player (or team) that has won the match is shown: a banner spelt out a
// column a frame, confetti, and the four bombers cheering or sulking (champion_crowd.cpp). Then the lottery
// (CC:5B0E, when $7E5C5C is set) or the battle menu (CC:1D6E) follows.
//   CC:5213 open    CC:537E play (the backdrop's script)    CC:53CC show (the banner)    CC:5420 leave
#include "champion_screen.hpp"

#include "character_colours.hpp"
#include "core.hpp"
#include "menu.hpp"
#include "scene.hpp"
#include "scene_codes.hpp"
#include "scene_graphics.hpp"
#include "scene_screen.hpp"
#include "sound.hpp"

namespace {

using scene::Task;
using namespace champion;

constexpr uint32_t kSongs = 0xC3A2F7;
constexpr uint8_t kTune = 1;
constexpr uint32_t kBanks = 0xCC7012, kMap = 0xC4AAB3, kPalettes = 0xCC6FE2, kBlocks = 0xCC6FD2;
constexpr uint32_t kLayerScrollX = 0x7F4022, kBackdropScroll = 0x7F4026;
constexpr uint16_t kScroll = 8, kConfettiPerBatch = 12;
constexpr uint32_t kWinner = 0x7E5C3E, kLotteryWon = 0x7E5C5C;
constexpr uint16_t kShowFrames = 0x01C0, kScriptEnd = 0x0FFC, kFadeFrames = 0x20;
constexpr uint16_t kScript = 0x5661;   // the backdrop's script, in the CC bank

// What the screen's task keeps: its frames (+$22) and the progress of the script and of the banner.
constexpr uint16_t kFrames = 0x22, kScriptPointer = 0x10, kBank = 0x12;
constexpr uint16_t kWait = 0x30, kStep = 0x32, kColumn = 0x34, kRow = 0x36;

// ---- the banner ----

// A column of the banner is eight tiles; the first five columns are blank, then come 17 of letters.
constexpr uint32_t kBlank = 0xCC5557, kLetters = 0xCAE6F4, kLetterTiles = 0xCAE8F4;
constexpr uint16_t kBlankColumns = 5, kColumns = 17, kBannerVram = 0x4000, kRowStep = 0x10, kRows = 0x80;
constexpr uint16_t kPaletteBits = 0x1C00, kPaletteShift = 10;
constexpr uint16_t kStepDone = 0xFFFF;

uint16_t letter_tile(uint8_t letter) {
    const uint16_t tile = wram::rom16(kLetterTiles + 2u * letter) & ~kPaletteBits;
    return uint16_t(tile | (((wram::u8(kWinner) & 3) + 1) << kPaletteShift));
}

// CC:5466  A column of the banner every second call.
void banner_step(Task t) {
    if (t.u16(kWait)) {
        t.u16(kWait) -= 1;
        return;
    }
    t.u16(kWait) = 1;
    const uint16_t column = t.u16(kColumn);
    for (uint16_t row = 0; row < kRows; row += kRowStep) {
        uint8_t letter;
        if (t.u16(kStep) < kBlankColumns) {
            letter = wram::rom8(kBlank + t.u16(kStep));
        } else {
            t.u16(kStep) = kStepDone;
            letter = wram::rom8(kLetters + uint16_t(row + column));
        }
        core::Vram::seek(uint16_t((row << 1) + column + kBannerVram));
        core::Vram::write_word(letter_tile(letter));
    }
    t.u16(kRow) = 0;
    if (++t.u16(kStep) != 0) return;
    if (++t.u16(kColumn) < kColumns) return;
    t.u16(kWait) = kStepDone;
    t.u16(kColumn) = 0;
}

// ---- the backdrop's script ----

// CC:55F4  Two copies of `bytes` to VRAM: from `source` to the word address `vram`, and from 512 bytes on to the
// row after it.
void copy_tile_rows(uint32_t source, uint16_t vram, uint16_t bytes) {
    constexpr uint16_t kRowWords = 0x100, kRowBytes = 0x200;
    core::Vram::copy_for_scene({vram, source, bytes});
    const uint32_t second = (source & 0xFF0000) | uint16_t(source + kRowBytes);   // (stays in the bank)
    core::Vram::copy_for_scene({uint16_t(vram + kRowWords), second, bytes});
}

// The script's entries are three bytes: a word and a kind. Kind 0 waits that many frames, kind 1 starts it again,
// any other is the bank of a copy's entry (a source, and the VRAM address).
constexpr uint8_t kWaitKind = 0, kRestartKind = 1;
constexpr uint16_t kCopyBytes = 0x40;
constexpr uint16_t kEntrySize = 3;

// CC:556B  One frame of it.
void script_step(Task t) {
    while (!t.u16(kStep)) {
        const uint32_t at = uint32_t(t.u8(kBank)) << 16 | uint16_t(t.u16(kScriptPointer) + t.u16(kWait));
        const uint16_t word = wram::rom16(at);
        const uint8_t kind = wram::rom8(at + 2);
        if (kind == kWaitKind) {
            t.u16(kStep) = word;
            break;
        }
        if (kind == kRestartKind) {
            t.u16(kWait) = 0;
            t.u16(kStep) = 0;
            continue;
        }
        const uint32_t entry = uint32_t(kind) << 16 | word;
        copy_tile_rows(wram::rom24(entry), wram::rom16(entry + 3), kCopyBytes);
        break;
    }
    if (t.u16(kStep) && --t.u16(kStep)) return;
    t.u16(kWait) += kEntrySize;
}

// ---- the screen ----

void start_confetti(Task t) {
    t.u16(Task::Wait) = kConfettiPerBatch;
    do t.start(code::kConfetti); while (!t.waited());
}

void open(Task t) {
    scene::play_music(kSongs, kTune);
    sound::send_fade();
    scene_screen::turn_off();
    scene::load_banks(kBanks);
    scene_graphics::Loader::unpack_runs(kMap);
    scene::load_palettes(kPalettes);
    menu::TileBlocks::draw_list_coloured(kBlocks);
    scene_graphics::Loader::clear_scroll();
    wram::u16(kLayerScrollX) = kScroll;
    wram::u16(kBackdropScroll) = kScroll;
    character_colours::set_backgrounds();
    character_colours::set_large_sprites(character_colours::Of::Characters);
    start_confetti(t);
    for (const uint16_t c : code::kBomberRuns) t.start(c);
    t.start(code::kCheer);
    start_confetti(t);
    t.start(scene::kFadeIn);
    t.u16(kFrames) = kShowFrames;
    t.set_pointer(kScriptPointer, 0xCC0000u | kScript);
    t.u16(kWait) = 0;
    t.u16(kStep) = 0;
    t.go_on_at(code::kPlay);
}

void fade_out(Task t) {
    t.u16(kFrames) = kFadeFrames;
    t.start(scene::kFadeOut);
    sound::send_volume();
    t.go_on_at(code::kLeave);
}

void play(Task t) {
    if (scene::fading()) return;
    if (scene::confirmed()) return fade_out(t);
    script_step(t);
    if (t.u16(kStep) != kScriptEnd) return;
    t.u16(kWait) = 1;
    t.u16(kStep) = 0;
    t.u16(kColumn) = 0;
    t.go_on_at(code::kShow);
}

void show(Task t) {
    if (scene::confirmed()) t.u16(kFrames) = 1;
    banner_step(t);
    if (t.waited(kFrames)) fade_out(t);
}

void leave(Task t) {
    if (!t.waited(kFrames)) return;
    const bool lottery = wram::u16(kLotteryWon);
    scene_task::TaskList::clear();
    if (lottery) return t.go_on_at(scene::to::kLottery);
    scene_graphics::Loader::write_registers();
    t.go_on_at(scene::to::kBattleMenu);
}

}  // namespace

extern "C" {
void Scenes_ChampionOpen(void) { scene::run(open); }
void Scenes_ChampionPlay(void) { scene::run(play); }
void Scenes_ChampionShow(void) { scene::run(show); }
void Scenes_ChampionLeave(void) { scene::run(leave); }
void Scenes_BannerStep(void) { scene::run(banner_step); }
void Scenes_BackdropScriptStep(void) { scene::run(script_step); }
void Scenes_CopyTileRows(void) {
    scene::run([](Task) { copy_tile_rows(wram::ptr24(0x6A), wram::u16(0x42), wram::u16(0x44)); });
}
}
