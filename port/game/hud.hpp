// The heads-up display: what the status bar at the top of the screen shows (docs/restructure-plan.md).
//
// The status bar is the third layer's map at VRAM word $5C00, three rows of 32 cells (core::Vram
// puts the frame of the mode in at the start of a stage). Every NMI the pieces below write their
// cells over it, straight into the VRAM port: the score, the three counters (lives, bombs, range) and
// the clock of a stage; in a battle the four players' panels (picture, wins) and the clock.
// The numbers they show are kept up to date once a frame by the game logic (Score::update_glyphs,
// Clock::tick).
//
// Replaces C1:07F1 with C1:08B8 (the pause text), C1:1356 with C1:116D2, 1195D, 11730 (118D6, 11741,
// 117C8, 1184F), 115FF, 11386, 11459, 1152C (the battle panels), C1:19EE (the battle's length),
// C1:1AAE with C1:1A24 (the score and the counters), C1:1BA3 (the score's digits), C1:1C1A with
// C1:1C78, 1CA3, 1D17 (the clock), C1:1D41 with C1:1DE6, and C1:1D94 with C1:1E1D (the clock's cell).
#pragma once
#include <cstdint>

namespace hud {

// A number as the five decimal digits the HUD shows (ten thousands first). C1:1CA3. The digits are
// words, as in the original: a value of $9710 and more runs the subtraction on past its sign.
struct Decimal {
    uint16_t digit[5];
};
Decimal split_decimal(uint16_t value);

class PauseText {
public:
    // C1:07F1  While the game is paused the word PAUSE is on the screen's middle rows (layer 3), else
    // the cells are blank. (C1:08B8 is the blank.)
    static void draw();
};

class Score {
public:
    // C1:1BA3  Every frame: the score's digits (hundreds are all it counts) as the tiles that show them.
    static void update_glyphs();
    // C1:1AAE  Every NMI of a stage: the three counters, then the score's tiles, the leading
    // zeros blank. Nothing once the stage closes or while the sprite tiles are on their way up.
    static void draw();
};

class Counters {
public:
    // C1:1A24  Lives, bombs and the range of player 1 as one digit each (what they are worth is
    // capped at 9).
    static void draw();
};

class Clock {
public:
    // C1:1C1A  Every frame of a stage or a battle with a time limit: each 65th frame a second goes.
    // At 0:00 the time is up (TimeNotUp).
    static void tick();
    // C1:19EE  A battle starts: its time limit's minutes on the clock face.
    static void show_battle_length();
    // C1:1D41  Every NMI of a battle: the clock cell (an infinity sign when it has no limit).
    static void draw_in_battle();
    // C1:1D94  Every NMI of a stage.
    static void draw_in_stage();
};

class BattlePanels {
public:
    // C1:1356  Every NMI of a battle: for each player the wins it has, the plate over those of an empty
    // slot, and the picture (an empty slot's, or a dead player's). A team battle shows the wins of the two
    // teams only (C1:116D2).
    static void draw();
};

}  // namespace hud

// Hook-table adapters (game.c).
extern "C" void Hud_PauseText(void);
extern "C" void Hud_BattlePanels(void);
extern "C" void Hud_BattleClock(void);
extern "C" void Hud_StageClock(void);
extern "C" void Hud_DrawScore(void);
extern "C" void Hud_UpdateScore(void);
extern "C" void Hud_ClockTick(void);
extern "C" void Hud_ShowBattleLength(void);
