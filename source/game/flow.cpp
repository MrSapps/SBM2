// The stack of what the game does next: see flow.hpp.
#include "flow.hpp"

#include <cassert>

#include "arena_preview.hpp"
#include "boss_engine.hpp"
#include "game_flow.hpp"
#include "pause.hpp"
#include "scene_graphics.hpp"
#include "scene_loop.hpp"
#include "scene_start.hpp"
#include "screen.hpp"
#include "stage_intro.hpp"
#include "story_map.hpp"
#include "title_screen.hpp"
#include "state.hpp"

namespace flow {
namespace {

Stack &stack() { return g_state->to_do; }

void run(const Stack::Entry &e) {
    using core::GameFlow;
    switch (e.step) {
    case Step::None: return;
    case Step::PowerOn: return GameFlow::power_on();
    case Step::SetUpStage: return GameFlow::set_up_stage();
    case Step::EnterStage: return GameFlow::enter_stage();
    case Step::StageFrame: return GameFlow::begin_stage_frame();
    case Step::StageFrameAfterBosses: return GameFlow::go_on_after_bosses();
    case Step::EndStageFrame: return GameFlow::finish_stage_frame();
    case Step::LeaveStage: return GameFlow::leave_stage();
    case Step::AfterStage: return GameFlow::after_stage();
    case Step::EnterBattle: return GameFlow::enter_battle();
    case Step::BattleFrame: return GameFlow::begin_battle_frame();
    case Step::EndBattleFrame: return GameFlow::finish_battle_frame();
    case Step::LeaveBattle: return GameFlow::leave_battle();
    case Step::AfterBattle: return GameFlow::after_battle();
    case Step::FadeOutFindWinner: return core::Screen::fade_out_find_winner();
    case Step::FadeOutDarker: return core::Screen::fade_out_darker();
    case Step::FadeOutDone: return core::Screen::unframe();
    case Step::Paused: return pause::go_on();
    case Step::IntroPrepare: return stage::intro::prepare();
    case Step::IntroFrame: return stage::intro::run_frame();
    case Step::TitleScreenOff: return scene_start::show_title();
    case Step::AfterPlayScreenOff: return scene_start::after_play();
    case Step::SceneFrame: return scene_loop::begin_frame();
    case Step::SceneScreenTaskRan: return scene_loop::run_list();
    case Step::SceneTaskRan: return scene_loop::run_task_after(e.record);
    case Step::SceneBlockUpload: return scene_graphics::Loader::send_block(int(e.detail), e.record);
    case Step::TitleOpened: return title_screen::opened(e.record);
    case Step::TitleCreditsShown: return title_screen::credits_shown(e.record);
    case Step::PreviewBlockSent: return arena_preview::block_sent(e.record);
    case Step::StoryFireSecondBlock: return story_map::upload_second_blast_tiles(e.record);
    case Step::StoryFireStart: return story_map::start_fire(e.record);
    case Step::BossRecordRan: return BossEngine::run_after(e.record);
    case Step::BossSetup: return BossEngine::go_on_setting_up(e.record);
    case Step::BossTilesUpload: return BossEngine::send_tiles(e.record);
    }
}

}  // namespace

void then(Step step, uint16_t record, uint32_t detail) {
    Stack &s = stack();
    assert(s.used < Stack::kMost);
    s.entries[s.used++] = {step, record, detail};
}

void next_frame(Step step, uint16_t record, uint32_t detail) {
    then(step, record, detail);
    stack().frame_ended = true;
}

void clear() { stack() = {}; }

void run_frame() {
    stack().frame_ended = false;
    while (!stack().frame_ended) {
        assert(stack().used > 0);
        const Stack::Entry next = stack().entries[--stack().used];
        run(next);
    }
}

}  // namespace flow
