// What the agent is told about a boss: where its parts can hurt P1 and be hurt, as the game itself tests it.
#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "game/boss_watch.hpp"

namespace sbm2 {

class BossView : public boss_watch::Watcher {
 public:
  explicit BossView(const uint8_t* wram) : w_(wram) {}

  void tests_contact(uint16_t place, uint32_t box) override;
  void looks_for_flames(uint16_t place) override;
  void looks_at(int16_t dx, int16_t dy, bool hurt) override;

  // The logic of a frame has run; the next one's tests are kept apart.
  void nextFrame();
  // The world view's boss lines (docs/worldview.md); none outside the boss stages.
  std::string lines() const;

 private:
  struct Part {
    uint16_t record;
    bool hasBox = false, hurt = false;
    std::array<int, 4> box{};
    std::vector<std::pair<int, int>> points{};  // where it looks for flames, from its place
  };
  using Parts = std::vector<Part>;

  int word(int at) const { return w_[at] | w_[at + 1] << 8; }
  int number(int at) const { return int16_t(word(at)); }
  Part* part(uint16_t record);

  const uint8_t* w_;
  Parts now_, last_, before_;
  int looking_ = -1;
};

}  // namespace sbm2
