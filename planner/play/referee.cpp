#include "referee.hpp"

#include <cstdio>

#include "path_pad.hpp"

namespace sbm2 {
namespace {

constexpr int kHeldIsDead = 90;      // frames (run_ahead.cpp)
constexpr int kLifeGoesWithin = 1200;  // frames after a death that was seen

}  // namespace

int Referee::hearts() const { return playerOne(g_).kit.hearts; }

bool Referee::newStage() {
  const bool in = (playerOne(g_).state & 0xF000) == 0x9000;
  if (!in || g_.stage.number == stage_) return false;
  stage_ = g_.stage.number;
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
  const ObjectRecord& p1 = playerOne(g_);
  const bool held = (p1.status & 0xF809) == 0x0801 && p1.cell != g_.exit.gate_cell && !onSpringPad(g_);
  if (!held) heldSince_ = -1;
  else if (heldSince_ < 0) heldSince_ = frame;
  const bool dead = held && frame - heldSince_ >= kHeldIsDead, news = dead && !dead_;
  dead_ = dead;
  if (!news) return false;
  lastDeath_ = frame;
  char b[96];
  std::snprintf(b, sizeof b, "at px(%d,%d) (locked since %d)", p1.x, p1.y, heldSince_);
  death(b);
  return true;
}

bool Referee::walkedThroughEnemy() {
  const int16_t cell = playerCell(g_);
  const EnemyCells enemies = contactCells(g_);
  const int slot = passedThrough(cell_, cell, enemies_, enemies);
  cell_ = cell;
  enemies_ = enemies;
  if (slot < 0) return false;
  char b[96];
  std::snprintf(b, sizeof b, "walked through enemy %d (type %02X) at px(%d,%d)", slot, enemy(g_, slot).kind & 0xFF, playerOne(g_).x, playerOne(g_).y);
  death(b);
  return true;
}

// (a stage start sets the hearts to 0 for a moment: P1 does not flash then)
void Referee::noteHit() {
  const int now = hearts();
  if (hearts_ >= 0 && now == hearts_ - 1 && (playerOne(g_).flags & 0x20)) {
    char b[64];
    std::snprintf(b, sizeof b, "HIT heart used (hearts %02X -> %02X)", hearts_, now);
    say_(b);
  }
  hearts_ = now;
}

// The time up takes a life without holding P1.
bool Referee::lostLife(int frame) {
  const int now = g_.mode.lives, old = lives_;
  lives_ = now;
  if (old < 0 || now >= old || frame - lastDeath_ <= kLifeGoesWithin) return false;
  char b[64];
  std::snprintf(b, sizeof b, "life lost (lives %d -> %d, %s)", old, now, !g_.clock.runs ? "time up" : "not seen");
  death(b);
  return true;
}

}  // namespace sbm2
