// What the agent is told about a boss: where its parts can hurt P1 and be hurt, as the game itself tests it.
#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "game/boss_watch.hpp"
#include "game/state.hpp"

namespace sbm2 {

class BossView : public boss_watch::Watcher {
 public:
  explicit BossView(const GameState& g) : g_(g) {}

  void tests_contact(uint16_t place, const boss_tables::Box &box) override;
  void looks_for_flames(uint16_t place) override;
  void looks_at(int16_t dx, int16_t dy, bool hurt) override;

  // The logic of a frame has run; the next one's tests are kept apart.
  void nextFrame();
  // The world view's boss lines (docs/worldview.md); none outside the boss stages.
  std::string lines() const;

 private:
  struct Part {
    int record;
    bool hasBox = false, hurt = false;
    std::array<int, 4> box{};
    std::vector<std::pair<int, int>> points{};  // where it looks for flames, from its place
  };
  using Parts = std::vector<Part>;

  Part* part(int record);

  const GameState& g_;
  Parts now_, last_, before_;
  int looking_ = -1;
};

}  // namespace sbm2
