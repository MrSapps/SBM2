// The agent's oracle: plays a move on a copy of the game and says what came of it.
#pragma once
#include <cstdint>
#include <vector>

#include "agent.hpp"
#include "game/game.hpp"

namespace sbm2 {

class RunAhead : public Oracle {
 public:
  RunAhead(Machine& live, video::Picture& picture) : live_(live), picture_(picture) {}
  // The live game waits for the pad of its frame (game::run_logic() has returned), and does so again after this.
  void run(const std::vector<SimReq>& requests, std::vector<SimOut>& results) override;

  long runs() const { return runs_; }
  long frames() const { return frames_; }

 private:
  Machine& live_;
  video::Picture& picture_;
  Machine copy_{};
  video::Picture unseen_;
  long runs_ = 0, frames_ = 0;
};

}  // namespace sbm2
