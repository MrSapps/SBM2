// The switch panels of the stages: panels that light when a bomb has been on them (tile $6F); when every one
// is lit, every enemy of kind $8F is struck (docs/restructure-plan.md, batch C).
//
// Replaces C1:232C (PanelChecks, with the gold panels' check C1:2335 that stage.cpp has), 239D, 23ED, 2413.
#pragma once

namespace stage {

class SwitchPanels {
public:
    // C1:232C  Both kinds of panels are checked: the switch panels, then the gold ones of the exit.
    static void check();
    // C1:239D  A panel whose cell shows the lit tile is marked lit; then the end check.
    static void check_lit();
    // C1:23ED  When every panel is lit, the list is marked done and the enemies of the panels' kind die.
    static void finish_when_all_lit();
    // C1:2413  Every enemy of kind $8F is hurt (its hit points set to 0) and starts dying.
    static void strike_all();
};

}  // namespace stage

// Hook-table adapters (game.c).
extern "C" {
void SwitchPanels_Check(void);
void SwitchPanels_CheckLit(void);
void SwitchPanels_Finish(void);
void SwitchPanels_StrikeAll(void);
}
