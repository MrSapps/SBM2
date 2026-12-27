// The heads-up display: see hud.hpp.
#include "hud.hpp"

#include <algorithm>

#include "tile_memory.hpp"
#include "player.hpp"
#include "tiles.hpp"
#include "wram.hpp"
#include "shared_constants.hpp"
#include "data.hpp"

// The tables in the ROM that only this file reads.
namespace rom {
// The status bar's digits: the tile that shows each.
inline uint8_t hud_digit(uint16_t digit) { return wram::rom8(data::at(data::Name::HudDigits) + uint16_t(digit * 2u)); }
}  // namespace rom

namespace hud {
namespace {

using core::TileMemory;
using player::Player;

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

// The tiles (the layer's graphics are those of C9:0000, see TileMemory::load_layer3_tiles).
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

constexpr uint16_t kClosed = 0x8000;
constexpr uint16_t kPaused = 0x0001;                   // its bit 0: the game is paused
constexpr uint16_t kNoLimitInBattle = 4, kNoLimitInStage = 0x0A;
constexpr uint16_t kFramesPerSecond = 0x40;            // a second goes after this many frames and one more
constexpr uint16_t kLastSecond = 59;
constexpr uint8_t kBattleMinutes[3] = {1, 2, 3};       // the battle options 0-2; any other is five
constexpr uint8_t kLongBattleMinutes = 5;

// Player fields.
constexpr uint16_t kEmptySlot = 0x0002;                // ObjectRecord::flags: nobody plays this slot (C0:1BDD sets the slot's state to $A800)
constexpr uint16_t kGone = 0x2800;                     // ObjectRecord::state: dying (player::state::Dying) and off the field ($2000)

Player player_at(int n) { return Player::numbered(uint8_t(n)); }

uint16_t mode() { return g_state->mode.flags; }
bool closing() { return g_state->stage.over & kClosed; }

// ---- writing cells ----

void put(uint8_t tile, uint8_t attributes) { TileMemory::put(tile, attributes); }
void put_digit_at(uint16_t at, uint8_t tile) {
    TileMemory::seek(at);
    put(tile, kText);
}

// ---- the clock ----

bool clock_runs() {
    const uint16_t setting = g_state->battle.options.time_limit;
    return mode() & game_mode::Battle ? setting != kNoLimitInBattle : setting < kNoLimitInStage;
}

// C1:1D17  A second less; at 0:00 the time is up.
void count_down() {
    const uint16_t seconds = uint16_t(g_state->clock.seconds - 1);
    if (!(seconds & 0x8000)) {
        g_state->clock.seconds = seconds;
    } else if (g_state->clock.minutes) {
        --g_state->clock.minutes;
        g_state->clock.seconds = kLastSecond;
    } else {
        g_state->clock.runs = 0;
    }
}

// The clock's digits and the tiles that show them.
void show_clock_digits() {
    const Decimal seconds = split_decimal(g_state->clock.seconds);
    g_state->clock.minute_digit = g_state->clock.minutes;
    g_state->clock.ten_digit = seconds.digit[3];
    g_state->clock.second_digit = seconds.digit[4];
    uint8_t *tile = g_state->hud.clock;
    for (uint16_t digit : {g_state->clock.minute_digit, g_state->clock.ten_digit, g_state->clock.second_digit})
        *tile++ = rom::hud_digit(digit);
}

// The clock's four cells (m:ss), or the infinity sign between blanks.
void draw_clock(uint16_t at, bool unlimited) {
    TileMemory::seek(at);
    if (unlimited) {
        put(kBlankTile, kText);
        for (uint8_t tile : kInfinityTiles) put(tile, kText);
        put(kBlankTile, kText);
        return;
    }
    const uint8_t(&digits)[3] = g_state->hud.clock;
    for (uint8_t tile : {digits[0], kColonTile, digits[1], digits[2]}) put(tile, kText);
}

// ---- the pause text ----

// C1:07F1  The two rows of the word.
void show_pause_text() {
    TileMemory::seek(kPauseTopCell);
    for (int i = 0; i < kPauseTiles; i++) put(uint8_t(kPauseTop + i), kInFront);
    TileMemory::seek(kPauseBottomCell);
    for (int i = 0; i < kPauseTiles; i++) put(uint8_t(kPauseBottom + i), kInFront);
}

// C1:08B8  Blank cells in their place.
void clear_pause_text() {
    for (uint16_t at : {kPauseTopCell, kPauseBottomCell}) {
        TileMemory::seek(at);
        for (int i = 0; i < kPauseTiles; i++) put(0, 0);
    }
}

// ---- a battle's panels ----

// C1:1195D  The wins of each player, in the middle of its box.
void draw_wins() {
    for (int n = 0; n < kPlayers; n++)
        put_digit_at(cell(1, kPanelColumn[n] + kWinsColumn), rom::hud_digit(g_state->battle.wins[n] & 0xF));
}

// C1:116D2  A team battle shows the wins of the two teams.
void draw_team_wins() {
    if (closing() || TileMemory::sprite_tiles_pending()) return;
    for (int team = 0; team < 2; team++)
        put_digit_at(cell(1, kTeamWinsColumn[team]), rom::hud_digit(g_state->battle.wins[team] & 0xF));
}

// C1:118D6, 11741, 117C8, 1184F  A slot nobody plays has a plate over its box.
void draw_plate(int n) {
    if (!(player_at(n)->flags & kEmptySlot)) return;
    for (int row = 0; row < 3; row++) {
        TileMemory::seek(cell(row, kPanelColumn[n] + kBoxColumn));
        for (uint8_t tile : kPlate[row]) put(tile, kText);
    }
}

// A player's picture: a label above its face, two tiles on two rows.
void draw_picture(int n, uint8_t label, uint8_t face) {
    const uint8_t attributes = n < 2 ? kPicturesOf12 : kPicturesOf34;
    const uint8_t first = uint8_t(face + 2 * n);
    TileMemory::seek(cell(0, kPanelColumn[n]));
    put(label, kText);
    put(uint8_t(label + 1), kText);
    for (int row = 0; row < 2; row++) {
        TileMemory::seek(cell(1 + row, kPanelColumn[n]));
        const uint8_t tile = uint8_t(first + row * kFaceLowerRow);
        put(tile, attributes);
        put(uint8_t(tile + 1), attributes);
    }
}

// C1:115FF, 11386, 11459, 1152C  The picture of an empty slot, or of a player that is out.
void draw_portrait(int n) {
    const Player p = player_at(n);
    if (p->flags & kEmptySlot)
        draw_picture(n, kEmptyLabel, kEmptyFace);
    else if ((p->state & kGone) == kGone)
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
    if (g_state->pause.latch & kPaused)
        show_pause_text();
    else
        clear_pause_text();
}

void Counters::draw() {
    const Player p1 = player_at(0);
    // The range is shown as one more than it is stored; lives as one less than the game counts.
    const uint16_t range = std::min<uint16_t>((p1->kit.range + 1) & 0xF, kMaxCounter);
    const uint16_t lives = g_state->mode.lives;
    const uint16_t spare = lives ? std::min<uint16_t>(lives - 1, kMaxCounter) : 0;
    put_digit_at(kLivesCell, rom::hud_digit(spare & 0xF));
    put_digit_at(kRangeCell, rom::hud_digit(range));
    put_digit_at(kBombsCell, rom::hud_digit(p1->kit.bombs & 0xF));
}

void Score::update_glyphs() {
    const Decimal score = split_decimal(g_state->player.score_hundreds);
    for (int i = 0; i < kScoreDigits; i++) g_state->hud.score[i] = rom::hud_digit(score.digit[i]);
}

void Score::draw() {
    if (closing() || TileMemory::sprite_tiles_pending()) return;
    Counters::draw();
    TileMemory::seek(kScoreCell);
    bool started = false;   // a digit other than 0 was shown: from then on zeros are shown
    for (int i = 0; i < kScoreDigits; i++) {
        uint8_t tile = g_state->hud.score[i];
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
    auto &frames = g_state->clock.frames;
    if (frames != kFramesPerSecond) {
        ++frames;
        return;
    }
    frames = 0;
    count_down();
    show_clock_digits();
}

void Clock::show_minutes(uint16_t minutes) {
    uint8_t(&tiles)[3] = g_state->hud.clock;
    tiles[0] = rom::hud_digit(minutes);
    tiles[1] = tiles[2] = kZeroTile;
}

void Clock::show_battle_length() {
    const uint16_t option = g_state->battle.options.time_limit;
    if (option == kNoLimitInBattle) return;
    show_minutes(option < 3 ? kBattleMinutes[option] : kLongBattleMinutes);
}

void Clock::draw_in_battle() {
    if (closing()) return;
    draw_clock(kBattleClockCell, g_state->battle.options.time_limit == kNoLimitInBattle);
}

void Clock::draw_in_stage() {
    if (closing()) return;
    draw_clock(kStageClockCell, g_state->battle.options.time_limit == kNoLimitInStage);
}

void BattlePanels::draw() {
    if (mode() & game_mode::TeamBattle) return draw_team_wins();
    if (TileMemory::sprite_tiles_pending()) return;
    draw_wins();
    for (int n = 0; n < kPlayers; n++) draw_plate(n);
    for (int n = 0; n < kPlayers; n++) draw_portrait(n);
}

}  // namespace hud
