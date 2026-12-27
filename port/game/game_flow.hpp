// The way of the game outside its scenes: power on, the title, a stage or a battle from its start over its
// frames to its end.
//
// It is a chain of steps (flow.hpp): each runs to the end of a frame, or to a routine that may wait for frames
// itself, and says which one is next.
#pragma once
#include <cstdint>

namespace core {

class GameFlow {
public:
    // The reset: all memory cleared.
    static void power_on();
    // The low memory cleared and the sound chip loaded: also between two demos.
    static void start_over();
    // The hardware set up, then the title.
    static void show_title();

    // A scene has chosen what to play: a battle, or the normal game at the stage in GameModeFlags.
    static void leave_scenes();
    // The scenes after a battle are over: the next demo, the title or the next battle.
    static void after_battle_scenes();

    // A stage: the intro, then everything set up behind a dark screen.
    static void start_stage();
    static void set_up_stage();
    static void enter_stage();
    // A frame of a stage; the bosses' part and the pause may wait, so the frame is in three.
    static void begin_stage_frame();
    static void go_on_after_bosses();
    static void finish_stage_frame();
    // The stage is over: kept for the next one, faded out.
    static void end_stage();
    static void leave_stage();
    static void after_stage();

    // The same for a battle.
    static void start_battle();
    static void enter_battle();
    static void begin_battle_frame();
    static void finish_battle_frame();
    static void end_battle();
    static void leave_battle();
    static void after_battle();
};

}  // namespace core
