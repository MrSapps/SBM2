#include "run_ahead.hpp"

#include <algorithm>

#include "game/boss_watch.hpp"
#include "path_pad.hpp"
#include "readings.hpp"

namespace sbm2 {
namespace {

// A death holds P1 for 200 frames and more; a jump pad, a carry or a warp lets go within 75. So P1 held this long
// is dead, since the moment it was first held.
constexpr int kHeldIsDead = 90;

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
  uint16_t choose(const GameState& g, int i) {
    if (i >= int(pads_.size())) return 0;
    if (hasPath() && i >= int(move_.pre.size())) pads_[size_t(i)] = walk(g, i);
    return pads_[size_t(i)];
  }

  int part() const { return part_; }
  const std::vector<uint16_t>& all() const { return pads_; }

 private:
  enum { FirstPath = 1, PadsBetween, SecondPath, RemoteBombs };

  bool hasPath() const { return !move_.path.empty(); }
  static int points(const std::vector<int16_t>& path) { return int(path.size() / 2); }

  uint16_t walk(const GameState& g, int i) {
    if (part_ == FirstPath) {
      const uint16_t pad = pathPad(g, move_.path.data(), points(move_.path), &at_, stuck_);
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
      const uint16_t pad = pathPad(g, move_.path2.data(), points(move_.path2), &at2_, stuck_);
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
  int stuck_[3] = {1 << 20, 0, -1};  // pathPad's memory
};

// What a run has seen so far.
class Watch {
 public:
  Watch(const SimReq& move, const GameState& g, SimOut& out) : move_(move), g_(g), out_(out), rows_(move.frames + 1) {
    out.trace.assign(size_t(2 * rows_), 0);
    if (move.wantEnemies) out.etrace.assign(size_t(kEnemySlots * rows_), -1);
    if (move.wantBoss) out.btrace.assign(2 * move.bossRecords.size() * size_t(rows_), 0);
    hearts_ = hearts();
    stage_ = g.stage.number;
    map_ = mapSignature(g);
    std::vector<int16_t> old;  // (bombs that go off already are not this run's)
    startedBlasts(g, blastsSeen_, old);
    cell_ = playerCell(g);
    enemies_ = contactCells(g);
    trace(0);
  }

  bool held() const { return heldSince_ >= 0; }

  // After the logic of frame `i`: false when the run is over.
  bool look(int i) {
    trace(i);
    // (world 2's soft blocks grow back within a run: what changed on the way counts too)
    if (!out_.mapChanged && i % 4 == 0 && mapSignature(g_) != map_) out_.mapChanged = true;
    startedBlasts(g_, blastsSeen_, out_.blasts);
    if (g_.stage.number != stage_) return over(kLeft);
    const int16_t cell = playerCell(g_);
    const EnemyCells enemies = contactCells(g_);
    if (passedThrough(cell_, cell, enemies_, enemies) >= 0) return over(i);
    cell_ = cell;
    enemies_ = enemies;
    const bool onExit = playerOne(g_).cell == g_.exit.gate_cell;
    if (!move_.allowHit && hearts() < hearts_) return over(onExit ? kLeft : i);
    hearts_ = std::max(hearts_, hearts());
    if ((playerOne(g_).status & 0xF809) != 0x0801 || onSpringPad(g_)) {
      heldSince_ = -1;
      return true;
    }
    if (onExit) return over(kLeft);
    if (heldSince_ < 0) heldSince_ = i;
    return i - heldSince_ < kHeldIsDead || over(heldSince_);
  }

  void finish(const Pads& pads) {
    out_.pads.assign(pads.all().begin(), pads.all().begin() + rows_);
    const EnemyCount count = countEnemies(g_);
    out_.enemies = count.enemies;
    out_.hp = count.hitPoints;
    out_.enemyMask = enemyMask(g_);
    out_.px = uint16_t(playerAt(g_).x);
    out_.py = uint16_t(playerAt(g_).y);
    out_.ph = pads.part();
    out_.mapSig = mapSignature(g_);
    out_.mapChanged = out_.mapChanged || out_.mapSig != map_;
    for (const int boss : move_.bossRecords) out_.bossHp += g_.boss.records[boss].hit_points;
  }

 private:
  static constexpr int kLeft = -2;

  bool over(int dead) {
    out_.dead = dead;
    return false;
  }

  uint8_t hearts() const { return playerOne(g_).kit.hearts; }

  void trace(int i) {
    if (i >= rows_) return;
    const Pixels at = playerAt(g_);
    out_.trace[size_t(2 * i)] = int16_t(at.x);
    out_.trace[size_t(2 * i + 1)] = int16_t(at.y);
    if (move_.wantEnemies) {
      const EnemyCells cells = enemyCells(g_);
      std::copy(cells.begin(), cells.end(), out_.etrace.begin() + kEnemySlots * i);
    }
    if (move_.wantBoss)
      for (size_t b = 0; b < move_.bossRecords.size(); b++) {
        const Pixels boss = bossAt(g_, move_.bossRecords[b]);
        int16_t* to = &out_.btrace[2 * (move_.bossRecords.size() * size_t(i) + b)];
        to[0] = int16_t(boss.x), to[1] = int16_t(boss.y);
      }
  }

  const SimReq& move_;
  const GameState& g_;
  SimOut& out_;
  const int rows_;
  uint8_t hearts_;
  uint16_t stage_;
  uint64_t map_, blastsSeen_ = 0;
  int16_t cell_;
  EnemyCells enemies_;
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
    Pads pads(move);
    Watch watch(move, copy_, results[k]);
    uint16_t pad = pads.choose(copy_, 0);
    // The last frame's pad is chosen, but not played: what counts is where the frame before it left things. A run in
    // which P1 is held goes on until it is clear why.
    for (int i = 0; i + 1 < move.frames || watch.held();) {
      game::end_frame(pad);
      game::run_logic();
      i++;
      frames_++;
      pad = pads.choose(copy_, i);
      if (!watch.look(i) || (i >= move.frames && !watch.held())) break;
    }
    watch.finish(pads);
    runs_++;
  }
  game::use(live_, picture_);
  boss_watch::watcher = watcher;
}

}  // namespace sbm2
