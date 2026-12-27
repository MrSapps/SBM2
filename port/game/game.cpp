// The game as a whole: see game.hpp.
#include "game.hpp"

#include "flow.hpp"
#include "frame_output.hpp"
#include "pads.hpp"
#include "picture.hpp"
#include "sound.hpp"
#include "state.hpp"

video::Picture *core::g_picture;

namespace game {

void use(GameState &state, video::Picture &picture, audio::Player *player) {
    g_state = &state;
    core::g_picture = &picture;
    sound::use(player);
}

void start() {
    flow::clear();
    flow::then(flow::Step::PowerOn);
}

void run_logic() { flow::run_frame(); }

void end_frame(const core::Input &input) {
    core::Pads::hold(input);
    core::FrameOutput::run();
}

}  // namespace game
