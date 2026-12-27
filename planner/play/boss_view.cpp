#include "boss_view.hpp"

#include <algorithm>
#include <cstdio>

#include "wram.hpp"

namespace sbm2 {
namespace {

constexpr size_t kMostParts = 64, kMostPoints = 40;
constexpr int kStage = 0x1A, kOriginX = 0x5F01, kOriginY = 0x5EFB;
constexpr int kX = 0x11, kY = 0x14, kHp = 0x20, kFlash = 0x26;    // fields of a record
constexpr int kFirstRecord = 0x1000, kRecordsEnd = 0x1800;

}  // namespace

BossView::Part* BossView::part(uint16_t record) {
  for (Part& p : now_)
    if (p.record == record) return &p;
  if (now_.size() == kMostParts) return nullptr;
  now_.push_back({record});
  return &now_.back();
}

void BossView::tests_contact(uint16_t record, uint32_t box) {
  Part* p = part(record);
  if (!p) return;
  for (unsigned k = 0; k < 4; k++) p->box[k] = int16_t(wram::rom16(box + 2 * k)) - 0x1000;
  p->hasBox = true;
}

void BossView::looks_for_flames(uint16_t record) { looking_ = record; }

void BossView::looks_at(uint16_t x, uint16_t y) {
  if (looking_ < kFirstRecord || looking_ >= kRecordsEnd) return;
  Part* p = part(uint16_t(looking_));
  if (!p) return;
  if (p->points.size() < kMostPoints)
    p->points.push_back({int16_t(int16_t(x) - number(looking_ + kX)), int16_t(int16_t(y) - number(looking_ + kY))});
  p->hurt = word(looking_ + kFlash) != 0;
}

void BossView::nextFrame() {
  before_ = std::move(last_);
  last_ = std::move(now_);
  now_.clear();
}

std::string BossView::lines() const {
  const int stage = w_[kStage];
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
    int x = number(p.record + kX);
    if (x >= 0x100) x -= 0x100;  // (it blinks by going off the screen)
    std::snprintf(b, sizeof b, "%sboss base=%04X state=%06X x=%d y=%d hp=%d hurt=%d", text.empty() ? "" : "\n", p.record,
                  unsigned(word(p.record) | w_[p.record + 2] << 16), x + number(kOriginX), number(p.record + kY) + number(kOriginY),
                  word(p.record + kHp), p.hurt);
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
