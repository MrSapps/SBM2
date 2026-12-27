// The switch panels of the stages: panels that light when a bomb has been on them (tile 0x6F); when every one
// is lit, every enemy of kind 0x8F is struck (docs/restructure-plan.md, batch C).
#pragma once

namespace stage {

class SwitchPanels {
public:
    // Both kinds of panels are checked: the switch panels, then the gold ones of the exit.
    static void check();
    // A panel whose cell shows the lit tile is marked lit; then the end check.
    static void check_lit();
    // When every panel is lit, the list is marked done and the enemies of the panels' kind die.
    static void finish_when_all_lit();
    // Every enemy of kind 0x8F is hurt (its hit points set to 0) and starts dying.
    static void strike_all();
};

}  // namespace stage
