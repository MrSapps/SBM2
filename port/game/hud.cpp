// The heads-up display: see hud.hpp.
#include "hud.hpp"

#include <algorithm>

#include "core.hpp"
#include "dead_scratch.h"
#include "player.hpp"
#include "tiles.hpp"
#include "wram.hpp"

// The tables in the ROM that only this file reads.
namespace rom {
// The status bar's digits: the map word (tile in the low byte, attributes above) that shows a digit
// 0-9 (C5:D432; the original indexes it by the digit doubled in 16 bits, so a larger value reads on
// into the ROM).
inline uint16_t hud_digit(uint16_t digit) { return wram::rom16(0xC5D432u + uint16_t(digit * 2u)); }
}  // namespace rom

namespace hud {
namespace {

namespace addr = wram::addr;
namespace off = player::off;
using core::Vram;
using player::Player;

constexpr int kPlayers = 4;

// ---- where the HUD lives ----

// The status bar is the third layer's map, 32 cells to a row (core.cpp: kStatusBarVram).
constexpr uint16_t kBarVram = 0x5C00;
constexpr uint16_t kBarWidth = 32;
constexpr uint16_t cell(int row, int column) { return uint16_t(kBarVram + row * kBarWidth + column); }

// A map cell's attributes: the palette of the status bar's colours, in front of the sprites.
constexpr uint8_t kInFront = 0x20;
constexpr uint8_t palette(int n) { return uint8_t(kInFront | n << 2); }
constexpr uint8_t kText = palette(2);                  // digits, the clock, the plates: $28
constexpr uint8_t kPicturesOf12 = palette(0);          // the pictures of players 1 and 2 ...
constexpr uint8_t kPicturesOf34 = palette(1);          // ... and of 3 and 4 (each pair has its colours): $24

// The tiles (the layer's graphics are those of C9:0000, see Vram::upload_layer3_tiles).
constexpr uint8_t kBlankTile = 0x83;
constexpr uint8_t kZeroTile = 0x8F;                    // the tile hud_digit(0) gives
constexpr uint8_t kColonTile = 0x82;
constexpr uint8_t kInfinityTiles[2] = {0xC2, 0xC3};    // the clock of a game without a time limit
constexpr uint8_t kPauseTop = 0xE8, kPauseBottom = 0xF8;   // the word PAUSE: 8 tiles in two rows
constexpr int kPauseTiles = 8;
// The plate over the wins of a slot nobody plays: three rows of three tiles.
constexpr uint8_t kPlate[3][3] = {{0xCE, 0xDF, 0xCF}, {0xCC, 0xDE, 0xCD}, {0xDC, 0xDB, 0xDD}};

// A player's picture is two tiles wide, in three rows. The top row is a label (the same for each
// player); the face has the tiles of its player (two further each) in a row of its own.
constexpr uint8_t kEmptyLabel = 0xD4, kDeadLabel = 0xD0;
constexpr uint8_t kEmptyFace = 0x68, kDeadFace = 0x60;
constexpr uint8_t kFaceLowerRow = 0x10;                // the face's second row is this far on in the graphics
// The first column of each player's panel: the picture (2 cells), then the wins' box (3 cells) with the wins in its middle.
constexpr uint8_t kPanelColumn[kPlayers] = {3, 8, 19, 24};
constexpr int kBoxColumn = 2, kWinsColumn = 3;
constexpr int kTeamWinsColumn[2] = {9, 24};

// The cells the numbers go in: their boxes are in the frame the bar starts with (core.cpp: C3:3C99 for a
// stage, C3:3D59 for a battle, C3:3E19 for a team battle).
constexpr uint16_t kScoreCell = cell(1, 4);
constexpr int kScoreDigits = 5;
constexpr int kScoreEndZeros = 2;                      // the score counts hundreds: two more zeros
constexpr uint16_t kLivesCell = cell(1, 23), kBombsCell = cell(1, 27), kRangeCell = cell(1, 30);
constexpr uint16_t kStageClockCell = cell(1, 15), kBattleClockCell = cell(1, 14);
constexpr uint16_t kPauseTopCell = cell(12, 12), kPauseBottomCell = cell(13, 12);

constexpr uint8_t kMaxCounter = 9;                     // the counters show 9 for more

// ---- the game's state that it shows ----

constexpr uint32_t kClosing = 0x7E5E20;                // bit 15: the stage or battle is closing, the HUD and the clock stop
constexpr uint16_t kClosed = 0x8000;
constexpr uint32_t kPauseLatch = 0x7E5E36;
constexpr uint16_t kPaused = 0x0001;                   // its bit 0: the game is paused
constexpr uint32_t kClockSetting = 0x7E5C54;           // a stage: its minutes ($0A and more: no limit); a battle: the option
constexpr uint16_t kNoLimitInBattle = 4, kNoLimitInStage = 0x0A;
constexpr uint32_t kWins = 0x7E5E66;                   // a word per player: the battles it has won
constexpr uint32_t kScoreGlyphs = 0x7E5DFA;            // the score's five digits as map words (Score::update_glyphs)
constexpr uint32_t kClockGlyphs = 0x7E5E0A;            // the clock's minutes, tens and ones as map words
constexpr uint32_t kClockDigits = addr::TimerDigitVals;   // the same as plain digits
constexpr uint16_t kFramesPerSecond = 0x40;            // a second goes after this many frames and one more
constexpr uint16_t kLastSecond = 59;
constexpr uint8_t kBattleMinutes[3] = {1, 2, 3};       // the battle options 0-2; any other is five
constexpr uint8_t kLongBattleMinutes = 5;

// Player fields.
constexpr uint16_t kEmptySlot = 0x0002;                // off::Flags: nobody plays this slot (C0:1BDD sets the slot's state to $A800)
constexpr uint16_t kGone = 0x2800;                     // off::State: dying (player::state::Dying) and off the field ($2000)

Player player_at(int n) { return Player(uint16_t(addr::Player1 + n * 0x100)); }

uint16_t mode() { return wram::u16(addr::GameModeFlags); }
bool closing() { return wram::u16(kClosing) & kClosed; }

// ---- writing cells ----

void put(uint8_t tile, uint8_t attributes) { Vram::write_word(tile, attributes); }
// A digit's cell: the tile of the map word, in the text colours.
void put_digit(uint16_t glyph) { put(uint8_t(glyph), kText); }
void put_digit_at(uint16_t at, uint16_t glyph) {
    Vram::seek(at);
    put_digit(glyph);
}

// ---- the clock ----

bool clock_runs() {
    const uint16_t setting = wram::u16(kClockSetting);
    return mode() & game_mode::Battle ? setting != kNoLimitInBattle : setting < kNoLimitInStage;
}

// C1:1D17  A second less; at 0:00 the time is up.
void count_down() {
    const uint16_t seconds = uint16_t(wram::u16(addr::TimerSeconds) - 1);
    if (!(seconds & 0x8000)) {
        wram::u16(addr::TimerSeconds) = seconds;
    } else if (wram::u16(addr::TimerMinutes)) {
        --wram::u16(addr::TimerMinutes);
        wram::u16(addr::TimerSeconds) = kLastSecond;
    } else {
        wram::u16(addr::TimeNotUp) = 0;
    }
}

// C1:1C78 with the copy before it: the clock's digits and the map words that show them.
void show_clock_digits() {
    const Decimal seconds = split_decimal(wram::u16(addr::TimerSeconds));
    wram::u16(kClockDigits) = wram::u16(addr::TimerMinutes);
    wram::u16(kClockDigits + 2) = seconds.digit[3];
    wram::u16(kClockDigits + 4) = seconds.digit[4];
    for (int i = 0; i < 3; i++) wram::u16(kClockGlyphs + 2 * i) = rom::hud_digit(wram::u16(kClockDigits + 2 * i));
}

// The clock's four cells (m:ss), or the infinity sign between blanks.
void draw_clock(uint16_t at, bool unlimited) {
    Vram::seek(at);
    if (unlimited) {
        put(kBlankTile, kText);
        for (uint8_t tile : kInfinityTiles) put(tile, kText);
        put(kBlankTile, kText);
        return;
    }
    put_digit(wram::u16(kClockGlyphs));
    put(kColonTile, kText);
    put_digit(wram::u16(kClockGlyphs + 2));
    put_digit(wram::u16(kClockGlyphs + 4));
}

// ---- the pause text ----

// C1:07F1  The two rows of the word.
void show_pause_text() {
    Vram::seek(kPauseTopCell);
    for (int i = 0; i < kPauseTiles; i++) put(uint8_t(kPauseTop + i), kInFront);
    Vram::seek(kPauseBottomCell);
    for (int i = 0; i < kPauseTiles; i++) put(uint8_t(kPauseBottom + i), kInFront);
}

// C1:08B8  Blank cells in their place.
void clear_pause_text() {
    for (uint16_t at : {kPauseTopCell, kPauseBottomCell}) {
        Vram::seek(at);
        for (int i = 0; i < kPauseTiles; i++) put(0, 0);
    }
}

// ---- a battle's panels ----

// C1:1195D  The wins of each player, in the middle of its box.
void draw_wins() {
    for (int n = 0; n < kPlayers; n++)
        put_digit_at(cell(1, kPanelColumn[n] + kWinsColumn), rom::hud_digit(wram::u16(kWins + 2 * n) & 0xF));
}

// C1:116D2  A team battle shows the wins of the two teams.
void draw_team_wins() {
    if (closing() || Vram::sprite_tiles_pending()) return;
    for (int team = 0; team < 2; team++)
        put_digit_at(cell(1, kTeamWinsColumn[team]), rom::hud_digit(wram::u16(kWins + 2 * team) & 0xF));
}

// C1:118D6, 11741, 117C8, 1184F  A slot nobody plays has a plate over its box.
void draw_plate(int n) {
    if (!(player_at(n).u16(off::Flags) & kEmptySlot)) return;
    for (int row = 0; row < 3; row++) {
        Vram::seek(cell(row, kPanelColumn[n] + kBoxColumn));
        for (uint8_t tile : kPlate[row]) put(tile, kText);
    }
}

// A player's picture: a label above its face, two tiles on two rows.
void draw_picture(int n, uint8_t label, uint8_t face) {
    const uint8_t attributes = n < 2 ? kPicturesOf12 : kPicturesOf34;
    const uint8_t first = uint8_t(face + 2 * n);
    Vram::seek(cell(0, kPanelColumn[n]));
    put(label, kText);
    put(uint8_t(label + 1), kText);
    for (int row = 0; row < 2; row++) {
        Vram::seek(cell(1 + row, kPanelColumn[n]));
        const uint8_t tile = uint8_t(first + row * kFaceLowerRow);
        put(tile, attributes);
        put(uint8_t(tile + 1), attributes);
    }
}

// C1:115FF, 11386, 11459, 1152C  The picture of an empty slot, or of a player that is out.
void draw_portrait(int n) {
    const Player p = player_at(n);
    if (p.u16(off::Flags) & kEmptySlot)
        draw_picture(n, kEmptyLabel, kEmptyFace);
    else if ((p.u16(off::State) & kGone) == kGone)
        draw_picture(n, kDeadLabel, kDeadFace);
}

}  // namespace

Decimal split_decimal(uint16_t value) {
    static constexpr uint16_t kPlaces[4] = {10000, 1000, 100, 10};
    Decimal d = {};
    for (int place = 0; place < 4; place++) {
        // Subtract until the result goes negative as a 16-bit number (the original's test).
        while (true) {
            const uint16_t rest = uint16_t(value - kPlaces[place]);
            if (rest & 0x8000) break;
            value = rest;
            ++d.digit[place];
        }
    }
    d.digit[4] = value;
    return d;
}

void PauseText::draw() {
    if (wram::u16(kPauseLatch) & kPaused)
        show_pause_text();
    else
        clear_pause_text();
}

void Counters::draw() {
    const Player p1 = player_at(0);
    // The range is shown as one more than it is stored; lives as one less than the game counts.
    const uint16_t range = std::min<uint16_t>((p1.u8(off::Range) + 1) & 0xF, kMaxCounter);
    const uint16_t lives = wram::u16(addr::Lives);
    const uint16_t spare = lives ? std::min<uint16_t>(lives - 1, kMaxCounter) : 0;
    put_digit_at(kLivesCell, rom::hud_digit(spare & 0xF));
    put_digit_at(kRangeCell, rom::hud_digit(range));
    put_digit_at(kBombsCell, rom::hud_digit(p1.u8(off::MaxBombs) & 0xF));
}

void Score::update_glyphs() {
    const Decimal score = split_decimal(wram::u16(addr::ScoreHundreds));
    for (int i = 0; i < kScoreDigits; i++) wram::u16(kScoreGlyphs + 2 * i) = rom::hud_digit(score.digit[i]);
}

void Score::draw() {
    if (closing() || Vram::sprite_tiles_pending()) return;
    Counters::draw();
    Vram::seek(kScoreCell);
    bool started = false;   // a digit other than 0 was shown: from then on zeros are shown
    for (int i = 0; i < kScoreDigits; i++) {
        uint8_t tile = wram::u8(kScoreGlyphs + 2 * i);
        if (tile != kZeroTile)
            started = true;
        else if (!started)
            tile = kBlankTile;
        put(tile, kText);
    }
    for (int i = 0; i < kScoreEndZeros; i++) put(kZeroTile, kText);
}

void Clock::tick() {
    if (closing() || !clock_runs()) return;
    auto frames = wram::u16(addr::TimerFrames);
    if (frames != kFramesPerSecond) {
        ++frames;
        return;
    }
    frames = 0;
    count_down();
    show_clock_digits();
}

void Clock::show_battle_length() {
    const uint16_t option = wram::u16(kClockSetting);
    if (option == kNoLimitInBattle) return;
    const uint8_t minutes = option < 3 ? kBattleMinutes[option] : kLongBattleMinutes;
    wram::u16(kClockGlyphs) = rom::hud_digit(minutes);
    wram::u16(kClockGlyphs + 2) = rom::hud_digit(0);
    wram::u16(kClockGlyphs + 4) = rom::hud_digit(0);
}

void Clock::draw_in_battle() {
    if (closing()) return;
    draw_clock(kBattleClockCell, wram::u16(kClockSetting) == kNoLimitInBattle);
}

void Clock::draw_in_stage() {
    if (closing()) return;
    draw_clock(kStageClockCell, wram::u16(kClockSetting) == kNoLimitInStage);
}

void BattlePanels::draw() {
    if (mode() & game_mode::TeamBattle) return draw_team_wins();
    if (Vram::sprite_tiles_pending()) return;
    draw_wins();
    for (int n = 0; n < kPlayers; n++) draw_plate(n);
    for (int n = 0; n < kPlayers; n++) draw_portrait(n);
}

}  // namespace hud

