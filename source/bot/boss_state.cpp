#include "boss_state.hpp"

#include <cstring>

#include "game/boss_dropper.hpp"
#include "game/boss_final.hpp"

namespace sbm2 {
namespace {

constexpr const char* kNames[] = {"nothing", "something", "flies", "is_hurt", "falls", "marks"};

}  // namespace

BossDoes whatBossDoes(const BossRecord& boss) {
  if (!boss.state) return BossDoes::Nothing;
  if (boss.state == Boss::state<&FinalBoss::fly>) return BossDoes::FinalFlies;
  if (boss.state == Boss::state<&FinalBoss::hurt>) return BossDoes::FinalIsHurt;
  if (boss.state == Boss::state<&DroppedBomb::fall>) return BossDoes::BombFalls;
  if (boss.state == Boss::state<&DropMarker::blink>) return BossDoes::MarksDrop;
  return BossDoes::Something;
}

const char* nameOf(BossDoes what) { return kNames[int(what)]; }

bool parseBossDoes(const char* name, BossDoes& what) {
  for (int i = 0; i < int(sizeof kNames / sizeof *kNames); i++)
    if (!std::strcmp(kNames[i], name)) return what = BossDoes(i), true;
  return false;
}

}  // namespace sbm2
