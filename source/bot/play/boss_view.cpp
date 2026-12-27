#include "boss_view.hpp"

#include <algorithm>
#include <cstdio>

#include "boss_state.hpp"
#include "game/data.hpp"
#include "readings.hpp"

namespace sbm2 {
namespace {

constexpr size_t kMostParts = 64, kMostPoints = 40;
}  // namespace

BossView::Part* BossView::part(int record) {
  for (Part& p : now_)
    if (p.record == record) return &p;
  if (now_.size() == kMostParts) return nullptr;
  now_.push_back({record});
  return &now_.back();
}

void BossView::tests_contact(uint16_t place, uint32_t box) {
  Part* p = part(place);
  if (!p) return;
  for (unsigned k = 0; k < 4; k++) p->box[k] = int16_t(data::word(box + 2 * k)) - 0x1000;
  p->hasBox = true;
}

void BossView::looks_for_flames(uint16_t place) { looking_ = place; }

void BossView::looks_at(int16_t dx, int16_t dy, bool hurt) {
  if (looking_ < 0 || looking_ >= kMostBossRecords) return;
  Part* p = part(looking_);
  if (!p) return;
  if (p->points.size() < kMostPoints) p->points.push_back({dx, dy});
  p->hurt = hurt;
}

void BossView::nextFrame() {
  before_ = std::move(last_);
  last_ = std::move(now_);
  now_.clear();
}

std::string BossView::lines() const {
  const int stage = g_.stage.number;
  if ((stage & 0x0F) != 7) return "";
  // (some of 1-8's and 3-8's parts run their tests every other frame)
  Parts parts = last_;
  if (stage == 0x17 || stage == 0x37)
    for (const Part& old : before_)
      if (std::none_of(parts.begin(), parts.end(), [&](const Part& p) { return p.record == old.record; })) parts.push_back(old);
  std::sort(parts.begin(), parts.end(), [](const Part& a, const Part& b) { return a.record < b.record; });

  std::string text;
  char b[160];
  for (const Part& p : parts) {
    const BossRecord& boss = g_.boss.records[p.record];
    const Pixels at = bossAt(g_, p.record);
    std::snprintf(b, sizeof b, "%sboss record=%d does=%s x=%d y=%d hp=%d hurt=%d", text.empty() ? "" : "\n", p.record,
                  nameOf(whatBossDoes(boss)), at.x, at.y, boss.hit_points, p.hurt);
    text += b;
    if (p.hasBox) {
      std::snprintf(b, sizeof b, " box=%d,%d,%d,%d", p.box[0], p.box[1], p.box[2], p.box[3]);
      text += b;
    }
    for (size_t k = 0; k < p.points.size(); k++) {
      std::snprintf(b, sizeof b, "%s%d,%d", k ? ";" : " sense=", p.points[k].first, p.points[k].second);
      text += b;
    }
  }
  return text;
}

}  // namespace sbm2