// ---- hook adapters: the NMI and the stage loops call them and load their own registers next ----

namespace {
void finish() {
    SetM8(0);
    Ret_RTL();
}
void finish(DeadOwner scratch) {
    dead_scratch_poison(scratch);
    finish();
}
}  // namespace

extern "C" void Hud_PauseText(void) { hud::PauseText::draw(); finish(); }                       // C1:07F1
extern "C" void Hud_BattlePanels(void) { hud::BattlePanels::draw(); finish(DEAD_HUD_WORDS); }   // C1:1356
extern "C" void Hud_BattleClock(void) { hud::Clock::draw_in_battle(); finish(); }               // C1:1D41
extern "C" void Hud_StageClock(void) { hud::Clock::draw_in_stage(); finish(); }                 // C1:1D94
extern "C" void Hud_DrawScore(void) { hud::Score::draw(); finish(DEAD_HUD_WORDS); }             // C1:1AAE
extern "C" void Hud_UpdateScore(void) { hud::Score::update_glyphs(); finish(DEAD_HUD_SPLIT); }  // C1:1BA3
extern "C" void Hud_ClockTick(void) { hud::Clock::tick(); finish(DEAD_HUD_SPLIT); }             // C1:1C1A
// C1:19EE  The battle's start (C0:0D55) goes on with what the routine leaves in A, X and the flags: X is
// the minutes' map word, A the last one it stored (a battle without a limit: the setting itself, equal to
// what it was compared with).
extern "C" void Hud_ShowBattleLength(void) {
    const bool unlimited = wram::u16(hud::kClockSetting) == hud::kNoLimitInBattle;
    hud::Clock::show_battle_length();
    Cpu *c = g_cpu;
    c->a = wram::u16(unlimited ? hud::kClockSetting : hud::kClockGlyphs + 2);
    if (!unlimited) c->x = wram::u16(hud::kClockGlyphs);
    SetNZ16(c->a);
    SetFlag(FZ, unlimited);
    SetFlag(FC, 1);
    finish();
}
