// The world view, straight from the game; and its text form (docs/worldview.md), so that every decision the agent makes can
// be dumped as a world for the unit tests.
#pragma once
#include <cstdint>
#include <string>

#include "world.hpp"

struct GameState;

namespace sbm2 {

World captureWorld(const GameState& g, int frame);
std::string encodeWorld(const World& w);

}  // namespace sbm2
