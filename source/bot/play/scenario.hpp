// A moment of the game for the bot to play on from, as a text file (test/README.md has an example): a stage, what the
// player brings along, and what it has pressed there so far.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "app/recording.hpp"
#include "game/state.hpp"

namespace sbm2 {

struct Scenario {
  int stage = -1;                      // world << 4 | number - 1, as `until`
  int until = -1;                      // the bot has to get there ...
  int frames = 0;                      // ... in so many
  PlayerKit kit{};
  uint16_t lives = 4, random = 1;
  recording::Pads pads;                // from the first frame of the stage that is played
  std::vector<size_t> late;            // of those: frames that were on the screen for two, which bombs count

  // False if the file can't be read or makes no sense: `why` says where.
  bool load(const char* path, std::string& why);
  // The game goes on to the stage.
  void enter(GameState& state) const;
  bool isLate(size_t frame) const;
};

}  // namespace sbm2
