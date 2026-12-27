#include "run_ahead.hpp"

#include <algorithm>
#include <cstring>

#include "readings.h"
#include "game/boss_watch.hpp"
#include "old_layout.hpp"
#include "path_pad.h"

namespace sbm2 {
namespace {

// A death holds P1 for 200 frames and more; a jump pad, a carry or a warp lets go within 75. So P1 held this long
// is dead, since the moment it was first held.
constexpr int kHeldIsDead = 90;

int word(const uint8_t* w, int at) { return w[at] | w[at + 1] << 8; }

// Which pad a move presses: its first pads, then a path walked cell by cell, pads (a bomb), a second path, and B for
// the remote bombs.
class Pads {
 public:
  explicit Pads(const SimReq& move) : move_(move), pads_(size_t(move.frames + 3), 0) {
    if (hasPath()) std::copy(move.pre.begin(), move.pre.begin() + long(std::min(move.pre.size(), pads_.size())), pads_.begin());
    else
      for (size_t i = 0; i < pads_.size(); i++) pads_[i] = move.pre.empty() ? 0 : move.pre[std::min(i, move.pre.size() - 1)];
  }

  // The pad of the run's frame `i`, chosen by where P1 is now. Every frame in turn.
  uint16_t choose(const uint8_t* w, int i) {
    if (i >= int(pads_.size())) return 0;
    if (hasPath() && i >= int(move_.pre.size())) pads_[size_t(i)] = walk(w, i);
    return pads_[size_t(i)];
  }

  int part() const { return part_; }
  const std::vector<uint16_t>& all() const { return pads_; }

 private:
  enum { FirstPath = 1, PadsBetween, SecondPath, RemoteBombs };

  bool hasPath() const { return !move_.path.empty(); }
  static int points(const std::vector<int16_t>& path) { return int(path.size() / 2); }

  uint16_t walk(const uint8_t* w, int i) {
    if (part_ == FirstPath) {
      const uint16_t pad = path_pad_w(w, move_.path.data(), points(move_.path), &at_, stuck_);
      // (no pad with points left: P1 is in the air)
      if (pad || at_ < points(move_.path) || (move_.post.empty() && move_.path2.empty())) return pad;
      part_ = PadsBetween;
      since_ = i;
    }
    if (part_ == PadsBetween) {
      if (i - since_ < int(move_.post.size())) return move_.post[size_t(i - since_)];
      part_ = SecondPath;
    }
    if (part_ == SecondPath) {
      const uint16_t pad = path_pad_w(w, move_.path2.data(), points(move_.path2), &at2_, stuck_);
      if (pad || at2_ < points(move_.path2) || !move_.detEnd) return pad;
      part_ = RemoteBombs;
      since_ = i;
    }
    // each press sets off the oldest one (docs/mechanics.md 10)
    constexpr int kEvery = 20, kHeld = 4;
    const int t = i - since_;
    return t < kEvery * move_.detEnd && t % kEvery < kHeld ? kPadB : 0;
  }

  const SimReq& move_;
  std::vector<uint16_t> pads_;
  int part_ = FirstPath, since_ = 0;
  int at_ = 0, at2_ = 0;
  int stuck_[3] = {1 << 20, 0, -1};  // path_pad_w's memory
};

// What a run has seen so far.
class Watch {
 public:
  Watch(const SimReq& move, const uint8_t* w, SimOut& out) : move_(move), w_(w), out_(out), rows_(move.frames + 1) {
    out.trace.assign(size_t(2 * rows_), 0);
    if (move.wantEnemies) out.etrace.assign(size_t(kEnemySlots * rows_), -1);
    if (move.wantBoss) out.btrace.assign(2 * move.bossBase.size() * size_t(rows_), 0);
    hearts_ = w[kHearts];
    stage_ = w[kStage];
    map_ = agent_map_sig(w);
    int16_t old[AG_BLASTS];  // (bombs that go off already are not this run's)
    int n = 0;
    agent_p1_blasts(w, &blastsSeen_, old, &n);
    lookAtCells(cell_, enemies_);
    trace(0);
  }

  bool held() const { return heldSince_ >= 0; }

