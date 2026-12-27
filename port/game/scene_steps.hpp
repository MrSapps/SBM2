// The steps of the scenes' tasks: which function runs for the code that a task's record holds.
#pragma once
#include <cstddef>
#include <cstdint>

#include "scene.hpp"

namespace scene {

struct Step {
    uint16_t code;
    void (*run)(Task);
};

// The steps of one file.
struct Steps {
    const Step *first;
    size_t count;
    template <size_t n> constexpr explicit Steps(const Step (&steps)[n]) : first(steps), count(n) {}
};

namespace steps {
extern const Steps kArenaPreview, kArenaSelect, kBattleMenu, kChampionCrowd, kChampionScreen, kContinueScreen, kEndingCast,
    kEndingCredits, kEndingPictures, kEndingWheel, kIntroScreens, kLotteryScreen, kPasswordScreen, kResultsScreen,
    kScene, kSceneMotion, kStoryMap, kTieScreen, kTitleScreen, kTitleSprites;
}

// Runs the step whose code the record holds.
void run_step(Task task);

}  // namespace scene
