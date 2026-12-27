// The game as a whole: see game.hpp.
#include "game.hpp"

#include "flow.hpp"
#include "nmi.hpp"
#include "pads.hpp"
#include "picture.hpp"
#include "wram.hpp"

video::Picture *core::g_picture;

namespace game {

void use(Snes &machine, video::Picture &picture) {
    bus_use(&machine);
    core::g_picture = &picture;
}

void start() {
    flow::clear();
    flow::then(flow::Step::PowerOn);
}

void run_logic() { flow::run_frame(); }

void end_frame(const core::Input &input) {
    core::Pads::hold(input);
    core::VerticalBlank::run();
}

}  // namespace game
