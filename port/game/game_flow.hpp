// The way of the game outside its scenes: power on, the title, a stage or a battle from its start over its
// frames to its end.
//
// Replaces 00:FA00 - C0:FD7F, and C1:0087 and 00A2 (the hardware registers' start values).
//
// A frame ends in a wait (frame_wait.hpp), so the flow is a chain of steps: each runs to the next wait, or to
// a routine that may wait itself, and the next one is entered at the place the original goes on from.
#pragma once
#include <cstdint>

namespace core {

class GameFlow {
public:
    // 00:FA00  The reset: all memory cleared.
    static void power_on();
    // C0:FA33  The low memory cleared and the sound chip loaded: also between two demos.
    static void start_over();
    // C0:FA48  The hardware set up, then the title.
    static void show_title();

    // C0:FA82  A scene has chosen what to play: a battle, or the normal game at the stage in GameModeFlags.
    static void leave_scenes();
    // C0:FBD1  The scenes after a battle are over: the next demo, the title or the next battle.
    static void after_battle_scenes();

    // C0:FBFA  A stage: the intro, then everything set up behind a dark screen.
    static void start_stage();
    static void set_up_stage();
    static void enter_stage();
    // C0:FCA4  A frame of a stage; the bosses' part and the pause may wait, so the frame is in three.
    static void begin_stage_frame();
    static void go_on_after_bosses();
    static void finish_stage_frame();
    // C0:FD42  The stage is over: kept for the next one, faded out.
    static void end_stage();
    static void leave_stage();

    // C0:FAA9  The same for a battle.
    static void start_battle();
    static void enter_battle();
    static void begin_battle_frame();   // C0:FB20
    static void finish_battle_frame();
    static void end_battle();           // C0:FBA6
};

}  // namespace core

extern "C" void GameFlow_Step(void);
