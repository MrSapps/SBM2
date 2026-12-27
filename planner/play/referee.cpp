#include "referee.hpp"

#include <cstdio>
#include <cstring>

#include "path_pad.h"

namespace sbm2 {
namespace {

constexpr int kStage = 0x1A, kLives = 0x1C6C, kTimeLeft = 0x5C56, kExit = 0x5D72;
constexpr int kP1 = 0x8000, kFlags = 0x8004, kX = 0x8010, kY = 0x8018, kLock = 0x8052, kCell = 0x80A8, kHearts = 0x80EF;
constexpr int kFirstEnemy = 0x8400, kEnemySize = 0x100, kType = 0x7E;
constexpr int kHeldIsDead = 90;      // frames (run_ahead.cpp)
constexpr int kLifeGoesWithin = 1200;  // frames after a death that was seen

}  // namespace

int Referee::hearts() const { return w_[kHearts]; }

bool Referee::newStage() {
  const bool in = (word(kP1) & 0xF000) == 0x9000;
  if (!in || w_[kStage] == stage_) return false;
  stage_ = w_[kStage];
  return true;
}

void Referee::death(const char* text) {
  deaths_++;
  say_(std::string("DEATH ") + text);
}

bool Referee::died(int frame) {
  // (each looks at every frame)
  const bool held = heldToDeath(frame), walked = walkedThroughEnemy();
  noteHit();
  const bool life = lostLife(frame);
  return held || walked || life;
}

bool Referee::heldToDeath(int frame) {
  const bool held = (word(kLock) & 0xF809) == 0x0801 && word(kCell) != word(kExit) && !p1_on_pad(w_);
  if (!held) heldSince_ = -1;
  else if (heldSince_ < 0) heldSince_ = frame;
  const bool dead = held && frame - heldSince_ >= kHeldIsDead, news = dead && !dead_;
  dead_ = dead;
  if (!news) return false;
  lastDeath_ = frame;
  char b[96];
  std::snprintf(b, sizeof b, "at px(%d,%d) (locked since %d)", word(kX), word(kY), heldSince_);
  death(b);
  return true;
}

bool Referee::walkedThroughEnemy() {
  int16_t cell = agent_p1_cell(w_), enemies[AG_ESLOTS];
  agent_contact_cells(w_, enemies);
  const int slot = cell_ >= 0 ? agent_passed_through(cell_, cell, enemies_, enemies) - 1 : -1;
  cell_ = cell;
  std::memcpy(enemies_, enemies, sizeof enemies);
  if (slot < 0) return false;
  const int enemy = kFirstEnemy + kEnemySize * slot;
  char b[96];
  std::snprintf(b, sizeof b, "walked through enemy %d (type %02X) at px(%d,%d)", slot, w_[enemy + kType], word(kX), word(kY));
  death(b);
  return true;
}

// (a stage start sets the hearts to 0 for a moment: P1 does not flash then)
void Referee::noteHit() {
  const int now = hearts();
  if (hearts_ >= 0 && now == hearts_ - 1 && (w_[kFlags] & 0x20)) {
    char b[64];
    std::snprintf(b, sizeof b, "HIT heart used (hearts %02X -> %02X)", hearts_, now);
    say_(b);
  }
  hearts_ = now;
}

// The time up takes a life without holding P1.
bool Referee::lostLife(int frame) {
  const int now = w_[kLives], old = lives_;
  lives_ = now;
  if (old < 0 || now >= old || frame - lastDeath_ <= kLifeGoesWithin) return false;
  char b[64];
  std::snprintf(b, sizeof b, "life lost (lives %d -> %d, %s)", old, now, w_[kTimeLeft] == 0 ? "time up" : "not seen");
  death(b);
  return true;
}

}  // namespace sbm2
