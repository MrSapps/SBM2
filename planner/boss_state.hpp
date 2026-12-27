// What a boss does, as far as it makes a difference to the bot.
#pragma once
#include "game/boss_record.hpp"

namespace sbm2 {

enum class BossDoes {
  Nothing,       // the record is free
  Something,
  FinalFlies,    // the final boss's second form: only a thrown bomb hurts it
  FinalIsHurt,   // ... it is hurt
  BombFalls,     // of the second world's boss: a bomb comes down on its marker
  MarksDrop,     // ... that marker
};

BossDoes whatBossDoes(const BossRecord& boss);

// As the world view writes it.
const char* nameOf(BossDoes what);
bool parseBossDoes(const char* name, BossDoes& what);

}  // namespace sbm2
