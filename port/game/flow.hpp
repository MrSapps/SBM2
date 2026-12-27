// What the game does next.
//
// A frame of the game is a call that returns, so nothing may be in the middle of a function when a frame ends: the
// bot looks ahead by running copies of the game's state, and a copy has to be all there is to know. What waits for
// a frame is therefore written as steps. What is still to be done is a small stack of them in the state: a step
// is taken off, runs, and puts there what follows it. `then` says what follows, and what is put on later is done
// first, so a step hands over to another one like this:
//
//     flow::then(Step::LeaveStage);      // ... when the screen is dark
//     Screen::fade_out();                // puts its own first step on top
#pragma once
#include <cstdint>

namespace flow {

enum class Step : uint16_t {
    None,
    // game_flow.cpp
    PowerOn,
    SetUpStage, EnterStage, StageFrame, StageFrameAfterBosses, EndStageFrame, LeaveStage, AfterStage,
    EnterBattle, BattleFrame, EndBattleFrame, LeaveBattle, AfterBattle,
    // screen.cpp, pause.cpp, stage_intro.cpp
    FadeOutFindWinner, FadeOutDarker, FadeOutDone,
    Paused,
    IntroPrepare, IntroFrame,
    // scene_start.cpp, scene_loop.cpp: the record of the task that has run
    TitleScreenOff, AfterPlayScreenOff,
    SceneFrame, SceneScreenTaskRan, SceneTaskRan,
    // scene_graphics.cpp: the video address, the source
    SceneBlockUpload,
    // what a scene's task does after its wait: its record
    TitleOpened, TitleCreditsShown, PreviewBlockSent, StoryFireSecondBlock, StoryFireStart,
    // boss_engine.cpp: the record that has run; the boss; the video address
    BossRecordRan, BossSetup, BossTilesUpload,
};

// What is still to be done, the next at the end.
struct Stack {
    static constexpr unsigned kMost = 16;              // (the deepest is five: frame, bosses, record, setup, upload)
    struct Entry {
        Step step;
        uint16_t record;
        uint32_t detail;
    };
    uint16_t used;
    bool frame_ended;
    Entry entries[kMost];
};

// `step` runs when what is put on after it is done.
void then(Step step, uint16_t record = 0, uint32_t detail = 0);
// The frame ends here, and the next one goes on with `step`.
void next_frame(Step step, uint16_t record = 0, uint32_t detail = 0);

// Nothing is to be done (the start of the game).
void clear();
// Runs steps until one ends the frame.
void run_frame();

}  // namespace flow
