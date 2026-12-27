// The steps of the scenes' tasks: see scene_steps.hpp.
#include "scene_steps.hpp"

#include <algorithm>
#include <cassert>

namespace scene {
namespace {

// All of them, in the order of their codes.
class Index {
public:
    Index() {
        for (const Steps *s : {&steps::kArenaPreview, &steps::kArenaSelect, &steps::kBattleMenu,
                               &steps::kChampionCrowd, &steps::kChampionScreen, &steps::kContinueScreen,
                               &steps::kEndingCast, &steps::kEndingCredits, &steps::kEndingPictures,
                               &steps::kEndingWheel, &steps::kIntroScreens, &steps::kLotteryScreen,
                               &steps::kPasswordScreen, &steps::kResultsScreen, &steps::kScene,
                               &steps::kSceneMotion, &steps::kStoryMap, &steps::kTieScreen, &steps::kTitleScreen,
                               &steps::kTitleSprites})
            for (size_t i = 0; i < s->count; i++) {
                assert(count_ < kMost);
                all_[count_++] = s->first[i];
            }
        std::sort(all_, all_ + count_, [](const Step &a, const Step &b) { return a.code < b.code; });
    }
    const Step *find(uint16_t code) const {
        const Step *end = all_ + count_;
        const Step *at = std::lower_bound(all_, end, code, [](const Step &s, uint16_t c) { return s.code < c; });
        return at != end && at->code == code ? at : nullptr;
    }

private:
    static constexpr size_t kMost = 400;
    Step all_[kMost];
    size_t count_ = 0;
};

}  // namespace

void run_step(Task task) {
    static const Index index;
    const Step *step = index.find(task.code());
    assert(step);
    step->run(task);
}

}  // namespace scene
