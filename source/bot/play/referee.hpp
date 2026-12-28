// Watches the bot's game: which stage it is in, and whether it dies.
#pragma once
#include <cstdint>
#include <functional>
#include <string>

#include "readings.hpp"

namespace sbm2 {

class Referee {
 public:
  using Say = std::function<void(const std::string&)>;
  Referee(const GameState& g, Say say) : g_(g), say_(std::move(say)) {}

  // P1 is on the field of a stage.
  bool plays() const { return (playerOne(g_).state & 0xF000) == 0x9000; }
  // True when P1 is in a stage other than the last one it was in.
  bool newStage();
  int stage() const { return stage_; }
  int hearts() const;
  // After the logic of frame `frame`: true if P1 died (what the oracle calls a death: also walking through an enemy).
  bool died(int frame);
  int deaths() const { return deaths_; }

 private:
  bool heldToDeath(int frame);
  bool walkedThroughEnemy();
  bool lostLife(int frame);
  void noteHit();
  void death(const char* text);

  const GameState& g_;
  Say say_;
  int stage_ = -1, deaths_ = 0;
  int heldSince_ = -1, lastDeath_ = -100000, lives_ = -1, hearts_ = -1;
  bool dead_ = false;
  int16_t cell_ = -1;
  EnemyCells enemies_{};
};

}  // namespace sbm2
