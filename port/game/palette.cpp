// The colours: see palette.hpp.
#include "palette.hpp"

#include "dead_scratch.h"
#include "player.hpp"
#include "tiles.hpp"
#include "wram.hpp"

namespace core {
namespace {

namespace addr = wram::addr;

constexpr uint32_t kColours = 0x7E2420;
constexpr uint16_t kColoursPerRow = 16, kRowBytes = 32, kRows = 16;
constexpr int kPlayers = 4;

// Which rows hold what.
constexpr int kTextRow = 0, kPanelRow = 1, kStageRow = 2, kLevel7Row = 4, kStatusRow = 5, kBattleStageRow = 6;
constexpr int kPlayerRow = 8, kStageSpriteRow = 12, kWorldSpriteRow = 13;

// ROM colours. The tables hold 16-bit addresses in bank $C1.
constexpr uint32_t kBank = 0xC10000;
constexpr uint32_t kTextColours = 0xC1DCBE, kStatusColours = 0xC1E05C;
constexpr uint32_t kGoldenPanel = 0xC1DD3C, kGoldenPlayer = 0xC1DCFC, kGoldenSick = 0xC1DD1C;
constexpr uint32_t kCharacterPanels = 0xC1D78E, kCharacters = 0xC1D7B0, kSickCharacters = 0xC1D7DA;
constexpr uint32_t kTeamPlayers = 0xC1D7D2;             // by player
constexpr uint32_t kCharacterMarks = 0xC1DCDE;          // one colour a character
constexpr uint32_t kBattleStages = 0xC1D7FA, kBattleSprites = 0xC1D812;   // by stage
constexpr uint32_t kWorlds = 0xC1D82A;                  // by world: a table by level
constexpr uint32_t kWorldSprites = 0xC1DF5C, kWorldSpriteRows = 0xC1DF9C;   // (the second: a row a world)
constexpr uint32_t kLevel7Rows = 0xC1DA86;              // by world, 24-bit addresses
constexpr uint32_t kLightsOutColours = 0xC1D8C6, kLightsOnColours = 0xC1D9A6;   // seven rows
constexpr int kLightRow = 1, kLightRows = 7;
constexpr uint32_t kLightColours = 0x7E5E2C;            // which are in place
constexpr uint16_t kLightIsOn = 0x0001, kLightIsOff = 0x0002;

constexpr uint16_t kTeamBattle = 0x2000;                // GameModeFlags
constexpr uint16_t kLevel7 = 6;                         // the level that has colours of its own
constexpr uint16_t kLightSwitchStage = 0x05;            // world 0, level 6: no game reaches it
constexpr uint32_t kInitSwitchFlag = 0xC12609;

constexpr uint32_t kCharacterOf = 0x7E5C44;             // a word a player: the character it plays
constexpr uint16_t kGoldenBomber = 0x0100;              // player flag: won the last battle

// The colours that blink (animate).
constexpr uint32_t kBlinkState = 0x7E5C60;              // bit 4 the exit, bit 3 - n player n, bit 11 - n below
constexpr uint32_t kExitBlinkWait = 0x7E5C62, kSickBlinkWait = 0x7E5C64;   // frames left (a word a player)
constexpr uint16_t kExitLit = 0x0010, kLooksSick = 0x0008;
constexpr uint16_t kLooksHealthy = 0x0800;              // a healthy player's own colours are in place
constexpr int kExitColour = 0x5F;
constexpr uint16_t kExitBright = 0x7D83, kExitDark = 0x00BF;
constexpr uint16_t kExitBlinkFrames = 1, kSickBlinkFrames = 3;

// PPU / DMA registers (written through the data bank).
constexpr uint16_t kColourAddress = 0x2121, kColourData = 0x2122, kDmaStart = 0x420B, kDmaChannel5 = 0x4350;

void reg(uint16_t r, uint8_t v) { WriteLong8(uint32_t(g_cpu->db) << 16 | r, v); }

wram::Ref<uint16_t> colour(int index) { return wram::u16(kColours + index * 2u); }

void copy_rows(int row, uint32_t source, int rows = 1) {
    for (int i = 0; i < rows * kColoursPerRow; i++) colour(row * kColoursPerRow + i) = wram::rom16(source + i * 2u);
}

// Entry `index` of a table of addresses in bank $C1.
uint32_t entry(uint32_t table, uint16_t index) { return kBank | wram::rom16(table + index * 2u); }

bool in_battle() { return wram::u16(addr::GameModeFlags) & game_mode::Battle; }
bool in_team_battle() { return wram::u16(addr::GameModeFlags) & kTeamBattle; }
uint16_t stage() { return wram::u16(addr::CurrentStage); }
uint16_t world() { return (stage() & 0xF0) >> 4; }
uint16_t level() { return stage() & 0x0F; }

player::Player player_at(int n) { return player::Player(uint16_t(addr::Player1 + n * 0x100)); }
uint16_t character_of(int n) { return wram::u16(kCharacterOf + n * 2u); }
bool is_golden(int n) { return player_at(n).u16(player::off::Flags) & kGoldenBomber; }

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
    CallLong(kInitSwitchFlag);
    if (!(wram::u16(addr::SwitchState) & 0x8000)) copy_rows(kLightRow, kLightsOutColours, kLightRows);
}

// C0:062C  The exit's colour changes every other time.
void blink_exit() {
    if (wram::u16(kExitBlinkWait)) {
        --wram::u16(kExitBlinkWait);
        return;
    }
    wram::u16(kExitBlinkWait) = kExitBlinkFrames;
    wram::u16(kBlinkState) ^= kExitLit;
    colour(kExitColour) = wram::u16(kBlinkState) & kExitLit ? kExitBright : kExitDark;
}

// C0:06B7 / 076B / 081D / 08CF  A player with a disease blinks; a healthy one gets its own colours back once.
void animate_player(int n) {
    auto state = wram::u16(kBlinkState);
    auto wait = wram::u16(kSickBlinkWait + n * 2u);
    const uint16_t looks_healthy = kLooksHealthy >> n, looks_sick = kLooksSick >> n;

    if (player_at(n).u8(player::off::Kind) == 0) {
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

void Palette::upload() {
    constexpr uint16_t kBytes = kRows * kRowBytes;
    constexpr uint8_t kToOneRegister = 0x00, kColourPort = 0x22, kChannel5 = 0x20;
    reg(kColourAddress, 0);
    reg(kDmaChannel5 + 0, kToOneRegister);
    reg(kDmaChannel5 + 1, kColourPort);
    reg(kDmaChannel5 + 2, uint8_t(kColours));
    reg(kDmaChannel5 + 3, uint8_t(kColours >> 8));
    reg(kDmaChannel5 + 4, uint8_t(kColours >> 16));
    reg(kDmaChannel5 + 5, uint8_t(kBytes));
    reg(kDmaChannel5 + 6, uint8_t(kBytes >> 8));
    reg(kDmaStart, kChannel5);
}

void Palette::clear_screen_colours() {
    reg(kColourAddress, 0);
    for (int i = 0; i < kRows * kRowBytes; i++) reg(kColourData, 0);
}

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
    if (!(wram::u16(addr::NmiFrames) & 1)) return;
    blink_exit();
    const int players = in_battle() ? kPlayers : 1;
    for (int n = 0; n < players; n++) animate_player(n);
}

void Palette::set_light(bool on) {
    const uint16_t wanted = on ? kLightIsOn : kLightIsOff;
    if (wram::u16(kLightColours) & wanted) return;
    wram::u16(kLightColours) = wanted;
    copy_rows(kLightRow, on ? kLightsOnColours : kLightsOutColours, kLightRows);
}

}  // namespace core

// ---- hook adapters. The callers of the last three are the stage loops, which load their own
// registers next (rows with IGN_*); all leave a 16-bit accumulator. ----

extern "C" void Core_PaletteUpload(void) {   // C0:0F2C: A low = the channel's bit
    core::Palette::upload();
    SetM8(0);
    g_cpu->a = (g_cpu->a & 0xFF00) | 0x20;
    SetNZ8(0x20);
    Ret_RTL();
}

extern "C" void Core_PaletteClear(void) {   // C0:1582
    core::Palette::clear_screen_colours();
    SetM8(0);
    Ret_RTL();
}

extern "C" void Core_PaletteLoadStage(void) {   // C0:1446
    core::Palette::load_stage();
    dead_scratch_poison(DEAD_PALETTE);
    SetM8(0);
    Ret_RTL();
}

extern "C" void Core_PaletteAnimate(void) {   // C0:0617
    core::Palette::animate();
    dead_scratch_poison(DEAD_PALETTE);
    SetM8(0);
    Ret_RTL();
}
