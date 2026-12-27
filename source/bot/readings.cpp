#include "readings.hpp"

namespace sbm2 {
namespace {

constexpr size_t kMostBlasts = 8;

int16_t cellOf(Pixels p) {
  constexpr int kEnd = 16 * 64;
  return p.x >= 0 && p.y >= 0 && p.x < kEnd && p.y < kEnd ? int16_t(p.x >> 4 | (p.y >> 4) << 8) : int16_t(-1);
}

bool canBecomeMount(uint8_t kind) { return kind == 0x90 || kind == 0x98; }

// (docs/enemies.md 3)
bool harmless(uint8_t kind) {
  const int k = kind & 0x7F;
  return k == 0x16 || (k >= 0x24 && k <= 0x28) || k == 0x30 || k == 0x31;
}

// In use, on the screen or off it, and not dormant.
bool liveEnemy(const ObjectRecord& o) {
  const int in = o.state & 0xF000;
  return (in == 0x9000 || in == 0xA000) && !(o.flags & 0x8000) && uint8_t(o.kind) < 0xC0;
}

}  // namespace

uint64_t mapSignature(const GameState& g) {
  uint64_t h = 0xCBF29CE484222325ull;
  for (int r = 0; r < kFieldSize; r++)
    for (int c = 0; c < kFieldSize; c++) h = (h ^ tileAt(g, c, r)) * 0x100000001B3ull;
  return h;
}

bool isEnemy(const ObjectRecord& o) {
  return liveEnemy(o) && !(canBecomeMount(uint8_t(o.kind)) && (o.mount_state & 0xC000) == 0x8000);
}

EnemyCount countEnemies(const GameState& g) {
  EnemyCount n;
  for (int slot = 0; slot < kEnemySlots; slot++)
    if (isEnemy(enemy(g, slot))) n.enemies++, n.hitPoints += enemy(g, slot).hit_points & 0x7F;
  return n;
}

int enemyMask(const GameState& g) {
  int mask = 0;
  for (int slot = 0; slot < kEnemySlots; slot++) mask |= isEnemy(enemy(g, slot)) << slot;
  return mask;
}

int16_t playerCell(const GameState& g) { return cellOf(playerAt(g)); }

EnemyCells enemyCells(const GameState& g) {
  EnemyCells cells;
  for (int slot = 0; slot < kEnemySlots; slot++) {
    const ObjectRecord& o = enemy(g, slot);
    cells[size_t(slot)] = liveEnemy(o) && !canBecomeMount(uint8_t(o.kind)) ? cellOf(inWorld(g, o.x, o.y)) : int16_t(-1);
  }
  return cells;
}

EnemyCells contactCells(const GameState& g) {
  EnemyCells cells = enemyCells(g);
  for (int slot = 0; slot < kEnemySlots; slot++)
    if (harmless(uint8_t(enemy(g, slot).kind))) cells[size_t(slot)] = -1;
  return cells;
}

int passedThrough(int16_t playerBefore, int16_t playerNow, const EnemyCells& before, const EnemyCells& now) {
  if (playerBefore < 0 || playerNow < 0 || playerBefore == playerNow) return -1;
  for (size_t slot = 0; slot < before.size(); slot++)
    if (before[slot] == playerNow && now[slot] == playerBefore) return int(slot);
  return -1;
}

void startedBlasts(const GameState& g, uint64_t& seen, std::vector<int16_t>& out) {
  constexpr uint16_t kInUse = 0x8000, kGoingOff = 0x4000, kEnemys = 0x0800;
  for (int i = 0; i < BombsState::kMost; i++) {
    const BombRecord& bomb = g.bombs.records[i];
    const uint64_t bit = uint64_t(1) << i;
    if (!(bomb.state & kInUse)) { seen &= ~bit; continue; }
    if ((bomb.state & kEnemys) || !(bomb.state & kGoingOff) || (seen & bit)) continue;
    seen |= bit;
    const int picture = bomb.picture;
    if (out.size() < kMostBlasts) out.push_back(int16_t((picture & 0x3F) / 2 | (picture >> 6) << 8));
  }
}

Pixels bossAt(const GameState& g, int record) {
  const BossRecord& boss = g.boss.records[record];
  const uint16_t x = int16_t(boss.x) >= 0x100 ? uint16_t(boss.x - 0x100) : boss.x;
  return inWorld(g, x, boss.y);
}

}  // namespace sbm2
