// Watches the bot's game: which stage it is in, and whether it dies.
#pragma once
#include <cstdint>
#include <functional>
#include <string>

#include "readings.h"

namespace sbm2 {

class Referee {
 public:
  using Say = std::function<void(const std::string&)>;
  Referee(const uint8_t* wram, Say say) : w_(wram), say_(std::move(say)) {}

  // True when P1 is in a stage other than the last one it was in.
  bool newStage();
  int stage() const { return stage_; }
  int hearts() const;
  // After the logic of frame `frame`: true if P1 died (what the oracle calls a death: also walking through an enemy).
  bool died(int frame);
  int deaths() const { return deaths_; }

 private:
  int word(int at) const { return w_[at] | w_[at + 1] << 8; }
  bool heldToDeath(int frame);
  bool walkedThroughEnemy();
  bool lostLife(int frame);
  void noteHit();
  void death(const char* text);

  const uint8_t* w_;
  Say say_;
  int stage_ = -1, deaths_ = 0;
  int heldSince_ = -1, lastDeath_ = -100000, lives_ = -1, hearts_ = -1;
  bool dead_ = false;
  int16_t cell_ = -1, enemies_[AG_ESLOTS] = {};
};

}  // namespace sbm2
