// What the agent, its oracle and the referee read from the game besides the world view: the map's hash, the enemies, P1's
// bombs and cell. A cell is packed as column | row << 8; -1: none.
#pragma once
#include <array>
#include <cstdint>
#include <vector>

#include "game/state.hpp"

namespace sbm2 {

constexpr int kEnemySlots = 12, kFirstEnemySlot = 4;  // of the game's objects
using EnemyCells = std::array<int16_t, kEnemySlots>;
struct Pixels { int x, y; };  // in the world: on the screen plus where the screen is

inline Pixels inWorld(const GameState& g, uint16_t x, uint16_t y) {
  return {int16_t(x) + int16_t(g.scroll.stage_x), int16_t(y) + int16_t(g.scroll.stage_y)};
}
inline const ObjectRecord& playerOne(const GameState& g) { return g.objects.records[0]; }
inline Pixels playerAt(const GameState& g) { return inWorld(g, playerOne(g).x, playerOne(g).y); }
inline const ObjectRecord& enemy(const GameState& g, int slot) { return g.objects.records[kFirstEnemySlot + slot]; }

// What is on a cell of the field's 32 x 32 (docs/mechanics.md lists the codes), and what lies under it.
constexpr int kFieldSize = 32;
inline uint8_t tileAt(const GameState& g, int c, int r) { return uint8_t(g.field.maps.tiles[r * 64 + c]); }
inline uint8_t tileUnder(const GameState& g, int c, int r) { return uint8_t(g.field.maps.tiles[CellMaps::kCells + r * 64 + c]); }

// A hash of the field: whether anything changed.
uint64_t mapSignature(const GameState& g);

// Live enemies and their hit points. A blast turns some enemies into a harmless mount, with a rider of its own: the
// mount is no enemy.
bool isEnemy(const ObjectRecord& o);
struct EnemyCount { int enemies = 0, hitPoints = 0; };
EnemyCount countEnemies(const GameState& g);
// Which slots hold one: a kill shows as its bit gone even when another enemy appears.
int enemyMask(const GameState& g);

int16_t playerCell(const GameState& g);
EnemyCells enemyCells(const GameState& g);
// ... of those that hurt on contact.
EnemyCells contactCells(const GameState& g);

// A pass-through: from one frame to the next, P1 and a harmful enemy swap cells. The game only kills on the same cell
// (docs/enemies.md 3), and a cell flips half-way between centres, so two walking head-on can cross the line on the same
// frame and walk through each other. The runs count it as a death: the agent must not walk through enemies. The
// slot, or -1.
int passedThrough(int16_t playerBefore, int16_t playerNow, const EnemyCells& before, const EnemyCells& now);

// P1's bombs that start to go off, each one's cell once, added to `out`. `seen`: a bit for each bomb already counted.
void startedBlasts(const GameState& g, uint64_t& seen, std::vector<int16_t>& out);

// A boss record's place in the world (it blinks by going off the screen).
Pixels bossAt(const GameState& g, int record);

}  // namespace sbm2
