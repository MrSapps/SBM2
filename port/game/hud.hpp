// The heads-up display: what the status bar at the top of the screen shows (docs/restructure-plan.md).
//
// The status bar is the third layer's map at tile memory word 0x5C00, three rows of 32 cells (core::Vram
// puts the frame of the mode in at the start of a stage). Every frame the pieces below write their
// cells over it, straight into tile memory: the score, the three counters (lives, bombs, range) and
// the clock of a stage; in a battle the four players' panels (picture, wins) and the clock.
// The numbers they show are kept up to date once a frame by the game logic (Score::update_glyphs,
// Clock::tick).
#pragma once
#include <cstdint>

namespace hud {

// A number as the five decimal digits the HUD shows (ten thousands first). The digits are
// words, as in the original: a value of 0x9710 and more runs the subtraction on past its sign.
struct Decimal {
    uint16_t digit[5];
};
Decimal split_decimal(uint16_t value);

class PauseText {
public:
    // While the game is paused the word PAUSE is on the screen's middle rows (layer 3), else
    // the cells are blank.
    static void draw();
};

class Score {
public:
    // Every frame: the score's digits (hundreds are all it counts) as the tiles that show them.
    static void update_glyphs();
    // Every frame of a stage: the three counters, then the score's tiles, the leading
    // zeros blank. Nothing once the stage closes or while the sprite tiles are on their way up.
    static void draw();
};

class Counters {
public:
    // Lives, bombs and the range of player 1 as one digit each (what they are worth is
    // capped at 9).
    static void draw();
};

class Clock {
public:
    // Every frame of a stage or a battle with a time limit: each 65th frame a second goes.
    // At 0:00 the time is up (TimeNotUp).
    static void tick();
    // On the clock face.
    static void show_minutes(uint16_t minutes);
    // A battle starts: its time limit's minutes on the clock face.
    static void show_battle_length();
    // Every frame of a battle: the clock cell (an infinity sign when it has no limit).
    static void draw_in_battle();
    // Every frame of a stage.
    static void draw_in_stage();
};

class BattlePanels {
public:
    // Every frame of a battle: for each player the wins it has, the plate over those of an empty
    // slot, and the picture (an empty slot's, or a dead player's). A team battle shows the wins of the two
    // teams only.
    static void draw();
};

}  // namespace hud