  // After the logic of frame `i`: false when the run is over.
  bool look(int i) {
    trace(i);
    // (world 2's soft blocks grow back within a run: what changed on the way counts too)
    if (!out_.mapChanged && i % 4 == 0 && agent_map_sig(w_) != map_) out_.mapChanged = true;
    agent_p1_blasts(w_, &blastsSeen_, blasts_, &nblasts_);
    if (w_[kStage] != stage_) return over(kLeft);
    int16_t cell, enemies[AG_ESLOTS];
    lookAtCells(cell, enemies);
    if (agent_passed_through(cell_, cell, enemies_, enemies)) return over(i);
    cell_ = cell;
    std::memcpy(enemies_, enemies, sizeof enemies);
    const bool onExit = word(w_, kCell) == word(w_, kExit);
    if (!move_.allowHit && w_[kHearts] < hearts_) return over(onExit ? kLeft : i);
    hearts_ = std::max(hearts_, w_[kHearts]);
    if ((word(w_, kLock) & 0xF809) != 0x0801 || p1_on_pad(w_)) {
      heldSince_ = -1;
      return true;
    }
    if (onExit) return over(kLeft);
    if (heldSince_ < 0) heldSince_ = i;
    return i - heldSince_ < kHeldIsDead || over(heldSince_);
  }

  void finish(const Pads& pads) {
    out_.pads.assign(pads.all().begin(), pads.all().begin() + rows_);
    agent_enemies(w_, &out_.enemies, &out_.hp);
    out_.enemyMask = agent_enemy_mask(w_);
    out_.px = uint16_t(word(w_, kX) + word(w_, kOriginX));
    out_.py = uint16_t(word(w_, kY) + word(w_, kOriginY));
    out_.ph = pads.part();
    out_.mapSig = agent_map_sig(w_);
    out_.mapChanged = out_.mapChanged || out_.mapSig != map_;
    for (uint16_t boss : move_.bossBase) out_.bossHp += word(w_, boss + 0x20);
    out_.blasts.assign(blasts_, blasts_ + nblasts_);
  }

 private:
  static constexpr int kStage = 0x1A, kX = 0x8010, kY = 0x8018, kLock = 0x8052, kCell = 0x80A8, kHearts = 0x80EF;
  static constexpr int kExit = 0x5D72, kOriginX = 0x5F01, kOriginY = 0x5EFB;
  static constexpr int kLeft = -2;

  bool over(int dead) {
    out_.dead = dead;
    return false;
  }

  void lookAtCells(int16_t& cell, int16_t* enemies) const {
    cell = agent_p1_cell(w_);
    agent_contact_cells(w_, enemies);
  }

  void trace(int i) {
    if (i >= rows_) return;
    out_.trace[size_t(2 * i)] = int16_t(word(w_, kX) + word(w_, kOriginX));
    out_.trace[size_t(2 * i + 1)] = int16_t(word(w_, kY) + word(w_, kOriginY));
    if (move_.wantEnemies) agent_enemy_cells(w_, &out_.etrace[size_t(kEnemySlots * i)]);
    if (move_.wantBoss)
      for (size_t b = 0; b < move_.bossBase.size(); b++) {
        int16_t* at = &out_.btrace[2 * (move_.bossBase.size() * size_t(i) + b)];
        agent_boss_xy(w_, move_.bossBase[b], &at[0], &at[1]);
      }
  }

  const SimReq& move_;
  const uint8_t* w_;
  SimOut& out_;
  const int rows_;
  uint8_t hearts_, stage_;
  uint64_t map_, blastsSeen_ = 0;
  int16_t cell_, enemies_[AG_ESLOTS];
  int16_t blasts_[AG_BLASTS];
  int nblasts_ = 0;
  int heldSince_ = -1;
};

}  // namespace

void RunAhead::run(const std::vector<SimReq>& requests, std::vector<SimOut>& results) {
  results.assign(requests.size(), {});
  boss_watch::Watcher* const watcher = boss_watch::watcher;
  boss_watch::watcher = nullptr;
  game::use(copy_, unseen_);
  for (size_t k = 0; k < requests.size(); k++) {
    const SimReq& move = requests[k];
    copy_ = live_;
    write_old_layout(copy_.state, copy_.wram);
    Pads pads(move);
    Watch watch(move, copy_.wram, results[k]);
    uint16_t pad = pads.choose(copy_.wram, 0);
    // The last frame's pad is chosen, but not played: what counts is where the frame before it left things. A run in
    // which P1 is held goes on until it is clear why.
    for (int i = 0; i + 1 < move.frames || watch.held();) {
      game::end_frame(pad);
      game::run_logic();
      write_old_layout(copy_.state, copy_.wram);
      i++;
      frames_++;
      pad = pads.choose(copy_.wram, i);
      if (!watch.look(i) || (i >= move.frames && !watch.held())) break;
    }
    watch.finish(pads);
    runs_++;
  }
  game::use(live_, picture_);
  boss_watch::watcher = watcher;
}

}  // namespace sbm2
