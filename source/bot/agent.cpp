#include "agent.hpp"

#include <memory>
#include <algorithm>
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <functional>
#include <queue>

#include "readings.hpp"
#include "blast.hpp"
#include "capture.hpp"
#include "enemies.hpp"

namespace sbm2 {

namespace {

// A blast from (bc,br) would burn a wanted item P1 can walk to (flames burn
// items). An item can come out after the move was planned: the move stops.
bool burnsWanted(const World& w, int bc, int br, int range, bool pierce) {
  std::vector<uint8_t> in(size_t(w.cols * w.rows), 0);
  bool any = false;
  for (const Cell& x : blastCells(w, bc, br, range, pierce)) {
    if (x.c == bc && x.r == br) continue;  // (one under the bomb: P1 picks it up placing it)
    for (const Item& it : w.items)
      if (it.c == x.c && it.r == x.r && (wantedItem(it.kind, w.p) || gloveWanted(it.kind, w))) in[size_t(x.r * w.cols + x.c)] = 1, any = true;
  }
  if (!any || !w.inside(w.p.col(), w.p.row())) return false;
  std::vector<uint8_t> seen(in.size(), 0);
  std::vector<int> q{w.p.row() * w.cols + w.p.col()};
  seen[size_t(q[0])] = 1;
  for (size_t h = 0; h < q.size(); h++) {
    if (in[size_t(q[h])]) return true;
    for (auto& d : {std::pair<int, int>{0, -1}, {0, 1}, {-1, 0}, {1, 0}}) {
      int c = q[h] % w.cols + d.first, r = q[h] / w.cols + d.second;
      if (!w.inside(c, r) || seen[size_t(r * w.cols + c)] || !walkableClass(w.at(c, r)) || w.bombAt(c, r)) continue;
      seen[size_t(r * w.cols + c)] = 1;
      q.push_back(r * w.cols + c);
    }
  }
  return false;
}

constexpr int kWalkFPT = 22;     // frames per cell budgeted for a walk (P1 ~16-20)
constexpr int kNewFuse = 150;    // a fresh bomb's fuse
constexpr int kTail = 60;        // frames past the commit the oracle must also live
// A boss fight: moves must live this long past their end (5-8: a trap's
// cover at (2,5) lived its 60 frames; the body's sweep, which spans the
// arena's width over rows 2-7, came 200 frames later and every way out
// within reach was too late).
constexpr int kBossTail = 180;
// A chaser near: the same. 4-2, seed 0: trap covers at the end of a dead
// end lived their 60 frames, then the 0x93 walked up the one way out and
// every move died (P1 lost a heart; before pass-throughs counted as
// deaths, it walked through the 0x93).
constexpr int kChaseNear = 12;   // cells (Manhattan) from P1
constexpr int kStuckFrames = 480;
// Stuck: so many options are tried with long waits, and at the cost of a heart.
constexpr int kFarCovers = 24;
constexpr size_t kLateOptions = 8, kHitOptions = 6;
// So long without a move is stuck: longer than it waits anywhere on the way to
// a clear (six whole games: up to 1780, two real jams aside). In a stage where the usual way has failed once, less is enough.
constexpr int kStuckFirst = 1800;
constexpr int kStuckNoHeart = 1200;  // (with no heart to lose the wait itself is the risk: 3-2, caught after 1480)
constexpr int kLateSeconds = 110;    // on the clock, of about 260 (not at bosses): the usual way has failed too
constexpr int kLongWaitEvery = 240;  // the long waits are run this often at most
// A throw (5-8 form 2): frames from the bomb's placing A to the release
// (A, 2 off, A held for the lift, A + the way to face), and the flight.
constexpr int kLiftFrames = 20, kThrowFrames = 13;
// The thrown bomb's offset from P1 (world px, P1 at its cell's centre) on
// frame j (1-based) after the release, measured in 5-8: down / left; up mirrors down about 16 px above P1, right
// mirrors left. di: 0 up, 1 down, 2 left, 3 right.
void throwOffset(int di, int j, int& dx, int& dy) {
  static const int down[12] = {-16, -16, -4, 6, 15, 23, 30, 36, 41, 44, 46, 48};
  static const int left[13][2] = {{-4, -14}, {-4, -14}, {-8, -19}, {-12, -23}, {-16, -26}, {-20, -28}, {-24, -31},
                                  {-28, -33}, {-32, -34}, {-36, -35}, {-40, -29}, {-44, -21}, {-48, -12}};
  if (di < 2) {
    int v = down[std::min(j, 12) - 1];
    dx = 0, dy = di == 1 ? v : -32 - v;
  }
  else {
    const int* p = left[std::min(j, 13) - 1];
    dx = di == 2 ? p[0] : -p[0], dy = p[1];
  }
}  // survive on one cell this long: move off it
constexpr int kSettle = 20;
constexpr int kIdleTrim = 120;  // frames of standing at a walk's end worth cutting
// Frames played on past a remote bomb's last B before the next decision:
// the blast is out by then and the next move is planned (and run) with its
// flames burning. Was 30 + kFlameFrames: P1 stood in cover 70 frames after
// every remote bomb (user, whole game: "waits a long time when it arrives").
constexpr int kAfterB = 6;
constexpr int kRideProbe = 360;  // frames a ride may take (3-5's subs: ~170-250)
const int kDirs[4][2] = {{0, -1}, {0, 1}, {-1, 0}, {1, 0}};

// Walking steps along waypoints (cell centres): a step to a cell further
// than the next one is a jump or a ride (kSpringFrames, ~4 steps; 3-1:
// a 40-frame walk over a pad ended in the air, by the 0x98 it landed on).
bool hasJump(const std::vector<int16_t>& wp);
int wpSteps(const std::vector<int16_t>& wp) {
  int n = 0;
  for (size_t i = 2; i + 1 < wp.size(); i += 2) {
    int d = std::abs((wp[i] & ~kWpFlags) - (wp[i - 2] & ~kWpFlags)) / 16 + std::abs(wp[i + 1] - wp[i - 1]) / 16;
    n += (wp[i] & kLaneEnd) ? laneFrames(d - 1) / kWalkFPT : d > 1 ? kSpringFrames / kWalkFPT : 1;
  }
  return n;
}
bool hasJump(const std::vector<int16_t>& wp) { return wpSteps(wp) > int(wp.size() / 2) - 1; }

// Cells P1 can walk now: soft blocks, bombs (but its own cell) and flames
// are not.
struct Grid {
  const World& w;
  int pc, pr;
  bool ridesOn = false;  // (kRideOn)
  explicit Grid(const World& world) : w(world), pc(world.p.x / 16), pr(world.p.y / 16) {}
  int idx(int c, int r) const { return r * w.cols + c; }
  bool open(int c, int r, int fromC = -1, int fromR = -1) const {
    if (!w.inside(c, r)) return false;
    char t = w.at(c, r);
    if (c == fromC && r == fromR) return true;
    if (t == '*' || t == 'b') return false;
    if (w.bombAt(c, r)) return false;
    // (with softpass P1 walks through soft blocks, as goap.cpp's walkable:
    // 5-4, the way up column 28 was the soft (28,9); the plan went through
    // it, the agent's routes never did: 20000 frames closing in, time up)
    if (breakable(t)) return w.p.softpass != 0 && !w.trapAt(c, r);
    return walkableClass(t);
  }
  // The cells a step from (c,r) reaches: its neighbours P1 can walk (or
  // spring pads), or from a pad only its jumps' landings (goap.hpp).
  template <class F>
  void steps(int c, int r, int c0, int r0, F f) const {
    int land[kMaxJumps][2], nj = jumps(w, c, r, land);
    if (nj >= 0) {
      for (int i = 0; i < nj; i++) f(land[i][0], land[i][1], kSpringFrames / kWalkFPT);
      return;
    }
    for (auto& d : kDirs) {
      int nc = c + d[0], nr = r + d[1];
      if (w.inside(nc, nr) && (w.at(nc, nr) == 'S' || open(nc, nr, c0, r0))) f(nc, nr, 1);
    }
    int ln[4][3], nl = lanes(w, c, r, ln);  // (and a lane's ride, from its end)
    for (int i = 0; i < nl; i++) f(ln[i][0], ln[i][1], laneFrames(ln[i][2]) / kWalkFPT);
  }
  // Shorten a cell path to n cells, but never to end on a pad or a jump-pad
  // object's cell (P1 is thrown on: 3-6, a walk cut on (5,13) bounced
  // there); up to the next cell P1 can stop on.
  void cut(std::vector<int>& p, size_t n) const {
    while (n < p.size() && throwsP1(p[n - 1])) n++;
    if (p.size() > n) p.resize(n);
  }
  bool throwsP1(int k) const { int l[kMaxJumps][2]; return jumps(w, k % w.cols, k / w.cols, l) >= 0; }
  // BFS from (c0,r0): dist (-1 unreachable) and prev cell index. A pad is
  // passed through, never a place to stop: its dist stays -1.
  void bfs(int c0, int r0, std::vector<int>& dist, std::vector<int>& prev) const {
    dist.assign(size_t(w.cols * w.rows), -1);
    prev.assign(size_t(w.cols * w.rows), -1);
    if (!w.inside(c0, r0)) return;
    // (Dijkstra: jumps and lane rides cost more than a step; a lane's far
    // end is walked to when that is shorter)
    using QE = std::pair<int, int>;
    std::priority_queue<QE, std::vector<QE>, std::greater<QE>> q;
    q.push({0, idx(c0, r0)});
    dist[size_t(idx(c0, r0))] = 0;
    while (!q.empty()) {
      auto [dk, k] = q.top();
      q.pop();
      if (dk != dist[size_t(k)]) continue;
      int c = k % w.cols, r = k / w.cols;
      steps(c, r, c0, r0, [&, dk = dk, k = k](int nc, int nr, int cost) {
        int j = idx(nc, nr);
        if (dist[size_t(j)] >= 0 && dist[size_t(j)] <= dk + cost) return;
        dist[size_t(j)] = dk + cost;
        prev[size_t(j)] = k;
        q.push({dk + cost, j});
      });
    }
    for (int k = 0; k < w.cols * w.rows; k++)
      if (dist[size_t(k)] > 0 && throwsP1(k)) dist[size_t(k)] = -1;
  }
  std::vector<int> pathTo(const std::vector<int>& prev, int c0, int r0, int c, int r) const {
    std::vector<int> cells;
    for (int k = idx(c, r); k >= 0; k = prev[size_t(k)]) {
      cells.push_back(k);
      if (k == idx(c0, r0)) break;
    }
    std::reverse(cells.begin(), cells.end());
    return cells;
  }
  // Waypoints (cell centres) for a cell path; the first is the start cell,
  // so P1 lines up before it turns.
  std::vector<int16_t> waypoints(const std::vector<int>& cells) const {
    std::vector<int16_t> wp;
    for (size_t i = 0; i < cells.size(); i++) {
      int k = cells[i], p = i ? cells[i - 1] : -1;
      bool hold = p >= 0 && jumpHeld(w, p % w.cols, p / w.cols, k % w.cols, k / w.cols);
      bool ride = p >= 0 && (rideableAt(w, p % w.cols, p / w.cols) || rideDock(w, p % w.cols, p / w.cols));
      bool lane = p >= 0 && w.at(p % w.cols, p / w.cols) == 'L' &&
                  std::abs(k % w.cols - p % w.cols) + std::abs(k / w.cols - p / w.cols) > 1;
      // (P1 starts on a platform out over its lane: the step off is a lane
      // step too, held toward the end; as a plain step, riding, nothing was
      // pressed. 4-4, seed 2: a kill's move ended on the platform; it shuttled
      // P1 between (3,10) and (4,10) for 18000 frames, the timer ran out.)
      lane |= i == 1 && w.p.ride && !walkableClass(w.at(p % w.cols, p / w.cols)) && w.at(k % w.cols, k / w.cols) == 'L';
      wp.push_back(int16_t(((k % w.cols) * 16 + 8) | (hold ? kJumpHold : 0) | (ride ? ridesOn ? kRideEnd | kRideOn : kRideEnd : 0) | (lane ? kLaneEnd : 0)));
      wp.push_back(int16_t((k / w.cols) * 16 + 8));
    }
    return wp;
  }
  // Route to (tc,tr) where soft blocks cost extra (bombed on the way): the
  // cells, start first.
  // avoidIn: (from, block) entries into a soft block not to take, and
  // (from, landing) jumps.
  std::vector<int> softRoute(int tc, int tr, const std::set<int>& avoid = {},
                             const std::set<std::pair<int, int>>& avoidIn = {}) const {
    size_t n = size_t(w.cols * w.rows);
    std::vector<int> d(n, INT_MAX), prev(n, -1);
    using QE = std::pair<int, int>;
    std::priority_queue<QE, std::vector<QE>, std::greater<QE>> q;
    d[size_t(idx(pc, pr))] = 0;
    q.push({0, idx(pc, pr)});
    while (!q.empty()) {
      auto [g, k] = q.top();
      q.pop();
      if (g != d[size_t(k)]) continue;
      int c = k % w.cols, r = k / w.cols;
      int land[kMaxJumps][2], nj = jumps(w, c, r, land);
      int ln[4][3], nl = nj >= 0 ? 0 : lanes(w, c, r, ln);
      for (int di = 0; di < (nj >= 0 ? nj : 4 + nl); di++) {
        auto& dd = kDirs[di % 4];
        int nc = c + dd[0], nr = r + dd[1];
        int cost;
        if (nj >= 0) {
          nc = land[di][0], nr = land[di][1];
          cost = kSpringFrames / kWalkFPT;
          if (avoidIn.count({k, idx(nc, nr)})) continue;
        }
        else if (di >= 4) {
          nc = ln[di - 4][0], nr = ln[di - 4][1];
          cost = laneFrames(ln[di - 4][2]) / kWalkFPT;
          if (avoidIn.count({k, idx(nc, nr)})) continue;
        }
        else if (!w.inside(nc, nr)) continue;
        else if (breakable(w.at(nc, nr))) {
          if (avoid.count(idx(nc, nr)) || avoidIn.count({k, idx(nc, nr)})) continue;
          cost = 10;
        }
        else if (w.at(nc, nr) == 'S' || open(nc, nr, pc, pr)) cost = 1;
        else continue;
        int nk = idx(nc, nr);
        if (g + cost < d[size_t(nk)]) {
          d[size_t(nk)] = g + cost;
          prev[size_t(nk)] = k;
          q.push({g + cost, nk});
        }
      }
    }
    if (d[size_t(idx(tc, tr))] == INT_MAX) return {};
    return pathTo(prev, pc, pr, tc, tr);
  }
};

bool covers(const World& w, int bc, int br, int c, int r) {
  for (const Cell& x : blastCells(w, bc, br, w.p.fire, w.p.pierce))
    if (x.c == c && x.r == r) return true;
  return false;
}

}  // namespace

Live readLive(const GameState& g) {
  Live l;
  const ObjectRecord& p1 = playerOne(g);
  int t0 = tileAt(g, 0, 0);
  bool hard = (t0 >= 0xC3 && t0 <= 0xCF) || (t0 >= 0xD0 && t0 <= 0xEF);
  l.inStage = hard && !(g.mode.flags & 0x8000) && (p1.state & 0xF000) == 0x9000;
  l.locked = (p1.status & 1) || g.player.held != 0;  // (intros)
  l.px = uint16_t(playerAt(g).x);
  l.py = uint16_t(playerAt(g).y);
  // Held by a spring pad (docs/mechanics.md 5): the way held when it lets go
  // is the jump, so decide (nothing held bounces in place, forever).
  int c = (l.px & 0x1FF) / 16, r = (l.py & 0x1FF) / 16;
  if (p1.status == 0x0801 && tileAt(g, c, r) == 0x4C) l.locked = false;
  const EnemyCount count = countEnemies(g);
  l.enemies = count.enemies;
  l.hp = count.hitPoints;
  l.enemyMask = enemyMask(g);
  l.mapSig = mapSignature(g);
  return l;
}

void noteRemotes(const World& w, std::vector<int>& order) {
  std::vector<int> now;
  for (const Bomb& b : w.bombs)
    if (b.remote && !b.enemyOwned && w.inside(b.c, b.r)) now.push_back(b.r * w.cols + b.c);
  order.erase(std::remove_if(order.begin(), order.end(),
                             [&](int k) { return std::find(now.begin(), now.end(), k) == now.end(); }),
              order.end());
  for (int k : now)
    if (std::find(order.begin(), order.end(), k) == order.end()) order.push_back(k);
}

bool remoteTrigger(const World& w, const std::vector<int>& order, std::vector<uint8_t>* blast, bool needEnemy, bool gateOk) {
  if (order.empty()) return false;
  std::vector<uint8_t> in(size_t(w.cols * w.rows), 0);
  // The oldest, and every bomb of P1's its blast reaches (they go too).
  std::vector<int> q{order[0]}, fired{order[0]};
  while (!q.empty()) {
    int k = q.back();
    q.pop_back();
    const Bomb* b = w.bombAt(k % w.cols, k / w.cols);
    for (const Cell& x : blastCells(w, k % w.cols, k / w.cols, b ? b->range : w.p.fire, b ? b->pierce : w.p.pierce)) {
      int j = x.r * w.cols + x.c;
      in[size_t(j)] = 1;
      const Bomb* o = w.bombAt(x.c, x.r);
      if (o && !o->enemyOwned && std::find(fired.begin(), fired.end(), j) == fired.end()) fired.push_back(j), q.push_back(j);
    }
  }
  auto hit = [&](int c, int r) { return w.inside(c, r) && in[size_t(r * w.cols + c)]; };
  // P1 clear of every remote bomb of its own, not just the oldest: one
  // already going off still reads as the oldest, and B then sets off the
  // next (2-3: a second press for (8,6) set off the bomb P1 stood on).
  std::vector<uint8_t> any = in;
  for (int k : order) {
    const Bomb* b = w.bombAt(k % w.cols, k / w.cols);
    for (const Cell& x : blastCells(w, k % w.cols, k / w.cols, b ? b->range : w.p.fire, b ? b->pierce : w.p.pierce))
      any[size_t(x.r * w.cols + x.c)] = 1;
  }
  // (for survive's way out: every remote's blast, the cells P1 must be clear
  // of for the press; 5-6, seed 1: out of the oldest's alone, P1 sat in the
  // (9,10) bomb's row, B never went, 20000 frames behind its own traps)
  if (blast) *blast = any;
  // (the flame kills by the cell under P1's point; P1 stands
  // still for the press, so a few px of margin: with 7, 1 px off centre
  // beside the blast never counted as clear, 3-6 sat 40000 frames boxed in
  // by its own trap)
  for (int dx : {-4, 4})
    for (int dy : {-4, 4}) {
      int c = (w.p.x + dx) / 16, r = (w.p.y + dy) / 16;
      if (w.inside(c, r) && any[size_t(r * w.cols + c)]) return false;
    }
  // (gateOk: P1 stuck behind it, the gate's enemies are the lesser cost;
  // 3-3, whole game: a trap at (5,7), the one way down, lit column 5 up to
  // the gate (5,3); never set off, 14000 frames, a hit, then a death)
  if (!gateOk && w.hasGate && hit(w.gateC, w.gateR)) return false;
  // (the glove too, where it is wanted: 5-7, seed 2, its block broke after
  // the bomb meant to break it was laid, and the trap set that bomb off on
  // an enemy over the bare glove; 5-8's form 2 is hurt only by throws)
  // (any of P1's remote bombs, as for P1 above: B may set off a newer one
  // than the oldest; 5-7, seed 2: a trap's B set off (6,4) over the glove)
  // (stuck behind it, a power-up is let burn too, not 5-7's glove that 5-8
  // needs: 2-5, the trap (10,7) over the item (10,9) it walled off; 22000
  // frames waiting for a blast, the timer)
  for (const Item& it : w.items)
    if (((wantedItem(it.kind, w.p) && !gateOk) || gloveWanted(it.kind, w)) && w.inside(it.c, it.r) && any[size_t(it.r * w.cols + it.c)])
      return false;
  if (!needEnemy) return true;
  for (const Enemy& e : w.enemies) {
    if (!e.type || (e.type & 0x40) || isThrower(e.type) || e.type == 0x8F || e.dormant() || e.hidden() || e.flashing() || e.offscreen) continue;
    if (w.intro && e.type >= 0xA4 && e.type <= 0xA8) continue;  // (no flame check in the intro)
    if (hit(e.col(), e.row())) return true;
  }
  // A boss: one of the points it looks for flames under this frame (an
  // empty list: it senses nothing now, a blast would be wasted).
  for (const BossObj& b : w.bosses) {
    if (b.hp <= 0 || b.hurt) continue;
    for (const auto& sp : b.sense)
      if (hit((b.x + sp.first) >> 4, (b.y + sp.second) >> 4)) return true;
  }
  return false;
}

bool Agent::moveBurns(const World& cw, uint16_t pad) {
  if (pad & kPadB) {
    // B sets off the oldest remote bomb, but one already going off still
    // reads as the oldest, and B then sets off the next (5-7, seed 2: the
    // (10,5) trap was blowing; the B meant for it set off (6,4) over the
    // glove): any of P1's remote bombs.
    noteRemotes(cw, remoteOrder_);
    for (int k : remoteOrder_) {
      const Bomb* b = cw.bombAt(k % cw.cols, k / cw.cols);
      if (b && burnsWanted(cw, b->c, b->r, b->range, b->pierce)) return true;
    }
    return false;
  }
  if ((pad & kPadA) && cw.p.bombs > 0 && !cw.bombAt(cw.p.col(), cw.p.row()) && !cw.p.remote)
    return burnsWanted(cw, cw.p.col(), cw.p.row(), cw.p.fire, cw.p.pierce);
  return false;
}

int Agent::trapCheck(const World& tw) {
  noteRemotes(tw, remoteOrder_);
  if (remoteOrder_.empty()) return 0;
  // (on a spring pad B is the held jump, not the remote: 3-6 pressed it
  // 180 times on (5,21) and the trap never went off)
  if (tw.inside(tw.p.col(), tw.p.row()) && tw.at(tw.p.col(), tw.p.row()) == 'S') return 0;
  if (remoteTrigger(tw, remoteOrder_)) return 1;
  bool stale = tw.frame - trapSince_ > kTrapWait;
  if ((stale || trapStuck_) && remoteTrigger(tw, remoteOrder_, nullptr, false, trapStuck_)) return 2;
  return 0;
}

void Agent::learnSpeed(const SimReq& q, const SimOut& r) {
  if (q.post.empty() || !q.pre.empty() || q.path.size() < 6) return;
  int cells = int(q.path.size() / 2) - 1;
  for (size_t f = 0; f < r.pads.size(); f++)
    if (r.pads[f] & kPadA) {
      if (r.dead < 0 || r.dead > int(f)) fpc_ = 0.5 * fpc_ + 0.5 * double(f) / cells;
      return;
    }
}

void Agent::log(const std::string& s) {
  char b[32];
  std::snprintf(b, sizeof b, "%6d ", frame_);
  log_ += b + s + "\n";
}

std::string Agent::takeLog() {
  std::string s;
  s.swap(log_);
  return s;
}

void Agent::watchLag(const GameState& g) {
  int t = g.frame.shown;
  if (lastTick_ >= 0) {
    int d = (t - lastTick_) & 0xFFFF;
    if (d <= 2) {
      lagReal_ += 1, lagLogic_ += d;
      if (lagReal_ >= 256) {
        if (lagLogic_ > 0) eScale_ = std::clamp(lagReal_ / lagLogic_, 1.0, 4.0);
        lagReal_ *= 0.5, lagLogic_ *= 0.5;
      }
    }
  }
  lastTick_ = t;
}

// (throwOnly bosses: their sense points are no use to traps or timed blasts)
void dropFlameSense(std::vector<BossObj>& bs) {
  for (BossObj& b : bs)
    if (throwOnly(b)) b.sense.clear();
}

// A boss in a move that senses nothing (e.g. 1-8's leap) still has its
// points: the last ones seen, so the goal stays and P1 gets in place.
void Agent::noteBosses(World& w) {
  dropFlameSense(w.bosses);
  senseStale_ = false;
  bool sensing = false;
  for (BossObj& b : w.bosses) {
    if (!b.sense.empty()) senseMem_[b.record] = b.sense, sensing = true;
    else if (b.hp > 0 && senseMem_.count(b.record)) b.sense = senseMem_[b.record], senseStale_ = true;
  }
  senseStale_ &= !sensing;
}

uint16_t Agent::frame(const GameState& g, int frame, Oracle& o, const char* extra) {
  frame_ = frame;
  watchLag(g);
  Live live = readLive(g);
  if (!live.inStage || live.locked) {
    if (committed() && !live.inStage) pads_.clear();
    if (committed() && live.locked) {  // (a lock the oracle saw coming: play on)
      if (at_ < int(pads_.size())) return pads_[size_t(at_++)];
    }
    return 0;
  }
  if (g.mode.lives < lives_) usualFailed_ = true, movedAt_ = frame;  // (again the same way is the same end)
  lives_ = g.mode.lives;
  secondsLeft_ = g.clock.minutes * 60 + g.clock.seconds;
  // Remote traps: an enemy in the oldest one's blast, P1 out of it: B now
  // (held 4 frames, P1 standing; then decide again: the move the oracle
  // played had that bomb in place).
  if (trapB_ > 0) {
    trapB_--;
    return kPadB;
  }
  if (trapCool_ > 0) trapCool_--;
  if (holdsRemote_ && trapCool_ == 0) {
    World tw = captureWorld(g, frame);
    if (extra && *extra) {  // (bosses: a trap goes off on a sense point too)
      World x;
      if (parseWorld("worldview 1\nsize 1 1\n" + std::string(extra) + "\nmap\n.\n", x)) tw.bosses = x.bosses;
      dropFlameSense(tw.bosses);
    }
    int why = trapCheck(tw);
    if (why == 2 && committed()) why = 0;  // (a stale one waits for the move to end)
    if (why == 1 && committed()) {
      if (!trapMidMove(o)) {
        log("trap: B now would end the move dead; it waits");
        trapCool_ = 8;
        why = 0;
      }
      else {
        int k = remoteOrder_[0];
        char b[128];
        std::snprintf(b, sizeof b, "trap: B sets off the remote bomb at (%d,%d) on an enemy, mid-move", k % tw.cols, k / tw.cols);
        log(b);
        trapCool_ = 24;
        return pads_[size_t(at_++)];
      }
    }
    if (why) {
      int k = remoteOrder_[0];
      char b[128];
      std::snprintf(b, sizeof b, "trap: B sets off the remote bomb at (%d,%d) %s", k % tw.cols, k / tw.cols,
                    why == 1 ? "on an enemy" : "(stale or in the way, P1 clear)");
      log(b);
      if (why == 2) {
        trapStuck_ = false, trapSince_ = frame;
        if (trapFor_ >= 0) {
          auto& ts = trapStale_[trapFor_];
          ts.first = frame - ts.second < 4 * kTrapWait ? ts.first + 1 : 1;
          ts.second = frame;
        }
      }
      pads_.clear();
      at_ = 0;
      trapB_ = 3;
      trapCool_ = 24;
      return kPadB;
    }
  }
  if (committed() && (pads_[size_t(at_)] & (kPadA | kPadB)) && moveBurns(captureWorld(g, frame), pads_[size_t(at_)])) {
    log("a bomb now would burn a wanted item: the move stops");
    pads_.clear();
    at_ = 0;
    return 0;
  }
  if (committed()) {
    int tx = trace_[size_t(2 * at_)], ty = trace_[size_t(2 * at_ + 1)];
    if (tx == int16_t(live.px) && ty == int16_t(live.py)) return pads_[size_t(at_++)];
    char b[160];
    std::snprintf(b, sizeof b, "off track at step %d of '%s': P1 (%d,%d), oracle (%d,%d); deciding again", at_,
                  what_.c_str(), live.px, live.py, tx, ty);
    log(b);
    pads_.clear();
  }
  World w = captureWorld(g, frame);
  if (extra && *extra) {  // (boss lines: parsed by the one snapshot parser)
    World x;
    if (parseWorld("worldview 1\nsize 1 1\n" + std::string(extra) + "\nmap\n.\n", x)) w.bosses = x.bosses;
  }
  noteBosses(w);
  for (const BossObj& b : w.bosses) live.bossHp += b.hp;
  if (!w.bosses.empty() && live.bossHp != lastBossHp_) {
    lastBossHp_ = live.bossHp;
    char b[96];
    std::snprintf(b, sizeof b, "boss hp %d (it %s)", live.bossHp, nameOf(w.bosses[0].does));
    log(b);
  }
  if (const char* e = std::getenv("SBM2_AGWORLDF"); e && frame >= std::atoi(e) && frame <= std::atoi(e) + 400) log(encodeWorld(w));
  decide(w, live, o);
  return committed() ? pads_[size_t(at_++)] : 0;
}

bool Agent::trapMidMove(Oracle& o) {
  const int kB = 4;  // (as trapB_: held 4 frames)
  SimReq q;
  q.pre.assign(kB, kPadB);
  q.pre.insert(q.pre.end(), pads_.begin() + at_, pads_.end());
  q.frames = int(q.pre.size()) + tail_;
  std::vector<SimOut> out;
  o.run({q}, out);
  sims_++;
  size_t n = q.pre.size();
  if (out.empty() || out[0].dead >= 0 || out[0].pads.size() < n || out[0].trace.size() < 2 * n) return false;
  pads_.assign(out[0].pads.begin(), out[0].pads.begin() + long(n));
  trace_.assign(out[0].trace.begin(), out[0].trace.begin() + long(2 * n));
  at_ = 0;
  return true;
}

// Oracle batch sizes: the first option alone (it is the best guess and
// usually lives), then wider. Runs in a batch go in parallel, so a lone
// first run spends no CPU on options that turn out not to be needed.
int rideEnd(const SimOut& r, int c, int rr) {
  const int kStill = 20;
  size_t nf = r.trace.size() / 2;
  bool on = false, left = false;  // (boarded: on the cell; then carried off it)
  for (size_t f = 0; f + kStill < nf; f++) {
    int x = r.trace[2 * f], y = r.trace[2 * f + 1];
    if (x / 16 == c && y / 16 == rr) on = true;
    else if (on && std::abs(x / 16 - c) + std::abs(y / 16 - rr) > 1) left = true;
    if (!left) continue;
    bool still = true;
    for (size_t g = f + 1; g <= f + kStill && still; g++) still = r.trace[2 * g] == x && r.trace[2 * g + 1] == y;
    if (still) return r.dead >= 0 && r.dead <= int(f + kStill) ? -1 : int(f);
  }
  return -1;
}

Agent::Cand Agent::Cand::after(int wait) const {
  Cand c = *this;
  c.req.pre.insert(c.req.pre.begin(), size_t(wait), 0);
  c.commit += wait;
  c.req.frames += wait;
  c.what += " (wait " + std::to_string(wait) + ")";
  return c;
}

static size_t batchSize(size_t n) { return n == 0 ? 1 : n == 1 ? 3 : 4; }

bool Agent::tryCands(std::vector<Cand>& cs, const Live& live, Oracle& o, size_t maxRuns, bool waits) {
  std::vector<Cand> extra;  // (those only for when P1 is stuck)
  for (Cand& c : cs)
    if (c.extra) extra.push_back(c), extra.back().extra = false;
  cs.erase(std::remove_if(cs.begin(), cs.end(), [](const Cand& c) { return c.extra; }), cs.end());
  if (cs.size() > maxRuns) cs.resize(maxRuns);
  std::unique_ptr<std::pair<Cand, SimOut>> fallback;  // (a hit that lives kTail: the last resort)
  size_t fallbackAt = 0;
  auto accept = [&](const Cand& c, const SimOut& r, size_t option) {
    const int kAtPx = 4;  // (as below)
    // (at a boss, a walk to get in place is no progress: 4-8, the same 1260
    // frames of dodging the robot over and over)
    if (bossRecords_.empty() || c.want == Cand::BossHit || !c.req.post.empty()) movedAt_ = frame_;
    pads_ = r.pads;
    trace_ = r.trace;
    lastPx_ = r.px, lastPy_ = r.py;
    int n = c.want == Cand::Exit ? int(r.pads.size()) : std::min<int>(c.commit, int(r.pads.size()));
    if (c.afterA || c.afterB) {
      int aAt = -1, bAt = -1;
      for (size_t f = 0; f < r.pads.size(); f++) {
        if (aAt < 0 && (r.pads[f] & kPadA)) aAt = int(f);
        if (r.pads[f] & kPadB) bAt = int(f);
      }
      if (c.afterB && bAt >= 0) n = std::min(n, bAt + c.afterB);
      else if (c.afterA && aAt >= 0) n = std::min(n, aAt + c.afterA);
    }
    // (a remote bomb left out: the move ends before the run's first B)
    if (c.holdB)
      for (int f = 0; f < n; f++)
        if (r.pads[size_t(f)] & kPadB) {
          n = f;
          break;
        }
    // A plain walk to a cell to change it (an item, a panel) ends once
    // P1 is there to stay, when that leaves more than kIdleTrim frames
    // of standing: the commit budgets kWalkFPT a cell and a lane's worst
    // wait (4-2: "item 10,5" over the platform was 988 frames, P1 was on
    // the item at 340 and stood there 650). Short ones are left as they
    // were: trimming every walk changed 4-7's and 5-3's whole runs.
    if (c.want == Cand::Change && c.endC >= 0 && c.req.post.empty() && c.req.path2.empty() && !c.req.detEnd &&
        !c.afterA && !c.afterB) {
      int tx = c.endC * 16 + 8, ty = c.endR * 16 + 8, arrive = n;
      while (arrive > 0 && size_t(2 * arrive - 1) < r.trace.size() &&
             std::abs(r.trace[2 * (arrive - 1)] - tx) <= kAtPx && std::abs(r.trace[2 * (arrive - 1) + 1] - ty) <= kAtPx)
        arrive--;
      if (n - arrive > kIdleTrim) n = arrive + kSettle;
    }
    pads_.resize(size_t(std::max(1, n)));
    trace_.resize(pads_.size() * 2);
    if (movedAt_ == frame_) movedAt_ += int(pads_.size());  // (a long move is no waiting)
    at_ = 0;
    what_ = c.what;
    char msg[200];
    std::snprintf(msg, sizeof msg, "do %s (%d frames; option %zu, %d sims so far)", c.what.c_str(),
                  int(pads_.size()), option, sims_);
    log(msg);
    return true;
  };
  bool died = false;  // (some option ran into something)
  for (size_t b = 0, bn = 0; b < cs.size(); b += batchSize(bn++)) {
    std::vector<SimReq> reqs;
    for (size_t i = b; i < std::min(cs.size(), b + batchSize(bn)); i++) {
      reqs.push_back(cs[i].req);
      reqs.back().bossRecords = bossRecords_;
      if (verbose && !bossRecords_.empty()) reqs.back().wantBoss = true;  // (logged: boss/24)
    }
    std::vector<SimOut> out;
    o.run(reqs, out);
    sims_ += int(reqs.size());
    for (size_t i = 0; i < out.size(); i++) {
      const Cand& c = cs[b + i];
      const SimOut& r = out[i];
      learnSpeed(c.req, r);
      died |= r.dead >= 0;
      if (verbose) {
        char vb[240];
        int aAt = -1;
        for (size_t f = 0; f < r.pads.size() && aAt < 0; f++)
          if (r.pads[f] & kPadA) aAt = int(f);
        std::snprintf(vb, sizeof vb, "  opt %zu %s -> dead %d en %d/%d hp %d/%d boss %d/%d at (%d,%d)%s A@%d cells %zu", b + i + 1,
                      c.what.c_str(), r.dead, r.enemies, live.enemies, r.hp, live.hp, r.bossHp, live.bossHp, r.px, r.py,
                      r.mapSig != live.mapSig ? " map" : r.mapChanged ? " map(back)" : "", aAt, c.req.path.size() / 2 - 1);
        log(vb);
        {  // where P1 stopped for good, and the waypoints it was given
          size_t nf = r.trace.size() / 2, still = nf;
          while (still > 1 && r.trace[2 * (still - 1)] == r.trace[2 * (still - 2)] &&
                 r.trace[2 * (still - 1) + 1] == r.trace[2 * (still - 2) + 1])
            still--;
          std::string wp;
          for (size_t k = 0; k + 1 < c.req.path.size(); k += 2)
            wp += " " + std::to_string((c.req.path[k] & ~kWpFlags) / 16) + "," + std::to_string(c.req.path[k + 1] / 16);
          std::string tr;
          for (size_t k = 0; k < nf; k += 24) tr += " " + std::to_string(r.trace[2 * k]) + "," + std::to_string(r.trace[2 * k + 1]);
          log("    trace/24:" + tr);
          if (!r.btrace.empty() && !bossRecords_.empty()) {  // (the first boss object, every 24 frames and at the end/death)
            size_t nb = bossRecords_.size(), bf = r.btrace.size() / (2 * nb);
            size_t endF = r.dead >= 0 && size_t(r.dead) < bf ? size_t(r.dead) : bf - 1;
            std::string bt;
            for (size_t k = 0; k <= endF; k += 24) bt += " " + std::to_string(r.btrace[2 * k * nb]) + "," + std::to_string(r.btrace[2 * k * nb + 1]);
            bt += " end " + std::to_string(r.btrace[2 * endF * nb]) + "," + std::to_string(r.btrace[2 * endF * nb + 1]);
            log("    boss/24:" + bt);
          }
          if (nf) log("    still from " + std::to_string(still ? still - 1 : 0) + " at (" + std::to_string(r.trace[2 * (nf - 1)]) + "," +
                      std::to_string(r.trace[2 * (nf - 1) + 1]) + "); path" + wp);
        }
        if (!r.etrace.empty()) {
          for (int sl = 0; sl < kEnemySlots; sl++) {
            std::string t;
            int last = -2;
            for (size_t f = 0; f * kEnemySlots < r.etrace.size(); f++) {
              int v = r.etrace[f * kEnemySlots + size_t(sl)];
              if (v == last) continue;
              last = v;
              char tb[32];
              if (v < 0) std::snprintf(tb, sizeof tb, " %zu:-", f);
              else std::snprintf(tb, sizeof tb, " %zu:(%d,%d)", f, v & 0xFF, v >> 8);
              t += tb;
            }
            if (t != " 0:-") log("    slot" + std::to_string(sl + 4) + t);
          }
        }
      }
      bool ok = false;
      // (at the end within the path controller's 4 px "reached": at speed
      // 5 P1 coasts ~3 px past a centre, a press counts a frame late. 4-8
      // in the whole game, speed 5: every cover ended 3 px off, no hit was
      // taken and P1 dodged the robot for 340000 frames)
      const int kAtPx = 4;
      bool at = c.endC < 0 || (std::abs(r.px - (c.endC * 16 + 8)) <= kAtPx && std::abs(r.py - (c.endR * 16 + 8)) <= kAtPx);
      // A chaser near (tail_ long, no boss): a move that hits an enemy and
      // lives kTail past its end is kept as a last resort, taken when no
      // option (nor its waits) lives the long tail. Standing still for 180
      // frames in a pocket with a charger always dies, so every attack
      // failed it (5-1, fire 1: three 0x8A, two with 2 HP; P1 only dodged
      // until cornered). Not before the others: whole game, 4-6, a trap
      // that hit one lived 90 past its end, then every way died (a heart).
      // At a boss only when stuck: one that comes after P1 always gets a P1
      // that stands still (4-8, no remote: the robot was hit twice, then
      // dodged for 20000 frames, the timer).
      bool lives = r.dead == -1, hitOnly = false;
      const bool hits = bossRecords_.empty() ? (c.want == Cand::Kill || c.want == Cand::Change) && (r.enemies < live.enemies || r.hp < live.hp)
                                             : stuck_ && c.want == Cand::BossHit && r.bossHp <= live.bossHp - c.drop;
      if (!lives && !fallback && r.dead >= c.commit + kTail && tail_ > kTail && hits &&
          size_t(2 * c.commit + 1) < r.trace.size()) {
        int ex = r.trace[2 * size_t(c.commit)], ey = r.trace[2 * size_t(c.commit) + 1];
        bool atEnd = c.endC < 0 || (std::abs(ex - (c.endC * 16 + 8)) <= kAtPx && std::abs(ey - (c.endR * 16 + 8)) <= kAtPx);
        bool gone = killSlot_ >= 0 && (live.enemyMask >> killSlot_ & 1) && !(r.enemyMask >> killSlot_ & 1);
        hitOnly = atEnd && (c.want == Cand::BossHit || (c.want == Cand::Change ? (r.mapSig != live.mapSig || r.mapChanged)
                                                   : (r.enemies < live.enemies || r.hp < live.hp || gone)));
      }
      if (hitOnly) {
        fallback = std::make_unique<std::pair<Cand, SimOut>>(c, r);
        fallbackAt = b + i + 1;
        if (verbose) log("    (a hit: dead at " + std::to_string(r.dead) + ", past the commit " + std::to_string(c.commit) + " + " +
                         std::to_string(kTail) + ": kept as a last resort)");
      }
      switch (c.want) {
        case Cand::Exit: ok = r.dead == -2; break;
        case Cand::Live: ok = r.dead == -1 && at; break;
        case Cand::Change: ok = lives && at && (r.mapSig != live.mapSig || r.mapChanged); break;
        case Cand::Kill: {
          // (or the target's own slot no longer an enemy: a 0x98 hit is a
          // mount plus a new 0x99 rider, the count stays)
          bool gone = killSlot_ >= 0 && (live.enemyMask >> killSlot_ & 1) && !(r.enemyMask >> killSlot_ & 1);
          ok = lives && at && (r.enemies < live.enemies || r.hp < live.hp || gone);
          break;
        }
        case Cand::BossHit: ok = r.dead == -1 && at && r.bossHp <= live.bossHp - c.drop; break;
      }
      // (a kick or throw that went off elsewhere changed the map too: a mode
      // 1 panel toggled by a bomb a cell off is undone for good; whole game:
      // 3-x, 5-3 and world 2 stalled by shut gates after them)
      if (ok && c.landC >= 0 && std::find(r.blasts.begin(), r.blasts.end(), int16_t(c.landC | c.landR << 8)) == r.blasts.end()) ok = false;
      if (ok) return accept(c, r, b + i + 1);
    }
  }
  // Every option ran into something: the best few again after standing
  // still a while (3-2, fire 1: the way along row 11 met the immune 0x8F
  // patrolling it every time; P1 survived on the spot for 15000 frames).
  if (waits && died && !cs.empty()) {
    std::vector<Cand> ws;
    for (int wait : {32, 64, 128})
      for (size_t i = 0; i < std::min<size_t>(2, cs.size()); i++) ws.push_back(cs[i].after(wait));
    if (tryCands(ws, live, o, ws.size(), false)) return true;
  }
  if (waits && stuck_) {
    cs.insert(cs.end(), extra.begin(), extra.end());
    if (tryHarder(cs, extra, live, o, maxRuns)) return true;
  }
  if (fallback && (fallback->first.want == Cand::Kill || hearts_ > 0 || cornered(o))) {
    log("a hit that lives " + std::to_string(kTail) + " past its end, nothing lives " + std::to_string(tail_) + ": taken");
    return accept(fallback->first, fallback->second, fallbackAt);
  }
  return false;
}

// Stuck, nothing but survive for kStuckFrames: first the options beyond the
// usual ones; now and then longer waits for more of them (3-2, fire 1: an
// immune 0x8F up and down the one corridor, 512 frames a round; no wait up to
// 128 let P1 in behind it); and stuck for longer, with hearts to spare, moves
// that cost one, better than the timer (5-1: P1 with 8 hearts, three fast 0x8A
// round it, 11000 frames in one column).
bool Agent::tryHarder(const std::vector<Cand>& all, std::vector<Cand>& extra, const Live& live, Oracle& o, size_t maxRuns) {
  const double fpc = fpc_;  // (what fails here teaches nothing: play goes on as it would have)
  const bool rarely = frame_ - longWaitAt_ >= kLongWaitEvery;
  if (tryCands(extra, live, o, rarely ? extra.size() : maxRuns, false)) return true;
  if (rarely) {
    longWaitAt_ = frame_;
    std::vector<Cand> late;
    for (int wait = 32; wait <= 512; wait += 48)
      for (size_t i = 0; i < std::min(kLateOptions, all.size()); i++) late.push_back(all[i].after(wait));
    if (tryCands(late, live, o, late.size(), false)) return true;
  }
  if (hitOk_) {
    std::vector<Cand> hits(all.begin(), all.begin() + long(std::min(kHitOptions, all.size())));
    for (Cand& c : hits) c.req.allowHit = true, c.what += " (a heart if need be)";
    if (tryCands(hits, live, o, hits.size(), false)) return true;
  }
  fpc_ = fpc;
  return false;
}

// P1 can't just stay where it is, or has done so for too long: with no heart to
// lose, only then a risky move that hits an enemy by the way is worth it. (2-4: the block
// that kept a 0x82 out of P1's pocket was broken for a hit; dead 160 frames
// later.)
bool Agent::cornered(Oracle& o) {
  if (stuck_) return true;
  SimReq still;
  still.pre = {0};
  still.frames = 2 * kBossTail;  // (5-1: they came after 280)
  std::vector<SimOut> out;
  o.run({still}, out);
  sims_++;
  return out.empty() || out[0].dead != -1;
}

// Nothing for the task lives (or there is no task): move to a cell nearby
// that lives, else the one that lives longest; play a little, decide again.
// Regrowth can seal P1 in (World::regrowCells, docs/mechanics.md 9b): with
// every empty listed gap grown back, is cell k in a pocket P1 can't bomb
// its way out of (no spot whose blast breaks a block with a cell of the
// pocket out of that blast)? 2-4, seed 0: a trap's cover in the column-3
// pocket, (3,7) and (4,8) grew back, and with fire 4 every bomb there
// reached the whole pocket: 20000 frames to the timer.
// `sealed`: w with those gaps as blocks (sealedView).
static World sealedView(const World& w) {
  World s = w;
  for (const auto& [c, r] : w.regrowCells)
    if (s.inside(c, r) && s.at(c, r) == '.') s.map[size_t(r * s.cols + c)] = '%';
  return s;
}
static bool sealedIn(const World& sealed, int k) {
  const int kBig = 40;  // (a pocket this big has a way out)
  std::vector<int> region{k};
  std::vector<uint8_t> seen(size_t(sealed.cols * sealed.rows), 0);
  seen[size_t(k)] = 1;
  for (size_t h = 0; h < region.size() && region.size() < size_t(kBig); h++)
    for (auto& d : kDirs) {
      int c = region[h] % sealed.cols + d[0], r = region[h] / sealed.cols + d[1];
      if (!sealed.inside(c, r)) continue;
      int x = r * sealed.cols + c;
      if (seen[size_t(x)] || !walkableClass(sealed.at(c, r)) || sealed.bombAt(c, r)) continue;
      seen[size_t(x)] = 1;
      region.push_back(x);
    }
  if (region.size() >= size_t(kBig)) return false;
  for (int sp : region) {
    int sc = sp % sealed.cols, sr = sp / sealed.cols;
    if (!canPlaceOn(sealed.at(sc, sr))) continue;
    std::vector<uint8_t> in(seen.size(), 0);
    bool breaks = false;
    for (const Cell& x : blastCells(sealed, sc, sr, sealed.p.fire, sealed.p.pierce)) {
      in[size_t(x.r * sealed.cols + x.c)] = 1;
      breaks |= breakable(sealed.at(x.c, x.r));
    }
    if (!breaks) continue;
    for (int y : region)
      if (!in[size_t(y)]) return false;
  }
  return true;
}

void Agent::survive(const World& w, const Live& live, Oracle& o, const char* why) {
  if (deferSurvive_ && std::string(why).rfind("traps out", 0) != 0) {  // (a trap wait is a move)
    deferWhy_ = why;
    return;
  }
  // Nothing to do but stay alive with traps out: they may be what is in the
  // way (a bomb is a wall). frame() sets the oldest off once P1 is clear.
  trapStuck_ = !remoteOrder_.empty() && std::string(why).rfind("traps out", 0) != 0;
  Grid g(w);
  std::vector<int> dist, prev;
  g.bfs(g.pc, g.pr, dist, prev);
  std::vector<std::pair<int, int>> cells;  // (dist, idx)
  for (int k = 0; k < w.cols * w.rows; k++)
    if (dist[size_t(k)] >= 0 && dist[size_t(k)] <= 10 && w.at(k % w.cols, k / w.cols) != 'S')  // (no standing on a pad)
      cells.push_back({dist[size_t(k)], k});
  std::sort(cells.begin(), cells.end());
  // Cells out of every known blast first, then (stuck behind a trap) out
  // of the oldest trap's, so frame() can set it off.
  DangerMap dm(w);
  std::vector<uint8_t> trap;
  if (trapStuck_) remoteTrigger(w, remoteOrder_, &trap, false, true);
  // (a cell next to the blast: P1 a pixel off its centre is still in it,
  // to remoteTrigger's box)
  auto inTrap = [&](int c, int r) { return !trap.empty() && w.inside(c, r) && trap[size_t(r * w.cols + c)]; };
  // (last among equals: a cell a 0x91 sees; it stands still at hp 0xFF
  // while P1 is there, 5-3)
  auto seen91 = [&](int c, int r) {
    for (const Enemy& e : w.enemies)
      if (EnemyModel::x91Sees(w, e, c, r)) return 1;
    return 0;
  };
  auto rank = [&](int k) {
    int c = k % w.cols, r = k / w.cols, near = 0;
    for (auto& d : kDirs) near |= inTrap(c + d[0], r + d[1]);
    return 8 * dm.deadly(c, r, 0, 400) + 4 * inTrap(c, r) + 2 * near + seen91(c, r);
  };
  auto far = [](const std::pair<int, int>& c) { return c.first > 6; };
  std::stable_sort(cells.begin(), cells.end(), [&](auto& a, auto& b) {
    return std::make_pair(far(a), rank(a.second)) < std::make_pair(far(b), rank(b.second));
  });
  // Survive has kept P1 on one cell kStuckFrames: that cell goes last (5-3:
  // a 0x91 two cells up stops while P1 is in its line, to flame P1 once next
  // to it; staying lived, each move toward it died: 9000 frames on (10,23)
  // till the timer ran out, never a step out of its line).
  int here = g.idx(g.pc, g.pr);
  if (here != stayCell_ || frame_ - lastSurvive_ > 120) stayCell_ = here, staySince_ = frame_;
  lastSurvive_ = frame_;
  if (frame_ - staySince_ >= kStuckFrames)
    std::stable_partition(cells.begin(), cells.end(), [&](auto& c) { return c.second != here; });
  std::vector<SimReq> reqs;
  std::vector<int> ends;
  // Cells up to 6 steps away first, then up to 10; the runs stop at the
  // first that lives, so more cells cost only while none does (5-7, seeds 3
  // and 4: at its patrol's left end the boss covers column 2, rows 2..7; the
  // 16 cells tried were all in that strip and died, row 8 never was: 2000
  // frames of "dies at +N" counting down to a death).
  for (auto& [d, k] : cells) {
    if (reqs.size() >= 48) break;
    SimReq r;
    r.path = g.waypoints(g.pathTo(prev, g.pc, g.pr, k % w.cols, k / w.cols));
    r.frames = kWalkFPT * d + kSettle + 120 + (tail_ - kTail);
    reqs.push_back(r);
    ends.push_back(k);
  }
  int best = -1, bestDead = -1;
  std::vector<SimOut> keep;
  for (size_t b = 0, bn = 0; b < reqs.size(); b += batchSize(bn++)) {
    std::vector<SimReq> part(reqs.begin() + long(b), reqs.begin() + long(std::min(reqs.size(), b + batchSize(bn))));
    std::vector<SimOut> out;
    o.run(part, out);
    sims_ += int(part.size());
    for (size_t i = 0; i < out.size(); i++) {
      int dd = out[i].dead == -1 ? INT_MAX : out[i].dead == -2 ? INT_MAX - 1 : out[i].dead;
      if (dd > bestDead) {
        bestDead = dd;
        best = int(keep.size());
      }
      keep.push_back(out[i]);
    }
    if (bestDead == INT_MAX) break;
  }
  char b[200];
  if (best < 0) {
    pads_.clear();
    std::snprintf(b, sizeof b, "survive (%s): nowhere to go", why);
    log(b);
    return;
  }
  int k = ends[size_t(best)];
  pads_ = keep[size_t(best)].pads;
  trace_ = keep[size_t(best)].trace;
  // (a run that lived: play all but its last tail_ frames, at most 60)
  int n = bestDead == INT_MAX ? std::clamp(int(keep[size_t(best)].pads.size()) - tail_, 24, 60)
                              : std::max(1, std::min(8, bestDead / 2));
  // Flames out: they may be all that is in the way, and they die down soon:
  // look again then (2-2: a way's own blast still burning when its commit
  // ended; 60 frames of survive and the gap it opened grew back first).
  bool flames = false;
  for (int x = 0; x < w.cols * w.rows && !flames; x++) flames = w.at(x % w.cols, x / w.cols) == '*';
  if (flames && bestDead == INT_MAX) n = std::min(n, 12);
  pads_.resize(std::min(pads_.size(), size_t(n)));
  trace_.resize(pads_.size() * 2);
  at_ = 0;
  what_ = "survive";
  std::snprintf(b, sizeof b, "survive (%s): toward (%d,%d), %s, play %d", why, k % w.cols, k / w.cols,
                bestDead == INT_MAX ? "lives" : ("dies at +" + std::to_string(bestDead)).c_str(), int(pads_.size()));
  log(b);
  (void)live;
}

bool Agent::bombDropped(int cell) const {
  auto n = bombFails_.find(cell), at = bombFailAt_.find(cell);
  return n != bombFails_.end() && n->second >= 3 && at != bombFailAt_.end() && frame_ - at->second < 2 * kBadSoftTTL;
}

std::set<int> Agent::badSoftNow() const {
  std::set<int> out;
  for (auto& [k, at] : badSoft_)
    if (frame_ - at < kBadSoftTTL) out.insert(k);
  return out;
}

// A dormant enemy has no update, and the scroll moves only the objects
// that update: its x/y (screen pixels) stay put while the view scrolls,
// so screen + origin drifts. It is where it was first seen dormant, and
// a flame there wakes it (4-6: the 0x93 in the (3,7) block read as inside
// the wall over the gate once the view had scrolled; the 0x93 in the
// (11,15) block woke when (11,15) was bombed, with the view at y 88).
void Agent::placeDormant(World& w) {
  for (Enemy& e : w.enemies) {
    auto it = dormantAt_.find(e.slot);
    if (!e.dormant()) {
      if (it != dormantAt_.end()) dormantAt_.erase(it);
      continue;
    }
    if (it != dormantAt_.end() && it->second[0] == e.type) e.x = it->second[1], e.y = it->second[2];
    else dormantAt_[e.slot] = {e.type, e.x, e.y};
  }
}

void Agent::newStage(int stage) {
  if (stage == stage_) return;
  stage_ = stage;
  bombFails_.clear(), bombFailAt_.clear(), badSoft_.clear(), itemFails_.clear(), softSeen_.clear(), rides_.clear();
  rideFails_.clear(), dockFor_ = -1, dormantAt_.clear(), throwBad_.clear();
  switchDone_ = usualFailed_ = false;
  movedAt_ = longWaitAt_ = frame_;
}

void Agent::watch(const GameState& g) {
  if (!readLive(g).inStage) return;
  World w = captureWorld(g, frame_);
  newStage(w.stage);
  placeDormant(w);
}

void Agent::decide(const World& w0, const Live& live, Oracle& o) {
  frame_ = w0.frame;
  newStage(w0.stage);
  // What only helps where the usual way has failed waits until it has: any other
  // move makes another game of all that follows, and the usual ones win.
  const int still = w0.frame - movedAt_, tooLong = w0.p.hearts || !w0.bosses.empty() ? kStuckFirst : kStuckNoHeart;
  usualFailed_ |= still >= tooLong || (w0.bosses.empty() && secondsLeft_ < kLateSeconds);
  stuck_ = still >= (w0.bosses.empty() && usualFailed_ ? kStuckFrames : tooLong);
  hitOk_ = usualFailed_ && still >= 2 * kStuckFrames && w0.p.hearts >= 2 && !w0.p.flash;
  hearts_ = w0.p.hearts;
  // An item that would cost the remote (another bomb kind) is kept off:
  // a soft block as far as routes go (flames burn items: a blast clears it
  // when it is in the way. 4-4 played on from 4-3: a pierce-up at (7,5) was
  // the one way to the gate, walled off: 20000 frames of no plan, the timer).
  World w = w0;
  w.items.erase(std::remove_if(w.items.begin(), w.items.end(),
                               [&](const Item& it) {
                                 if (!unwantedItem(it.kind, w.p) || !w.inside(it.c, it.r)) return false;
                                 if (it.c != w.p.x / 16 || it.r != w.p.y / 16) w.map[size_t(it.r * w.cols + it.c)] = '%';
                                 return true;
                               }),
                w.items.end());
  // A remote bomb left out when P1 picked up another bomb kind: B no longer
  // sets it off and it has no fuse. It is a block until another blast reaches
  // it (2-2: P1 behind its own (7,11), 13000 frames of no plan, the timer).
  auto orphan = [&](const Bomb& b) { return usualFailed_ && b.remote && !b.enemyOwned && !w.p.remote; };
  for (const Bomb& b : w.bombs)
    if (orphan(b) && w.inside(b.c, b.r) && (b.c != w.p.x / 16 || b.r != w.p.y / 16)) w.map[size_t(b.r * w.cols + b.c)] = '%';
  // The light switch is worth a done panel once: 5-1, fire 10, the bomb that
  // lit the panels again flipped it back, three times round, the timer.
  if (switchDone_ && w.stage == stage_) w.lightSwitch.reset();
  // Riding a mount (0x90/0x98, P1's mount bit 15) no spring pad launches P1:
  // a pad is floor (3-1: riding a 0x98, the route over the pad at (4,6)
  // to the east half never went).
  const bool riding = w.p.f60 & 0x8000;
  if (riding)
    for (char& ch : w.map)
      if (ch == 'S') ch = '.';
  // A trap (0x4B 'T', 0x63 't', world 5) costs a heart, or the life with
  // none (PlayerOnTrap; free while P1 flashes): to P1 it is a soft
  // block, a blast clears it (docs/mechanics.md 3). (5-1: every move to
  // the panel at (4,11) walked over the 0x4B at (2,11) and died there.)
  // With softpass a soft block is floor: a trap shown as one stays off the
  // routes (5-6, whole game: P1 at (12,22) between the 0x63s (11,22) and
  // (13,22); every move walked onto one and died, 21000 frames, the timer).
  if (w.p.flash == 0)
    for (size_t i = 0; i < w.map.size(); i++)
      if (w.map[i] == 'T' || w.map[i] == 't') {
        if (w.traps.empty()) w.traps.assign(w.map.size(), 0);
        w.traps[i] = w.map[i] == 't' ? 1 : 2;  // (blastCells: a 0x63 lets the flame on)
        w.map[i] = '%';
      }
  decisions_++;
  tail_ = w.bosses.empty() ? kTail : kBossTail;
  for (const Enemy& q : w.enemies)
    if (EnemyModel::modelled(q) && EnemyModel::mayChase(q) &&
        std::abs(q.col() - w.p.x / 16) + std::abs(q.row() - w.p.y / 16) <= kChaseNear)
      tail_ = kBossTail;
  // (a mini-boss too when a hit is the end and P1's bombs, remote ones, stay
  // in its own way: 4-7, a trap by the 0xA8 lived its 60 frames, then every
  // way out was shut)
  if (w.p.hearts == 0 && w.p.remote)
    for (const Enemy& q : w.enemies)
      if (q.type >= 0xA4 && q.type <= 0xA8 && !q.dormant()) tail_ = kBossTail;
  killSlot_ = -1;
  holdsRemote_ = w.p.remote;
  noteRemotes(w, remoteOrder_);
  int mine = int(remoteOrder_.size());  // P1's remote bombs out
  if (lastEnemies_ >= 0 && live.enemies < lastEnemies_) trapSince_ = w.frame;  // (a kill: the traps work)
  lastEnemies_ = live.enemies;
  placeDormant(w);
  // The ride just probed let P1 off: its object sits next to P1 now, where
  // it can be boarded back (its dock).
  if (dockFor_ >= 0 && dockFor_ < int(rides_.size())) {
    for (const Enemy& e : w.enemies)
      if (isRideable(e.type) && std::abs(e.col() - w.p.x / 16) + std::abs(e.row() - w.p.y / 16) <= 1)
        rides_[size_t(dockFor_)].dc = e.col(), rides_[size_t(dockFor_)].dr = e.row();
    dockFor_ = -1;
  }
  w.rides.insert(w.rides.end(), rides_.begin(), rides_.end());  // (a snapshot's own rides kept: repros)
  // A route may start at a dock whose object only another ride brings, not
  // taken yet: if the rides that are there will do, no others (3-5: P1 on the
  // island by the empty (18,10), its sub across at (20,4), the other sub at
  // (12,10) on the way to the gate; 18000 frames, the timer).
  if (usualFailed_ && !w.rides.empty()) {
    w.ridesHere = true;
    w.ridesHere = plan(w, goal_).ok;
  }
  for (int k = 0; k < w.cols * w.rows; k++)
    if (breakable(w.map[size_t(k)])) softSeen_.insert(k);
  worldText_ = encodeWorld(w);
  // (debug: SBM2_AGWORLD=n logs the world view of the n-th decision;
  // SBM2_AGWORLDF=f: Agent::frame, every decision from frame f to f + 400)
  if (const char* e = std::getenv("SBM2_AGWORLD"); e && decisions_ == std::atoi(e)) log(worldText_);
  bossRecords_.clear();
  for (const BossObj& b : w.bosses) bossRecords_.push_back(b.record);
  pads_.clear();
  at_ = 0;
  Grid g(w);
  g.ridesOn = usualFailed_;
  if (!w.inside(g.pc, g.pr)) return survive(w, live, o, "P1 off the map");
  std::vector<int> dist, prev;
  g.bfs(g.pc, g.pr, dist, prev);

  // Soft blocks a bomb already out will break are done as far as the plan
  // goes: with bombs to spare P1 doesn't wait for one blast before the next.
  std::set<int> pending;
  for (const Bomb& b : w.bombs)
    for (const Cell& x : orphan(b) ? std::vector<Cell>{} : blastCells(w, b.c, b.r, b.range, b.pierce))
      if (breakable(w.at(x.c, x.r))) pending.insert(g.idx(x.c, x.r));
  // A remote bomb of P1's out by a wanted item P1 can reach: fetch the item
  // first. Every B may set that bomb off, so moveBurns() stops each move
  // that presses one (5-7, seed 2: the glove beside the (6,4) bomb; every
  // other step pressed B and stopped, the bombs ran out, 140000 frames).
  // Before the plan: a bomb that walls off the rest leaves no plan, only
  // "waiting for a blast" that never comes (2-5, whole game: the glove at
  // (4,7) by the (5,7) bomb for panel 5,5; 24000 frames, the timer).
  {
    std::vector<Cand> ic;
    for (const Bomb& b : w.bombs) {
      if (!b.remote || b.enemyOwned || orphan(b) || !ic.empty()) continue;
      for (const Cell& x : blastCells(w, b.c, b.r, b.range, b.pierce)) {
        if (x.c == b.c && x.r == b.r) continue;
        bool item = false;
        for (const Item& it : w.items)
          item |= it.c == x.c && it.r == x.r && (wantedItem(it.kind, w.p) || gloveWanted(it.kind, w));
        if (item && dist[size_t(g.idx(x.c, x.r))] >= 0) {
          Cand c;
          c.req.path = g.waypoints(g.pathTo(prev, g.pc, g.pr, x.c, x.r));
          c.commit = kWalkFPT * wpSteps(c.req.path) + kSettle;
          c.req.frames = c.commit + tail_;
          c.want = Cand::Change;
          c.endC = x.c, c.endR = x.r;
          c.what = "item " + std::to_string(x.c) + "," + std::to_string(x.r) + " (by a remote bomb): walk to (" +
                   std::to_string(x.c) + "," + std::to_string(x.r) + ")";
          ic.push_back(c);
          break;
        }
      }
    }
    if (!ic.empty() && tryCands(ic, live, o, 1)) return;
  }
  World pw = w;
  for (int k : pending) pw.map[size_t(k)] = '.';
  // Power-ups are optional: one that failed 3 times is left (P1 can't get
  // there, e.g. a route the map model gets wrong) rather than stall on it.
  auto given = [&](const Item& it) {
    auto f = itemFails_.find(g.idx(it.c, it.r));
    return f != itemFails_.end() && f->second >= 3;
  };
  pw.hidden.erase(std::remove_if(pw.hidden.begin(), pw.hidden.end(), given), pw.hidden.end());
  for (Item& it : pw.items)
    if (given(it)) it.kind = -1;
  // The pads for a bomb on P1's own cell, P1 staying on it: A, stand still,
  // then B for a remote bomb (and for those out before it: the oldest goes
  // first). By hand: the path controller's detEnd needs a path.
  auto bombUnderP1 = [&] {
    std::vector<uint16_t> pads{kPadA, kPadA};
    pads.resize(size_t(w.p.remote ? 34 : 2 + int(kNewFuse * eScale_ + 0.5)), 0);
    if (w.p.remote)
      for (int k = 0; k < mine + 1; k++) pads.insert(pads.end(), {kPadB, kPadB, kPadB, kPadB, 0, 0, 0, 0});
    return pads;
  };
  // Get off the mount: a bomb on P1's own cell, P1 staying in the flame
  // (the mount is lost, not a heart; P1 flashes 0xC0
  // frames and the mount stays there, idle). Once per kBadSoftTTL.
  auto getOff = [&]() {
    if (!riding || frame_ - dismountAt_ < kBadSoftTTL || !canPlaceOn(w0.at(g.pc, g.pr)) || w.bombAt(g.pc, g.pr) ||
        w.p.bombs <= 0)
      return false;
    Cand c;
    // (by hand, as in breakOut: detEnd needs a path. 3-3: the remote bomb
    // never went off under P1; every 300 frames another try, the timer)
    if (usualFailed_) {
      c.req.pre = bombUnderP1();
      c.commit = int(c.req.pre.size()) + int(kFlameFrames * eScale_ + 0.5);
    } else {
      c.req.pre = {kPadA, kPadA};
      c.req.detEnd = w.p.remote ? 1 + mine : 0;
      c.commit = 2 + int((w.p.remote ? 30 + kFlameFrames : kNewFuse + kFlameFrames) * eScale_ + 0.5);
    }
    c.req.frames = c.commit + tail_;
    c.endC = g.pc, c.endR = g.pr;
    c.want = Cand::Live;
    c.what = "get off the mount: bomb at (" + std::to_string(g.pc) + "," + std::to_string(g.pr) + "), stay in it";
    std::vector<Cand> cs{c};
    dismountAt_ = frame_;
    return tryCands(cs, live, o, 1, false);
  };
  // Walled in by push blocks (a push move's cover cell, the blasts then
  // pushed a block to each side: 5-4 with fire 10, glove, 4 hearts: 20000
  // frames of "no plan" in a one-cell pocket, the timer): no bomb spot
  // escapes its own blast, so no plan or move ever lives. A bomb on P1's own
  // cell pushes the blocks off, a hit that costs a heart (kept while it
  // leaves one). Once per kBadSoftTTL.
  auto breakOut = [&]() {
    if (riding || w.p.hearts < 2 || w.p.bombs <= 0 || frame_ - breakOutAt_ < kBadSoftTTL ||
        !canPlaceOn(w0.at(g.pc, g.pr)) || w.bombAt(g.pc, g.pr))
      return false;
    std::vector<int> reg{g.idx(g.pc, g.pr)};
    std::vector<uint8_t> seen(size_t(w.cols * w.rows), 0);
    seen[size_t(reg[0])] = 1;
    for (size_t h = 0; h < reg.size() && reg.size() <= 3; h++)
      for (auto& d : kDirs) {
        int c = reg[h] % w.cols + d[0], r = reg[h] / w.cols + d[1];
        if (!w.inside(c, r) || seen[size_t(g.idx(c, r))] || !walkableClass(w0.at(c, r)) || w.bombAt(c, r)) continue;
        seen[size_t(g.idx(c, r))] = 1;
        reg.push_back(g.idx(c, r));
      }
    if (reg.size() > 3) return false;  // (a pocket this small only)
    bool frees = false;
    for (const Cell& x : blastCells(w0, g.pc, g.pr, w.p.fire, w.p.pierce)) {
      char t = w0.at(x.c, x.r);
      if (breakable(t)) frees = true;
      if (t == 'X') {
        int dc = (x.c > g.pc) - (x.c < g.pc), dr = (x.r > g.pr) - (x.r < g.pr);
        int tc = x.c + dc, tr = x.r + dr;
        if (w0.inside(tc, tr) && (w0.at(tc, tr) == '.' || w0.at(tc, tr) == 'O') && !w0.bombAt(tc, tr)) frees = true;
      }
    }
    if (!frees) return false;
    Cand c;
    c.req.pre = bombUnderP1();
    c.req.allowHit = true;
    c.commit = int(c.req.pre.size()) + int(kFlameFrames * eScale_ + 0.5);
    c.req.frames = c.commit + tail_;
    c.endC = g.pc, c.endR = g.pr;
    c.want = Cand::Change;
    c.what = "break out: bomb at (" + std::to_string(g.pc) + "," + std::to_string(g.pr) + "), stay in it";
    std::vector<Cand> cs{c};
    breakOutAt_ = frame_;
    return tryCands(cs, live, o, 1, false);
  };
  Plan gp = plan(pw, goal_);
  // With softpass P1 walks through soft blocks but can't bomb from inside
  // one, so a target walled in by soft blocks (4-1: dormant enemies in
  // them) has no spot on the plan's softpass map: plan as without it, the
  // route bombing its soft blocks as before.
  if ((!gp.ok || gp.steps.empty()) && pw.p.softpass) {
    World nw = pw;
    nw.p.softpass = 0;
    Plan q = plan(nw, goal_);
    if (q.ok && !q.steps.empty()) {
      gp = q;
      pw = nw;
    }
  }
  // A planned throw none of whose moves worked lately (the landing model is
  // a guess: 5-4 planned one up through the HUD, 2000 frames of survive):
  // plan without the glove instead, for a while.
  auto throwKey = [&](const Step& st) { return (st.standR * w.cols + st.standC) * 4 + st.throwDir; };
  if (gp.ok && !gp.steps.empty() && gp.steps[0].throwDir >= 0) {
    auto it = throwBad_.find(throwKey(gp.steps[0]));
    if (it != throwBad_.end() && frame_ - it->second < 2 * kBadSoftTTL) {
      World nw = pw;
      nw.p.glove = 0;
      Plan q = plan(nw, goal_);
      // (no plan without it: leave out the optional steps, e.g. a light
      // switch only that throw reached; 5-5, whole game: every panel done,
      // the gate open, 17000 frames of survive over the switch (4,11))
      if ((!q.ok || q.steps.empty()) && goal_.powerups) {
        Goal less = goal_;
        less.powerups = false;
        q = plan(nw, less);
      }
      if (q.ok && !q.steps.empty()) gp = q;
    }
  }
  // Power-ups are optional: one no plan reaches (3-4: a fire-up in the
  // soft block at (7,8), ringed by pads) doesn't hold up the rest.
  if ((!gp.ok || gp.steps.empty()) && goal_.powerups) {
    Goal less = goal_;
    less.powerups = false;
    gp = plan(pw, less);
  }
  // Last: blasts that reach the gate allowed (PlanOptions::gateHits).
  if (!gp.ok || gp.steps.empty()) {
    Goal less = goal_;
    less.powerups = false;
    PlanOptions og;
    og.gateHits = true;
    Plan q = plan(pw, less, og);
    if (q.ok && !q.steps.empty()) gp = q;
  }
  // Riding a mount, every idle one is a wall (writes 0xC9 into
  // its cell while P1's mount bit 15 is set); off the mount they are floor
  // again, and walking onto one boards it. A flame on P1 costs the
  // mount, not a heart (P1 flashes 0xC0 frames, the
  // mount stays, idle): if a plan needs an idle mount's cell, P1 bombs
  // itself off (3-3: a 0x90 parked at (6,4) shut the corridor to the
  // last 0x99 for 12000 frames).
  // The same for a plan that needs the spring pads back.
  auto offMount = [&](const Goal& wanted) {
    if (!riding || !pending.empty()) return false;
    World mw = pw;
    for (size_t k = 0; k < mw.map.size(); k++)
      if (w0.map[k] == 'S') mw.map[k] = 'S';
    for (const Enemy& e : w.enemies)
      if ((e.type == 0x90 || e.type == 0x98) && (e.be & 0xC000) == 0x8000 && w.inside(e.col(), e.row()) &&
          mw.at(e.col(), e.row()) == '#')
        mw.map[size_t(g.idx(e.col(), e.row()))] = '.';
    return mw.map != pw.map && plan(mw, wanted).ok && getOff();
  };
  if (!gp.ok || gp.steps.empty()) {
    // (before the plan that only breaks blocks: 3-3 again, a block left to
    // break behind the same mount; 11000 frames on the way to it, the timer)
    Goal less = goal_;
    less.powerups = false;
    if (usualFailed_ && offMount(less)) return;
    Goal more;
    more.blocks = true;
    gp = plan(pw, more);
    if (!gp.ok || gp.steps.empty()) {
      // A ride not tried yet may lead on (3-5: the island is reached by
      // submarine only): board it and see where it goes.
      for (const Enemy& e : w.enemies) {
        int c = e.col(), r = e.row(), k = w.inside(c, r) ? g.idx(c, r) : -1;
        if (!isRideable(e.type) || k < 0 || rideFails_[k] >= 2 || (prev[size_t(k)] < 0 && k != g.idx(g.pc, g.pr))) continue;
        bool known = false;
        for (const Ride& rd : rides_) known |= rd.c == c && rd.r == r;
        if (known) continue;
        auto p = g.pathTo(prev, g.pc, g.pr, c, r);
        SimReq q;
        q.path = g.waypoints(p);
        q.frames = kWalkFPT * wpSteps(q.path) + kSettle + kRideProbe;
        std::vector<SimOut> out;
        o.run({q}, out);
        sims_++;
        int end = out.empty() ? -1 : rideEnd(out[0], c, r);
        if (end >= 0) {  // (what comes after the landing is the next move's business)
          const SimOut& ro = out[0];
          pads_.assign(ro.pads.begin(), ro.pads.begin() + end + 1);
          trace_.assign(ro.trace.begin(), ro.trace.begin() + 2 * (end + 1));
          at_ = 0;
          int tc = ro.trace[size_t(2 * end)] / 16, tr = ro.trace[size_t(2 * end + 1)] / 16;
          movedAt_ = frame_ + end;
          rides_.push_back({c, r, tc, tr});
          dockFor_ = int(rides_.size()) - 1;
          what_ = "ride";
          char b[120];
          std::snprintf(b, sizeof b, "ride: (%d,%d) carries P1 to (%d,%d) (%d frames)", c, r, tc, tr, end);
          log(b);
          return;
        }
        pads_.clear();
        rideFails_[k]++;
      }
      if (offMount(more)) return;
      if (pending.empty() && breakOut()) return;
      return survive(w, live, o, pending.empty() ? "no plan" : "waiting for a blast");
    }
  }
  // The first step not stuck behind a pending blast (its route's first soft
  // block is one a bomb out will break: wait for it, or do a later step).
  size_t si = 0;
  for (; si < gp.steps.size() && si < 4; si++) {
    const Step& s = gp.steps[si];
    if (pending.empty() || dist[size_t(g.idx(s.standC, s.standR))] >= 0) break;
    auto route = g.softRoute(s.standC, s.standR, badSoftNow());
    size_t i = 1;
    while (i < route.size() && !breakable(w.at(route[i] % w.cols, route[i] / w.cols))) i++;
    if (i >= route.size() || !pending.count(route[i])) break;
  }
  if (si >= gp.steps.size() || si >= 4) return survive(w, live, o, "waiting for a blast");
  if (verbose) {
    std::string ps = gp.str();
    for (char& ch : ps)
      if (ch == '\n') ch = ';';
    log("  plan: " + ps.substr(0, 400));
  }
  // One plan step: its moves, else survive. A first step with no move that
  // lives gives way to the next two P1 can walk to (5-1: P1 boxed in the top-left corner
  // by a regrown gap, with a 0x8A coming up column 2: step 1 "kill 12,4"
  // needs (4,4) broken and every cover is down that column, so P1 waited
  // 600 frames in survive and never tried the 0x8A itself, or the item at
  // (2,8), both a walk away).
  auto doStep = [&](const Step& st) {
    const Task& task = gp.tasks[size_t(st.task)];
    auto itemFailed = [&] {
      if (task.kind == TaskKind::PickItem && task.powerup) itemFails_[g.idx(task.c, task.r)]++;
    };
    // Every bomb is out: a bomb task waits for one to come back.
    bool needsBomb = (task.kind != TaskKind::PickItem && task.kind != TaskKind::EnterGate) ||
                     dist[size_t(g.idx(st.standC, st.standR))] < 0;
    if (needsBomb && w.p.bombs <= 0 && !w.bombs.empty()) return survive(w, live, o, "no bomb left");
    char tb[96];
    std::snprintf(tb, sizeof tb, "%s %d,%d", taskName(task.kind), task.c, task.r);
    std::string tname = tb;

    // Bomb at x, then cover: candidates for every safe cell near x.
    // (risk: odds an enemy comes by a cover cell in [t0, t1], if known:
    // risky covers go last; waitPre: frames P1 stands before it sets off)
    using Risk = std::function<double(int, int, int, int)>;
    // A blast that reaches the gate brings enemies back; one that reaches an
    // item burns it (goap.cpp's Harm): no bomb there, unless the item is out
    // of reach (then the plan has priced burning it in).
    std::vector<uint8_t> panelsNow = panelsDone(w);
    bool undoPanels = false;  // (no other way out: undo one, the plan redoes it)
    bool gateHit = gp.gateHits;  // (no other way to the gate: bring enemies back, kill them again)
    const bool switchRight = switchFlip(w) == 0;  // (a flame on it would make the 0x8A/0x97 fast again)
    auto spoils = [&](int xc, int xr) {
      for (const Cell& x : blastCells(w, xc, xr, w.p.fire, w.p.pierce)) {
        if (switchRight && !undoPanels && x.c == w.lightSwitch->first && x.r == w.lightSwitch->second) return true;
        if (!gateHit && w.hasGate && x.c == w.gateC && x.r == w.gateR) return true;
        for (size_t i = 0; i < w.panels.size(); i++)  // (a done mode 1 panel: undone)
          if (!undoPanels && w.panels[i].mode == 1 && panelsNow[i] && w.panels[i].c == x.c && w.panels[i].r == x.r) return true;
        for (const Item& it : w.items)
          if (it.c == x.c && it.r == x.r && (wantedItem(it.kind, w.p) || gloveWanted(it.kind, w)) && dist[size_t(g.idx(x.c, x.r))] >= 0 &&
              !(x.c == xc && x.r == xr))  // (one on the bomb's cell: P1 picks it up placing it)
            return true;
      }
      return false;
    };
    // A gap that grows back (World::regrowCells) cuts a walk when
    // the countdown runs out before P1 gets there and P1 is not on or next to
    // it all that while (an object there holds it open: the pick waits).
    // 5-1: P1 beside (4,4) held it open; it walked off to push (8,6) and
    // (4,4) grew back at once, between P1 and every cover.
    // path1 from t1, then path2 from t2 (cell indices, P1's speed fpc_).
    auto gapCut = [&](const std::vector<int>& path1, int t1, const std::vector<int>& path2, int t2) {
      if (w.regrowCells.empty()) return false;
      const double due = std::max(0, w.regrowIn - 1) * eScale_;
      std::vector<std::pair<double, int>> tl;  // (time, cell)
      for (size_t i = 0; i < path1.size(); i++) tl.push_back({t1 + fpc_ * double(i), path1[i]});
      for (size_t i = 0; i < path2.size(); i++) tl.push_back({t2 + fpc_ * double(i), path2[i]});
      auto near = [&](int a, int b) { return std::abs(a % w.cols - b % w.cols) + std::abs(a / w.cols - b / w.cols) <= 1; };
      for (size_t i = 0; i < tl.size(); i++) {
        int x = tl[i].second, xc = x % w.cols, xr = x / w.cols;
        if (tl[i].first <= due || w.at(xc, xr) != '.' || !w.regrowListed(xc, xr)) continue;
        // (step j holds P1 on its cell over [t_j, t_j+1): each step that
        // reaches past the due time must be on or next to x)
        for (size_t j = 0; j <= i; j++)
          if ((j == i || tl[j + 1].first > due) && !near(tl[j].second, x)) return true;
      }
      return false;
    };
    const World sealedW = w.regrowCells.empty() ? World() : sealedView(w);
    auto bombCands = [&](int xc, int xr, Cand::Want want, const std::string& what, int maxY, std::vector<Cand>& out,
                         const Risk& risk = nullptr, int waitPre = 0) {
      if (dist[size_t(g.idx(xc, xr))] < 0 || !canPlaceOn(w.at(xc, xr)) || w.bombAt(xc, xr) || spoils(xc, xr)) return;
      auto p1 = g.pathTo(prev, g.pc, g.pr, xc, xr);
      int tx = waitPre + int(fpc_ * double(p1.size() - 1) + 0.5) + 2;  // the press, by P1's speed
      int t1 = kWalkFPT * wpSteps(g.waypoints(p1)) + kSettle;
      std::vector<int> d2, prev2;
      g.bfs(xc, xr, d2, prev2);
      DangerMap dm(w);
      dm.addBomb(xc, xr, w.p.fire, w.p.pierce, t1 + kNewFuse);
      for (const Bomb& b : w.bombs)  // (P1's remote bombs out: set off first, by the same B presses)
        if (b.remote && !b.enemyOwned) dm.addBomb(b.c, b.r, b.range, b.pierce, t1 + kNewFuse);
      // A bomb under a furnace (2-5: the 0xDF takes it in) sets the fuse
      // lines alight: every 'f' cell burns a while later (World2FuseIgnite
      //), so no cover on one (2-5: all four covers died at A+88).
      bool underFurnace = w.inside(xc, xr - 1) && w.at(xc, xr - 1) == 'F';
      // Cracked floor ('C', 0x65) the way there crosses is a hole once P1 is
      // off it: no cover back over it (5-3: the way to (8,5) crossed (9,7),
      // every cover was back over it; P1 stood at (8,7) by its own bomb,
      // each move died, 7000 frames of survive).
      std::vector<uint8_t> holed(size_t(w.cols * w.rows), 0);
      for (int x : p1)
        if (w.at(x % w.cols, x / w.cols) == 'C') holed[size_t(x)] = 1;
      // A remote bomb stays until B: a cover whose every way out crosses
      // the bomb, all of it in the blast, seals P1 in for good (2-7: a trap
      // at (10,4) with its cover (10,3), a dead end behind it; P1 could
      // neither leave nor set it off, 600000 frames).
      std::vector<uint8_t> xBlast(size_t(w.cols * w.rows), 0);
      if (w.p.remote)
        for (const Cell& x : blastCells(w, xc, xr, std::max(1, w.p.fire), w.p.pierce)) xBlast[size_t(g.idx(x.c, x.r))] = 1;
      auto sealedBehind = [&](int k0) {
        if (!w.p.remote) return false;
        std::vector<uint8_t> seen(size_t(w.cols * w.rows), 0);
        std::vector<int> q{k0};
        seen[size_t(k0)] = 1;
        while (!q.empty()) {
          int k = q.back();
          q.pop_back();
          if (!xBlast[size_t(k)]) return false;
          for (auto& dd : kDirs) {
            int nc = k % w.cols + dd[0], nr = k / w.cols + dd[1];
            if (!w.inside(nc, nr) || (nc == xc && nr == xr) || seen[size_t(g.idx(nc, nr))] || !g.open(nc, nr)) continue;
            seen[size_t(g.idx(nc, nr))] = 1;
            q.push_back(g.idx(nc, nr));
          }
        }
        return true;
      };
      std::vector<std::pair<int, int>> ys;
      for (int k = 0; k < w.cols * w.rows; k++) {
        if (d2[size_t(k)] <= 0) continue;
        int yc = k % w.cols, yr = k / w.cols;
        if (underFurnace && w.at(yc, yr) == 'f') continue;
        if (sealedBehind(k)) continue;
        int t2 = t1 + kWalkFPT * d2[size_t(k)] + kSettle;
        if (dm.deadly(yc, yr, t2, t1 + kNewFuse + kFlameFrames + kTail)) continue;
        auto p2 = g.pathTo(prev2, xc, xr, yc, yr);
        if (std::any_of(p2.begin(), p2.end(), [&](int x) { return holed[size_t(x)] != 0; })) continue;
        int key = d2[size_t(k)];
        // (a 0x91 that sees the cover comes no further and never leaves: 5-3,
        // P1 at (8,9) with one at (10,9), no heart, 12000 frames, the timer)
        if ((usualFailed_ || hearts_ == 0) && std::any_of(w.enemies.begin(), w.enemies.end(), [&](const Enemy& e) { return !e.dormant() && EnemyModel::x91Sees(w, e, yc, yr); }))
          key += 1000;
        if (gapCut(p1, waitPre, p2, tx)) key += 1000;
        if (!w.regrowCells.empty() && sealedIn(sealedW, k)) key += 1000;
        if (risk) {
          // (P1 there from about tx + its walk until the commit's tail)
          int ty = tx + int(fpc_ * d2[size_t(k)]);
          if (risk(yc, yr, ty - 8, tx + kNewFuse + kFlameFrames + kTail) > 0.2) key += 1000;
        }
        ys.push_back({key, k});
      }
      std::sort(ys.begin(), ys.end());
      // A remote bomb is left out for the next move to set off only one at
      // a time, and never one that reaches a mode 1 panel (3-5: four laid
      // in a row went off one by one as stale traps, 64 frames apart, and
      // twice over a mode 1 panel: 18000 frames by the shut gate, the timer).
      // And only when the plan has another bomb step P1 can walk to now,
      // outside this blast: else the next decision only waits for it and
      // the stale-trap rule sets it off late (whole game: 3-6, 5-6, 5-7
      // each 2000+ frames slower, "stale or in the way" after every hold).
      bool holdOk = w.p.remote && mine == 0;
      std::vector<Cell> hb = blastCells(w, xc, xr, std::max(1, w.p.fire), w.p.pierce);
      if (holdOk)
        for (const Cell& x : hb)
          for (const Panel& q : w.panels)
            if (q.mode == 1 && q.c == x.c && q.r == x.r) holdOk = false;
      if (holdOk) {
        bool next = false;
        for (const Step& o2 : gp.steps) {
          if (&o2 == &st) continue;
          TaskKind tk = gp.tasks[size_t(o2.task)].kind;
          if (tk == TaskKind::PickItem || tk == TaskKind::EnterGate) continue;
          if (dist[size_t(g.idx(o2.standC, o2.standR))] < 0) continue;
          bool in = false;
          for (const Cell& x : hb) in |= x.c == o2.standC && x.r == o2.standR;
          if (!in) next = true;
        }
        holdOk = next;
      }
      int n = 0;
      // (stuck: more of them; at a boss, those far off too: 4-8, the robot
      // walked up to every cover near the bomb before it went off)
      const int more = !stuck_ ? 0 : want == Cand::BossHit ? kFarCovers : maxY;
      for (auto& [key, k] : ys) {
        if (n++ >= maxY + more) break;
        int d = key % 1000;
        Cand c;
        c.extra = n > maxY;
        c.req.path = g.waypoints(p1);
        c.req.post = {kPadA, kPadA};
        c.req.path2 = g.waypoints(g.pathTo(prev2, xc, xr, k % w.cols, k / w.cols));
        c.req.detEnd = w.p.remote ? 1 + mine : 0;
        int t2 = kWalkFPT * d + kSettle;
        int wait = int((w.p.remote ? 30 + kFlameFrames : kNewFuse + kFlameFrames) * eScale_ + 0.5);  // (logic frames: lag stretches them)
        c.commit = t1 + 2 + t2 + wait;
        c.req.frames = c.commit + tail_;
        // (play to the flames' end by the real press, not the walk budget)
        if (w.p.remote) c.afterB = kAfterB;
        else c.afterA = 2 + wait + 4;
        // A bomb to spare: once in cover P1 is free to plan the next (the run
        // still covers the whole blast). With the remote the bomb stays out
        // unset (no B played): the next bomb move's B presses set off every
        // one of P1's, so several go off together; a decision with no bomb
        // move left sets them off as stuck traps (survive).
        if (w.p.bombs >= 2 && want == Cand::Change && (!w.p.remote || holdOk)) c.commit = t1 + 2 + t2 + kSettle, c.afterA = c.afterB = 0, c.holdB = w.p.remote;
        c.endC = k % w.cols;
        c.endR = k / w.cols;
        c.want = want;
        char b[160];
        std::snprintf(b, sizeof b, "%s: bomb at (%d,%d), cover (%d,%d)", what.c_str(), xc, xr, c.endC, c.endR);
        c.what = b;
        out.push_back(c);
        // The cover is a lane's ride away: the platform has to come for P1
        // before the bomb goes off, so stuck, lay it later (4-2: the bomb went
        // down as the platform left the dead end (12,9); P1 waited for it by
        // its own bomb).
        if (stuck_ && n == 1 && c.req.path2.size() >= 4 && (c.req.path2[2] & kLaneEnd))
          for (int later = 40; later <= 400; later += 40) {
            Cand l = c;
            l.extra = true;
            l.req.post.insert(l.req.post.begin(), size_t(later), 0);
            l.commit += later, l.req.frames += later;
            l.what += " (" + std::to_string(later) + " later)";
            out.push_back(l);
          }
      }
    };
    // Kick: walking into a bomb slides it until the next cell
    // stops it. A spot (yc,yr) with a stop just past it in direction d is
    // reached by a bomb laid at x back up the line (empty floor between)
    // and kicked from x - d, when x is well nearer than the spot itself
    // (user: "slide bombs down any path"). P1 then goes to a cover out of
    // the spot's blast. The run decides whether it works (want Change).
    auto kickCands = [&](int yc, int yr, Cand::Want want, const std::string& what, std::vector<Cand>& out) {
      if (!w.p.kick || w.p.bombs <= 0 || !w.inside(yc, yr) || dist[size_t(g.idx(yc, yr))] < 0) return;
      auto empty = [&](int c, int r) {
        if (!w.inside(c, r) || w.at(c, r) != '.' || w.bombAt(c, r)) return false;
        for (const Item& it : w.items)
          if (it.c == c && it.r == r) return false;
        for (const Enemy& e : w.enemies)
          if (e.type && !(e.type & 0x40) && !e.dormant() && e.col() == c && e.row() == r) return false;
        return true;
      };
      if (!empty(yc, yr)) return;
      const int dy = dist[size_t(g.idx(yc, yr))];
      const int kSave = 4;  // (cells the kick must save: the kick itself costs about two)
      std::vector<Cell> blast = blastCells(w, yc, yr, std::max(1, w.p.fire), w.p.pierce);
      std::vector<uint8_t> inBlast(size_t(w.cols * w.rows), 0);
      for (const Cell& x : blast) inBlast[size_t(g.idx(x.c, x.r))] = 1;
      for (auto& d : kDirs) {
        if (empty(yc + d[0], yr + d[1])) continue;  // (it would slide on past the spot)
        int bestX = -1;
        for (int k = 1;; k++) {
          int xc = yc - d[0] * k, xr = yr - d[1] * k;
          if (!empty(xc, xr)) break;
          int bc = xc - d[0], br = xr - d[1];  // (P1 kicks from here)
          if (!g.open(bc, br) || w.bombAt(bc, br)) continue;
          int dx = dist[size_t(g.idx(xc, xr))];
          if (dx < 0 || dx + 2 + kSave > dy || !canPlaceOn(w.at(xc, xr)) || spoils(xc, xr)) continue;
          if (bestX < 0 || dx < dist[size_t(bestX)]) bestX = g.idx(xc, xr);
        }
        if (bestX < 0) continue;
        int xc = bestX % w.cols, xr = bestX / w.cols, bc = xc - d[0], br = xr - d[1];
        // Cover: the nearest cell from the kick cell out of the spot's blast.
        std::vector<int> d3, prev3;
        g.bfs(bc, br, d3, prev3);
        int cov = -1;
        for (int k = 0; k < w.cols * w.rows; k++)
          if (d3[size_t(k)] >= 0 && !inBlast[size_t(k)] && k != bestX && (cov < 0 || d3[size_t(k)] < d3[size_t(cov)])) cov = k;
        if (cov < 0) continue;
        auto p1 = g.pathTo(prev, g.pc, g.pr, xc, xr);
        std::vector<int> seq{bestX, g.idx(bc, br), bestX};
        auto p3 = g.pathTo(prev3, bc, br, cov % w.cols, cov / w.cols);
        // (from the kick cell back over x, then on to the cover)
        std::vector<int> d4, prev4;
        g.bfs(xc, xr, d4, prev4);
        if (d4[size_t(cov)] >= 0) p3 = g.pathTo(prev4, xc, xr, cov % w.cols, cov / w.cols);
        else seq.pop_back();
        seq.insert(seq.end(), p3.begin() + 1, p3.end());
        Cand c;
        c.req.path = g.waypoints(p1);
        c.req.post = {kPadA, kPadA};
        c.req.path2 = g.waypoints(seq);
        c.req.detEnd = w.p.remote ? 1 + mine : 0;
        int t1 = kWalkFPT * wpSteps(c.req.path) + kSettle, t2 = kWalkFPT * int(seq.size()) + kSettle;
        int wait = int((w.p.remote ? 30 + kFlameFrames : kNewFuse + kFlameFrames) * eScale_ + 0.5);
        c.commit = t1 + 2 + t2 + wait;
        c.req.frames = c.commit + tail_;
        if (w.p.remote) c.afterB = kAfterB;
        else c.afterA = 2 + wait + 4;
        // (played through its blast, a bomb to spare or not: mid-slide the
        // next decision sees it where it was laid and kicks another for the
        // same task; whole game: four kicks in a row for 2-7's crystal)
        c.endC = cov % w.cols;
        c.endR = cov / w.cols;
        c.want = want;
        char b[200];
        c.landC = yc, c.landR = yr;
        std::snprintf(b, sizeof b, "%s: bomb at (%d,%d), kicked to (%d,%d), cover (%d,%d)", what.c_str(), xc, xr, yc, yr, c.endC, c.endR);
        c.what = b;
        out.push_back(c);
      }
    };
    // Throw (glove, docs/mechanics.md 10b): lay a bomb, lift it (A held),
    // face a way and let go; it flies over walls and blocks and lands
    // about 3 cells ahead (up: 5, from 16 px above P1: throwOffset's last
    // frame). A spot (yc,yr) is thrown to from x when x is well nearer,
    // or the spot can't be walked to at all (user: "throwing bombs clears
    // stages very fast"). Cover out of the spot's blast; the run decides.
    // One throw from (xc,xr) facing di onto (yc,yr) (goap.hpp throwLand:
    // wraps at the map's edges).
    auto throwCand = [&](int xc, int xr, int di, int yc, int yr, Cand::Want want, const std::string& what, std::vector<Cand>& out) {
      if (!w.p.glove || w.p.bombs <= 0 || !w.inside(xc, xr) || !w.inside(yc, yr)) return;
      int k = g.idx(xc, xr);
      if (dist[size_t(k)] < 0 || !canPlaceOn(w.at(xc, xr)) || w.bombAt(xc, xr) || spoils(xc, xr)) return;
      // (where it goes off counts, not only where it is laid: 4-2, thrown to
      // (26,6) for the panel (26,5) it undid (26,10), and the other way
      // round: 132 times, the timer)
      if (usualFailed_ && spoils(yc, yr)) return;
      std::vector<Cell> blast = blastCells(w, yc, yr, std::max(1, w.p.fire), w.p.pierce);
      std::vector<uint8_t> inBlast(size_t(w.cols * w.rows), 0);
      for (const Cell& x : blast) inBlast[size_t(g.idx(x.c, x.r))] = 1;
      inBlast[size_t(g.idx(yc, yr))] = 1;
      std::vector<int> d3, prev3;
      g.bfs(xc, xr, d3, prev3);
      int cov = -1;
      for (int q = 0; q < w.cols * w.rows; q++)
        if (d3[size_t(q)] >= 0 && !inBlast[size_t(q)] && (cov < 0 || d3[size_t(q)] < d3[size_t(cov)])) cov = q;
      if (cov < 0) return;
      static const uint16_t dirPad[4] = {kPadUp, kPadDown, kPadLeft, kPadRight};
      static const char* dn[4] = {"up", "down", "left", "right"};
      auto p1 = g.pathTo(prev, g.pc, g.pr, xc, xr);
      auto p3 = g.pathTo(prev3, xc, xr, cov % w.cols, cov / w.cols);
      Cand c;
      c.req.path = g.waypoints(p1);
      c.req.post = {kPadA, 0, 0};
      c.req.post.insert(c.req.post.end(), kLiftFrames - 4, kPadA);
      c.req.post.push_back(uint16_t(kPadA | dirPad[di]));
      c.req.post.push_back(0);
      c.req.post.insert(c.req.post.end(), size_t(kThrowFrames), 0);  // (the flight, P1 still)
      if (p3.size() >= 2) c.req.path2 = g.waypoints(p3);
      c.req.detEnd = w.p.remote ? 1 + mine : 0;
      int t1 = kWalkFPT * wpSteps(c.req.path) + kSettle, t2 = kWalkFPT * int(p3.size()) + kSettle;
      int wait = int((w.p.remote ? 30 + kFlameFrames : kNewFuse + kFlameFrames) * eScale_ + 0.5);
      c.commit = t1 + int(c.req.post.size()) + t2 + wait;
      c.req.frames = c.commit + tail_;
      if (w.p.remote) c.afterB = kAfterB;
      c.endC = cov % w.cols;
      c.endR = cov / w.cols;
      c.want = want;
      char b[200];
      c.landC = yc, c.landR = yr;
      std::snprintf(b, sizeof b, "%s: bomb at (%d,%d), thrown %s to (%d,%d), cover (%d,%d)", what.c_str(), xc, xr, dn[di], yc, yr, c.endC,
                    c.endR);
      c.what = b;
      out.push_back(c);
    };
    // Throw (glove, docs/mechanics.md 10b): lay a bomb, lift it (A held),
    // face a way and let go; it flies over walls, blocks, holes and water
    // and lands 3 cells ahead (5 up). A spot P1 can also walk to is thrown
    // to when the thrower's cell is well nearer (user: "throwing bombs
    // clears stages very fast"); spots P1 can't reach come from the plan
    // (goap.cpp standCell). The run decides.
    auto throwCands = [&](int yc, int yr, Cand::Want want, const std::string& what, std::vector<Cand>& out) {
      if (!w.p.glove || !w.inside(yc, yr) || w.bombAt(yc, yr) || !walkableClass(w.at(yc, yr))) return;
      for (const Item& it : w.items)
        if (it.c == yc && it.r == yr) return;
      const int dy = dist[size_t(g.idx(yc, yr))];
      const int kSave = 4;
      auto free = [&](int qc, int qr) {
        if (!w.inside(qc, qr) || !walkableClass(w.at(qc, qr)) || !canPlaceOn(w.at(qc, qr)) || w.bombAt(qc, qr)) return false;
        for (const Item& it : w.items)
          if (it.c == qc && it.r == qr) return false;
        return true;
      };
      for (int di = 0; di < 4; di++)
        throwSources(w.cols, w.rows, yc, yr, di, free, [&](int xc, int xr, int) {
          if (!w.inside(xc, xr)) return;
          int dx0 = dist[size_t(g.idx(xc, xr))];
          if (dx0 < 0 || (dy >= 0 && dx0 + kSave > dy)) return;
          throwCand(xc, xr, di, yc, yr, want, what, out);
        });
    };
    // Covers enemies are likely to come by go last for every bomb move, not
    // just kills: the enemy model rolled once with no bomb, P1 where it is
    // (2-2: a cover at the end of a dead end, a 0x86 walked in after P1).
    std::vector<EnemyRun> amb;
    bool ambRolled = false;
    auto ambient = [&]() -> Risk {
      if (!ambRolled) {
        ambRolled = true;
        bool any = false;
        for (const Enemy& q : w.enemies)
          if (EnemyModel::modelled(q) && std::abs(q.col() - g.pc) + std::abs(q.row() - g.pr) <= 16) any = true;
        if (any) amb = EnemyModel(w, 700, uint32_t(w.frame) * 2654435761u + 7, eScale_).roll(nullptr, g.pc, g.pr, 16);
      }
      if (amb.empty()) return nullptr;
      return [&amb](int c, int r, int t0, int t1) { return EnemyModel::nearOdds(amb, c, r, t0, t1); };
    };
    auto walkCand = [&](int tc, int tr, Cand::Want want, const std::string& what) {
      Cand c;
      auto p = g.pathTo(prev, g.pc, g.pr, tc, tr);
      c.req.path = g.waypoints(p);
      c.commit = kWalkFPT * wpSteps(c.req.path) + kSettle;
      c.req.frames = c.commit + tail_;
      c.want = want;
      if (want != Cand::Exit) c.endC = tc, c.endR = tr;
      c.what = what + ": walk to (" + std::to_string(tc) + "," + std::to_string(tr) + ")";
      return c;
    };

    // Every spot that lights a panel undoes a done mode 1 panel (4-3 played
    // on from 4-2 with fire 3: 13000 frames by (3,24), each blast over it
    // also over (2,23)/(2,25)): bomb a spot of a set whose blasts, XORed,
    // light exactly what is left (paritySpots), done panels or not.
    auto parity = [&](std::vector<Cand>& cs) {
      undoPanels = true;
      std::vector<int> spots;
      for (int x = 0; x < w.cols * w.rows; x++)
        if (dist[size_t(x)] >= 0 && canPlaceOn(w.map[size_t(x)]) && !w.bombAt(x % w.cols, x / w.cols) &&
            !bombDropped(x) && !spoils(x % w.cols, x / w.cols))
          spots.push_back(x);
      std::vector<int> set = paritySpots(w, spots);
      std::stable_sort(set.begin(), set.end(), [&](int a, int b) {
        bool ca = covers(w, a % w.cols, a / w.cols, task.c, task.r), cb = covers(w, b % w.cols, b / w.cols, task.c, task.r);
        return ca != cb ? ca : dist[size_t(a)] < dist[size_t(b)];
      });
      for (size_t i = 0; i < set.size() && i < 2; i++)
        bombCands(set[i] % w.cols, set[i] / w.cols, Cand::Change, tname + " (parity)", 6, cs, ambient());
      undoPanels = false;
    };
    // The blast of a bomb at (xc,xr) would burn a wanted item P1 can walk
    // to: pick it up first (5-5 played on from 5-4: the open-way push from
    // (7,10) burnt the fire-up at (3,10), the plan had no step for it; 22000
    // frames in survive, the timer ran out. 5-6 played on: the way to the
    // push of (11,4) bombs (13,4) from (12,4), over the fire-up at (12,5)).
    // With anyItem, any item there (the unwanted ones are soft blocks by
    // now): a spot with no move at all may be a pocket whose one way out is
    // over an item the blast burns (3-1, whole game: the panel (15,8) is
    // bombed only from (14,8), out by the speed-up (14,7) alone; with it
    // burnt the flame runs up column 14 to the gate. 1000 frames in survive
    // until P1 wandered onto it).
    auto itemFirst = [&](int xc, int xr, std::vector<Cand>& cs, bool anyItem = false) {
      if (dist[size_t(g.idx(xc, xr))] < 0 || !canPlaceOn(w.at(xc, xr)) || w.bombAt(xc, xr)) return;
      for (const Cell& x : blastCells(w, xc, xr, w.p.fire, w.p.pierce)) {
        if (x.c == xc && x.r == xr) continue;
        bool item = false;
        for (const Item& it : w.items)
          item |= it.c == x.c && it.r == x.r && (anyItem || wantedItem(it.kind, w.p) || gloveWanted(it.kind, w));
        if (item && dist[size_t(g.idx(x.c, x.r))] >= 0) {
          cs.push_back(walkCand(x.c, x.r, Cand::Change, tname + " (item in the blast)"));
          return;
        }
      }
    };
    bool undoneForSwitch = false;
    std::vector<Cand> cs;
    // Where the task is done from; if a soft block is in the way, bomb the
    // first one on the route instead.
    int sc = st.standC, sr = st.standR;
    // With softpass P1 walks into a soft block but can't place a bomb in it:
    // a stand on one is bombed first, from a cell whose blast reaches it
    // (5-6: "push 11,4 from 13,4 via 13,4", the soft (13,4)).
    if (w.p.softpass && dist[size_t(g.idx(sc, sr))] >= 0 && breakable(w.at(sc, sr))) {
      std::vector<std::pair<int, int>> xs;
      for (int x = 0; x < w.cols * w.rows; x++)
        if (dist[size_t(x)] >= 0 && covers(w, x % w.cols, x / w.cols, sc, sr)) xs.push_back({dist[size_t(x)], x});
      std::sort(xs.begin(), xs.end());
      int tried = 0;
      for (auto& [d, x] : xs) {
        if (tried >= 2 || bombDropped(x)) continue;
        size_t n0 = cs.size();
        bombCands(x % w.cols, x / w.cols, Cand::Change, "clear the way to " + tname, 4, cs, ambient());
        tried += cs.size() > n0;
      }
      for (size_t i = 0; i < xs.size() && cs.empty(); i++) itemFirst(xs[i].second % w.cols, xs[i].second / w.cols, cs);
      if (!cs.empty() && tryCands(cs, live, o, 8)) return;
      cs.clear();
    }
    // (with softpass a stand in a soft block is walked to but takes no
    // bomb: clear the way to it as when P1 can't walk there; 4-1. P1 in a
    // soft block itself first steps out to the nearest cell a bomb goes
    // down on: the way is cleared from there.)
    if (w.p.softpass && breakable(w.at(sc, sr)) && breakable(w.at(g.pc, g.pr))) {
      int best = -1;
      for (int x = 0; x < w.cols * w.rows; x++)
        if (dist[size_t(x)] > 0 && canPlaceOn(w.at(x % w.cols, x / w.cols)) && !w.bombAt(x % w.cols, x / w.cols) &&
            (best < 0 || dist[size_t(x)] < dist[size_t(best)]))
          best = x;
      if (best >= 0) {
        std::vector<Cand> oc{walkCand(best % w.cols, best / w.cols, Cand::Live, "out of the soft block for " + tname)};
        if (tryCands(oc, live, o, 1)) return;
      }
    }
    if (dist[size_t(g.idx(sc, sr))] < 0 || (w.p.softpass && breakable(w.at(sc, sr)))) {
      // The first soft block on the route, from the cell before it, else
      // from any cell whose blast reaches it; a cell that failed 3 times
      // (the game won't take a bomb there) is dropped, and a soft block no
      // cell is left for is routed around. One no cell by the route's way in
      // reaches is first come at from another side (5-2 played on: the
      // stand (16,4) for the push of (16,6) is a soft block reached from
      // (16,3), a panel that takes no bomb, so no move; the way in from
      // (16,5), one block more, was never tried. 10000 frames, the timer).
      std::vector<int> tried;
      std::set<int> bad = badSoftNow();
      std::set<std::pair<int, int>> badIn;
      int lastK = -1, firstX = -1;  // (the first route's bomb cell)
      // Round 2, for a task other than the gate's: the same, with blasts
      // that reach the gate (3-1 played on from the whole game, after the
      // pocket fix: the one spot for the stand (13,8), (14,8), lights the
      // gate (14,2) up column 14 with fire 10; survive till the timer. Not
      // in round 1: 5-1 then lit the gate where another side was the way.)
      bool gateRound = false;
      for (int round = 0; round < 2 && cs.empty(); round++) {
        if (round == 1 && task.kind == TaskKind::EnterGate) break;
        gateRound = round == 1;
        badIn.clear();
        std::pair<int, int> lastEntry{-1, -1}, lastJump{-1, -1};  // (the last pass's bans)
        for (int pass = 0; pass < 6 && cs.empty(); pass++) {
          if (gateRound) gateHit = true;
          auto route = g.softRoute(sc, sr, bad, badIn);
          size_t i = 1;
          while (i < route.size() && !breakable(w.at(route[i] % w.cols, route[i] / w.cols))) i++;
          if (i >= route.size()) {
            // No other side to come at: if a jump got the route there, a way
            // there without the jump instead.
            if (lastJump.first < 0) break;
            badIn.erase(lastEntry), badIn.insert(lastJump), lastJump = {-1, -1};
            continue;
          }
          int k = route[i], kc = k % w.cols, kr = k / w.cols;
          std::vector<std::pair<int, int>> xs{{-1, route[i - 1]}};
          if (firstX < 0) firstX = route[i - 1];
          for (int x = 0; x < w.cols * w.rows; x++)
            if (x != route[i - 1] && dist[size_t(x)] >= 0 && covers(w, x % w.cols, x / w.cols, kc, kr))
              xs.push_back({dist[size_t(x)], x});
          std::sort(xs.begin(), xs.end());
          for (auto& [d, x] : xs) {
            if (bombDropped(x) || tried.size() >= 2) continue;
            size_t n0 = cs.size();
            bombCands(x % w.cols, x / w.cols, Cand::Change, "clear the way to " + tname, 4, cs, ambient());
            if (cs.size() > n0) tried.push_back(x);
          }
          // (sealed in by done panels, every way out undoes one: 4-6, the
          // (7..9,21..24) pocket, 20000 frames by its done panels)
          if (cs.empty() && !undoPanels) {
            undoPanels = true, pass--;
            continue;
          }
          // (the blocks before the gate are broken only by a blast that reaches
          // it: 4-4 played on with a pierce bomb, fire 4: (7,6) was the one
          // spot for (7,5)/(7,4) and its flame went on to the gate (7,3);
          // 18000 frames by it. The enemies it brings back are planned again.)
          if (cs.empty() && !gateHit && task.kind == TaskKind::EnterGate) {
            gateHit = true, pass--;
            continue;
          }
          undoPanels = false, gateHit = gp.gateHits;
          // Next pass, another way: into the block from another side; and if
          // there is none but the route got to this side by a jump (a spring,
          // a lane: one way), a way to this side without the jump (3-1 played
          // on from the whole game: the stand (13,8) is a soft block whose one
          // other side, (14,8), the spring (12,8) lands by, a pocket no bomb
          // there has cover in; the way in by the soft (14,7) above was never
          // tried. Three time ups.)
          if (cs.empty()) {
            lastEntry = {route[i - 1], k}, lastJump = {-1, -1};
            for (size_t j = i - 1; j >= 1 && lastJump.first < 0; j--) {
              int a = route[j - 1], b = route[j];
              if (std::abs(a % w.cols - b % w.cols) + std::abs(a / w.cols - b / w.cols) != 1) lastJump = {a, b};
            }
            badIn.insert(lastEntry);
            lastK = k;
          }
        }
      }
      gateHit = gp.gateHits;
      if (cs.empty() && lastK >= 0) badSoft_[lastK] = w.frame;
      // (no way to the stand: 4-5 played on, (29,10) lit only from the soft
      // (28,10), which only a bomb on the panel itself breaks; every spot in
      // column 29 also undoes (29,8) and (29,6). 15000 frames, the timer.)
      if (cs.empty() && task.kind == TaskKind::TogglePanel) parity(cs);
      if (cs.empty() && firstX >= 0) itemFirst(firstX % w.cols, firstX / w.cols, cs);
      if (cs.empty() && firstX >= 0) itemFirst(firstX % w.cols, firstX / w.cols, cs, true);
      // Still nothing: P1 is in a pocket whose way to the stand has no
      // cover. Open it up: the nearest spots that break any soft block and
      // have cover (3-1, whole game: P1 at (14,8), the stand (13,8) a soft
      // block bombed only from (14,8), no cover; (14,9) breaks (14,7) and
      // (14,10) with cover (15,8). 14000 frames in survive, the timer).
      // Not with bombs or flames out: their blasts may open it (2-2's
      // flame wait).
      if (cs.empty() && w.bombs.empty() && std::find(w.map.begin(), w.map.end(), '*') == w.map.end()) {
        std::vector<std::pair<int, int>> os;
        for (int x = 0; x < w.cols * w.rows; x++) {
          if (dist[size_t(x)] < 0 || bombDropped(x)) continue;
          bool opens = false;
          for (const Cell& y : blastCells(w, x % w.cols, x / w.cols, w.p.fire, w.p.pierce)) opens |= breakable(w.at(y.c, y.r));
          if (opens) os.push_back({dist[size_t(x)], x});
        }
        std::sort(os.begin(), os.end());
        for (size_t i = 0; i < os.size() && i < 6 && cs.empty(); i++)
          bombCands(os[i].second % w.cols, os[i].second / w.cols, Cand::Change, "open the way to " + tname, 4, cs, ambient());
      }
      if (!cs.empty() && tryCands(cs, live, o, 8)) return;
      for (int x : tried) {
        if (frame_ - bombFailAt_[x] >= 2 * kBadSoftTTL) bombFails_[x] = 0;  // (worn off: count afresh)
        bombFails_[x]++, bombFailAt_[x] = frame_;
      }
      itemFailed();
      return survive(w, live, o, ("way to " + tname).c_str());
    }
    switch (task.kind) {
      case TaskKind::EnterGate:
        // Riding and the gate still shut (the plan has nothing left to
        // kill): the mount's own 0x99 rider is parked dormant while P1 rides
        // (3-1: 10000 frames by the shut gate on a 0x98).
        if (riding && !w.gateOpen && getOff()) return;
        cs.push_back(walkCand(task.c, task.r, Cand::Exit, tname));
        {
          // The way in crosses an idle mount (or P1 rides one): boarding it
          // wakes its parked rider, which keeps the exit blocked (3-1: a
          // 0x98 idle on (14,4), the only cell into the gate's corridor;
          // 12000 frames by the open gate until it wandered off). Ride it
          // up to the cell before the gate, bomb P1 off it there (a flame
          // on P1 riding costs the mount, not a heart), then step in.
          auto p = g.pathTo(prev, g.pc, g.pr, task.c, task.r);
          bool mount = riding;
          for (const Enemy& e : w.enemies)
            if ((e.type == 0x90 || e.type == 0x98) && (e.be & 0xC000) == 0x8000 && w.inside(e.col(), e.row()))
              mount |= std::find(p.begin(), p.end(), g.idx(e.col(), e.row())) != p.end();
          int k = p.size() >= 2 ? p[p.size() - 2] : -1;
          if (mount && k >= 0 && w.p.bombs > 0 && mine == 0 && canPlaceOn(w0.at(k % w.cols, k / w.cols))) {
            Cand c;
            std::vector<int> p1(p.begin(), p.end() - 1);
            c.req.path = g.waypoints(p1);
            int wait = int((w.p.remote ? 30 : kNewFuse) * eScale_ + 0.5);
            c.req.post = {kPadA, kPadA};
            c.req.post.insert(c.req.post.end(), size_t(wait), 0);
            if (w.p.remote) c.req.post.insert(c.req.post.end(), 4, kPadB);
            c.req.post.insert(c.req.post.end(), size_t(kFlameFrames + 20), 0);
            c.req.path2 = g.waypoints({k, p.back()});
            c.commit = kWalkFPT * (wpSteps(c.req.path) + 1) + int(c.req.post.size()) + kSettle;
            c.req.frames = c.commit + tail_;
            c.want = Cand::Exit;
            c.what = tname + ": ride the mount in, bomb off it at (" + std::to_string(k % w.cols) + "," + std::to_string(k / w.cols) + ")";
            cs.push_back(c);
          }
        }
        break;
      case TaskKind::PickItem:
        cs.push_back(walkCand(task.c, task.r, Cand::Change, tname));
        break;
      case TaskKind::BombSoft:
      case TaskKind::TogglePanel:
      case TaskKind::LightCrystal:
      case TaskKind::PushBlock:
      case TaskKind::PressButton:
      case TaskKind::SpawnPlatform:
      case TaskKind::FlipSwitch:
        if (st.throwDir >= 0) {  // (the plan throws it: e.g. to an island)
          throwCand(sc, sr, st.throwDir, st.landC, st.landR, Cand::Change, tname, cs);
          if (dist[size_t(g.idx(st.landC, st.landR))] >= 0) bombCands(st.landC, st.landR, Cand::Change, tname, 6, cs, ambient());
          if (!cs.empty() && tryCands(cs, live, o, 12)) return;
          throwBad_[throwKey(st)] = frame_;
          cs.clear();
          break;
        }
        bombCands(sc, sr, Cand::Change, tname, 6, cs, ambient());
        // A push plays on to the flames' end: the block slides a while and a
        // plan made mid-slide is wrong (5-5 with kAfterB: a push chain went
        // to no plan, 19000 frames, the timer).
        if (task.kind == TaskKind::PushBlock)
          for (Cand& c : cs)
            if (c.afterB) c.afterB = int((30 + kFlameFrames) * eScale_ + 0.5);
        if (!cs.empty()) {  // (a kick or throw first, to a spot a plain bomb also works from)
          std::vector<Cand> kc;
          kickCands(sc, sr, Cand::Change, tname, kc);
          throwCands(sc, sr, Cand::Change, tname, kc);
          cs.insert(cs.begin(), kc.begin(), kc.end());
        }
        if (cs.empty()) itemFirst(sc, sr, cs);
        if (cs.empty()) itemFirst(sc, sr, cs, true);
        if (cs.empty() && task.kind == TaskKind::TogglePanel) parity(cs);
        // Every spot for it undoes a done mode 1 panel: so be it, the plan
        // lights it again (5-5 played on with fire 6: the push of (4,4) into
        // (3,4) is from row 4 only, every blast there reaches (10,4); 14000
        // frames in survive, the timer).
        if (cs.empty() && task.kind != TaskKind::TogglePanel) {
          undoneForSwitch = task.kind == TaskKind::FlipSwitch;
          undoPanels = true;
          bombCands(sc, sr, Cand::Change, tname + " (undoes a panel)", 6, cs, ambient());
          undoPanels = false;
        }
        break;
      case TaskKind::HurtBoss: {
        // The boss's path: one run with P1 holding still, every boss object's
        // position per frame. A bomb at x (reached in d cells after `wait`)
        // hurts it if, while the flames are out, one of its sense points is
        // in the blast, and none was on x from the drop to the blast (a bomb
        // on a sense point is eaten, BossEatBomb). Earliest first;
        // the oracle checks each (a boss reacts to P1, e.g. 1-8's strikes).
        const int kMaxD = 12, kMaxWait = 120;
        const int fuse = int(kNewFuse * eScale_ + 0.5), flame = int(kFlameFrames * eScale_ + 0.5);
        SimReq probe;
        probe.path = g.waypoints({g.idx(g.pc, g.pr)});
        probe.frames = int(fpc_ * kMaxD) + kMaxWait + 4 + fuse + flame;
        probe.bossRecords = bossRecords_;
        probe.wantBoss = true;
        std::vector<SimOut> pout;
        o.run({probe}, pout);
        sims_++;
        if (pout.empty() || pout[0].btrace.empty()) return survive(w, live, o, tname.c_str());
        const std::vector<int16_t>& bt = pout[0].btrace;
        const int nb = int(bossRecords_.size()), pf = int(bt.size()) / (2 * nb);
        bool form2 = false, form2Hurt = false;
        for (const BossObj& b : w.bosses) form2 |= throwOnly(b), form2Hurt |= b.does == BossDoes::FinalIsHurt;
        if (form2) {
          // With the glove: from a cell within reach, place a bomb, lift it
          // (A again, held: status 3 then 6, ~14 frames), face a way
          // and let go. The bomb flies ~12 frames (kThrowPath,
          // measured in 5-8) and blows up where it meets the body. A cell
          // and way whose flight meets the body's probed path, out of P1's
          // own blast cross, go to the oracle; a hit lowers its HP.
          if (!w.p.glove || w.p.bombs <= 0 || form2Hurt) return survive(w, live, o, (tname + " (no throw now)").c_str());
          struct T { int hitAt, d, k, dir; };
          std::vector<T> ts;
          const uint16_t dirPad[4] = {kPadUp, kPadDown, kPadLeft, kPadRight};
          for (int k = 0; k < w.cols * w.rows; k++) {
            int d = dist[size_t(k)];
            if (d < 0 || d > kMaxD || !canPlaceOn(w.at(k % w.cols, k / w.cols)) || w.bombAt(k % w.cols, k / w.cols)) continue;
            int px = (k % w.cols) * 16 + 8, py = (k / w.cols) * 16 + 7;
            int tRel = int(fpc_ * d + 0.5) + 2 + kLiftFrames;
            for (int di = 0; di < 4; di++)
              for (int j = 4; j <= kThrowFrames; j++) {
                int f = tRel + j;
                if (f >= pf) break;
                int dx, dy;
                throwOffset(di, j, dx, dy);
                bool hit = false;
                for (int b = 0; b < nb && !hit; b++) {
                  if (!throwOnly(w.bosses[size_t(b)])) continue;
                  int x = bt[size_t(2 * (nb * f + b))], y = bt[size_t(2 * (nb * f + b) + 1)];
                  hit = std::abs(px + dx - x) <= 24 && std::abs(py + dy - y) <= 24;
                }
                if (!hit) continue;
                int bc = (px + dx) >> 4, br = (py + dy) >> 4;  // (it blows up there: not in P1's cross)
                bool cross = (br == k / w.cols && std::abs(bc - k % w.cols) <= w.p.fire) ||
                             (bc == k % w.cols && std::abs(br - k / w.cols) <= w.p.fire);
                if (!cross) ts.push_back({f, d, k, di});
                break;
              }
          }
          std::sort(ts.begin(), ts.end(), [](const T& a, const T& b) { return a.hitAt != b.hitAt ? a.hitAt < b.hitAt : a.d < b.d; });
          if (ts.size() > 6) ts.resize(6);
          for (const T& t : ts) {
            static const char* dn[4] = {"up", "down", "left", "right"};
            Cand c = walkCand(t.k % w.cols, t.k / w.cols, Cand::BossHit, tname + " (throw " + dn[t.dir] + ")");
            c.req.post = {kPadA, 0, 0};
            c.req.post.insert(c.req.post.end(), kLiftFrames - 4, kPadA);
            c.req.post.push_back(uint16_t(kPadA | dirPad[t.dir]));
            c.req.post.push_back(0);
            c.commit += int(c.req.post.size()) + kThrowFrames;
            c.req.frames = c.commit + tail_;
            cs.push_back(c);
          }
          if (!cs.empty() && tryCands(cs, live, o, 6)) return;
          return survive(w, live, o, (tname + " (no throw hits)").c_str());
        }
        // Sense cells at frame f (cell index per point), from the last frame's points.
        auto senseCells = [&](int f, std::vector<int>& out) {
          out.clear();
          for (int b = 0; b < nb; b++) {
            const BossObj& bo = w.bosses[size_t(b)];
            int x = bt[size_t(2 * (nb * f + b))], y = bt[size_t(2 * (nb * f + b) + 1)];
            for (auto& sp : bo.sense) {
              int c = (x + sp.first) >> 4, r = (y + sp.second) >> 4;
              if (w.inside(c, r)) out.push_back(g.idx(c, r));
            }
          }
        };
        std::vector<std::vector<int>> sense(static_cast<size_t>(pf));
        for (int f = 0; f < pf; f++) senseCells(f, sense[size_t(f)]);
        // (the contact boxes, for covers: a cell any box reaches in [t0, t1])
        auto boxed = [&](int c, int r, int t0, int t1) {
          int px = c * 16 + 8, py = r * 16 + 8;
          for (int f = std::max(0, t0); f <= std::min(pf - 1, t1); f += 2)
            for (int b = 0; b < nb; b++) {
              const BossObj& bo = w.bosses[size_t(b)];
              if (!bo.hasBox) continue;
              int x = bt[size_t(2 * (nb * f + b))], y = bt[size_t(2 * (nb * f + b) + 1)];
              if (x + bo.box[0] - 8 < px && px <= x + bo.box[1] + 7 && y + bo.box[2] - 8 < py && py <= y + bo.box[3] + 7)
                return 1.0;
            }
          return 0.0;
        };
        std::vector<uint8_t> inBlast(size_t(w.cols * w.rows));
        struct X { int boom, d, k, wait; };
        std::vector<X> xs;
        for (int k = 0; k < w.cols * w.rows; k++) {
          int d = dist[size_t(k)];
          if (d < 0 || d > kMaxD) continue;
          int xc = k % w.cols, xr = k / w.cols;
          if (!canPlaceOn(w.at(xc, xr)) || w.bombAt(xc, xr)) continue;
          std::fill(inBlast.begin(), inBlast.end(), 0);
          for (const Cell& x : blastCells(w, xc, xr, w.p.fire, w.p.pierce)) inBlast[size_t(g.idx(x.c, x.r))] = 1;
          for (int wait = 0; wait <= kMaxWait; wait += 8) {
            int tp = wait + int(fpc_ * d + 0.5) + 2, boom = tp + fuse;
            if (boom + flame / 2 >= pf) break;
            bool eaten = false;
            for (int f = tp; f <= boom && !eaten; f++)
              for (int q : sense[size_t(f)]) eaten |= q == k;
            if (eaten) continue;
            int hits = 0;
            for (int f = boom; f < boom + flame * 3 / 4; f++) {
              bool h = false;
              for (int q : sense[size_t(f)]) h |= inBlast[size_t(q)] != 0;
              hits += h;
            }
            if (hits >= 6) {
              xs.push_back({boom, d, k, wait});
              break;
            }
          }
        }
        std::sort(xs.begin(), xs.end(), [](const X& a, const X& b) { return a.boom != b.boom ? a.boom < b.boom : a.d < b.d; });
        if (xs.size() > 6) xs.resize(6);
        Risk risk = boxed;
        // (two covers each: the boss strikes back where P1 hides, so the
        // second is often the one that lives)
        std::vector<std::vector<Cand>> per;
        // P1's bombs already out: the run must show their hits too, and this
        // one's. A run is played only until P1 is in cover; the next bomb
        // is planned while this one ticks (the run lived through its blast).
        int out = 0;
        for (const Bomb& b : w.bombs) out += !b.enemyOwned && b.fuse > 0;
        for (const X& x : xs) {
          per.emplace_back();
          bombCands(x.k % w.cols, x.k / w.cols, Cand::BossHit, tname + " (wait " + std::to_string(x.wait) + ")", 2, per.back(),
                    risk, x.wait);
          for (Cand& c : per.back()) {
            c.req.pre.assign(size_t(x.wait), 0);
            c.req.frames += x.wait;
            int d1 = wpSteps(c.req.path), d2 = wpSteps(c.req.path2);
            c.commit = x.wait + kWalkFPT * (d1 + d2) + 2 * kSettle;
            c.drop = 1 + out;
            if (out) c.what += " (+" + std::to_string(out) + " out)";
          }
        }
        for (size_t y = 0; y < 2; y++)
          for (auto& p : per)
            if (y < p.size()) cs.push_back(p[y]);
        for (auto& p : per)
          for (Cand& c : p)
            if (c.extra) cs.push_back(c);
        if (senseStale_) cs.clear();  // (it senses nothing now: just get in place)
        if (!cs.empty() && tryCands(cs, live, o, 10)) return;
        // No timed hit from here. The cells whose blast holds a sense point
        // on the most frames of the boss's path (out of the contact boxes).
        cs.clear();
        std::vector<std::pair<int, int>> spots;  // (-score, idx)
        for (int k = 0; k < w.cols * w.rows; k++) {
          int d = dist[size_t(k)];
          if (d < 0 || d > kMaxD) continue;
          int xc = k % w.cols, xr = k / w.cols;
          if (!canPlaceOn(w.at(xc, xr)) || boxed(xc, xr, 0, pf - 1) > 0) continue;
          std::fill(inBlast.begin(), inBlast.end(), 0);
          for (const Cell& x : blastCells(w, xc, xr, w.p.fire, w.p.pierce)) inBlast[size_t(g.idx(x.c, x.r))] = 1;
          int score = 0;
          for (int f = 0; f < pf; f += 2) {
            bool h = false, on = false;
            for (int q : sense[size_t(f)]) h |= inBlast[size_t(q)] != 0, on |= q == k;
            score += h && !on;
          }
          if (score > 0) spots.push_back({-(score * 4 - d), k});
        }
        std::sort(spots.begin(), spots.end());
        // With the remote: a trap on the best of them, then cover; frame()
        // sets it off once a sense point is in its blast (4-8 in the world 4
        // run: fire 6 left no cover a fused bomb's timing lived through).
        const int kBossTraps = 2;
        if (w.p.remote && w.p.bombs >= 1 && mine < kBossTraps) {
          for (size_t i = 0; i < spots.size() && i < 3; i++) {
            int k = spots[i].second;
            if (w.bombAt(k % w.cols, k / w.cols)) continue;
            size_t n0 = cs.size();
            bombCands(k % w.cols, k / w.cols, Cand::Live, "trap for " + tname, 2, cs, risk);
            for (size_t j = n0; j < cs.size(); j++) {
              Cand& c = cs[j];
              int d1 = wpSteps(c.req.path), d2 = wpSteps(c.req.path2);
              c.req.detEnd = 0;
              c.afterA = c.afterB = 0;
              c.commit = kWalkFPT * (d1 + d2) + 2 * kSettle;
              c.req.frames = c.commit + tail_;
            }
          }
          if (!cs.empty() && tryCands(cs, live, o, 6)) {
            trapSince_ = w.frame;
            trapFor_ = -1;
            return;
          }
          cs.clear();
        }
        if (w.p.remote && mine > 0 && w.frame - trapSince_ < kTrapWait)
          return survive(w, live, o, "traps out: waiting for the boss");
        // Else get in place for the next hit, a few cells' walk at a time.
        for (size_t i = 0; i < spots.size() && cs.size() < 3; i++) {
          int k = spots[i].second;
          auto p = g.pathTo(prev, g.pc, g.pr, k % w.cols, k / w.cols);  // (here already: wait)
          g.cut(p, 5);
          Cand c = walkCand(p.back() % w.cols, p.back() / w.cols, Cand::Live, tname + " (get in place)");
          c.commit = p.size() == 1 ? 30 : hasJump(c.req.path) ? c.commit : std::min(c.commit, 60);
          cs.push_back(c);
        }
        if (!cs.empty() && tryCands(cs, live, o, 3)) return;
        survive(w, live, o, tname.c_str());
        return;
      }
      case TaskKind::KillEnemy: {
        killSlot_ = task.ref >= 0 && w.enemies[size_t(task.ref)].slot >= 4 ? w.enemies[size_t(task.ref)].slot - 4 : -1;
        // A dormant enemy sits in a soft block (docs/enemies.md): a blast
        // there only wakes it (flashing, immune for 128 frames), so the
        // step is the block, not a kill (4-1: every enemy starts so, and
        // "closing in" on one looped for 20000 frames).
        if (task.ref >= 0) {
          const Enemy& z = w.enemies[size_t(task.ref)];
          if (z.dormant() && w.inside(z.col(), z.row()) && breakable(w.at(z.col(), z.row()))) {
            std::vector<std::pair<int, int>> xs;
            for (int x = 0; x < w.cols * w.rows; x++)
              if (dist[size_t(x)] >= 0 && !bombDropped(x) && covers(w, x % w.cols, x / w.cols, z.col(), z.row()))
                xs.push_back({dist[size_t(x)], x});
            std::sort(xs.begin(), xs.end());
            // (the 2 nearest that give a move: 4-6, the two nearest spots
            // burnt the heart at (11,25), and the one on it was never tried)
            int got = 0;
            for (size_t i = 0; i < xs.size() && got < 2; i++) {
              size_t n0 = cs.size();
              bombCands(xs[i].second % w.cols, xs[i].second / w.cols, Cand::Change, "wake " + tname, 4, cs, ambient());
              got += cs.size() > n0;
            }
            // No blast reaches its block: soft blocks round it stop every
            // one. Break a neighbouring soft block first (4-1, whole game,
            // softpass: the 0x93 in (10,8) behind (10,7) and (10,9); closing
            // in on it looped 15000 frames, the timer).
            if (cs.empty()) {
              std::vector<std::pair<int, int>> ys;
              for (auto& d : {std::pair<int, int>{0, -1}, {0, 1}, {-1, 0}, {1, 0}}) {
                int nc = z.col() + d.first, nr = z.row() + d.second;
                if (!w.inside(nc, nr) || !breakable(w.at(nc, nr))) continue;
                for (int x = 0; x < w.cols * w.rows; x++)
                  if (dist[size_t(x)] >= 0 && !bombDropped(x) && covers(w, x % w.cols, x / w.cols, nc, nr)) ys.push_back({dist[size_t(x)], x});
              }
              std::sort(ys.begin(), ys.end());
              ys.erase(std::unique(ys.begin(), ys.end()), ys.end());
              for (size_t i = 0, got2 = 0; i < ys.size() && got2 < 2; i++) {
                size_t n0 = cs.size();
                bombCands(ys[i].second % w.cols, ys[i].second / w.cols, Cand::Change, "clear the way to wake " + tname, 4, cs, ambient());
                got2 += cs.size() > n0;
              }
            }
            if (!cs.empty() && tryCands(cs, live, o, 8)) return;
            cs.clear();
          }
        }
        // The remote with a bomb to spare: lay a trap where enemies are likely
        // to walk (the model's odds an enemy enters its blast within kTrapH),
        // go to cover and leave it; frame() sets it off when one is in. Traps
        // out and none to spare: wait for them a while before the usual kill
        // (its B presses would spend them).
        const int kMaxTraps = 3, kTrapH = 600;
        const double kGapBonus = 0.25;
        // Traps for this enemy that went off stale twice lately: it doesn't
        // come this way (2-6, world 2 run: the last 0x82 up past the fuse
        // line, traps by P1 at the bottom went off stale for 20000 frames,
        // the timer). Go after it instead, for a while.
        auto stale = trapStale_.find(killSlot_);
        bool trapsWork = stale == trapStale_.end() || stale->second.first < 2 || frame_ - stale->second.second > 4 * kTrapWait;
        if (w.p.remote && w.p.bombs >= 2 && mine < kMaxTraps && trapsWork) {
          EnemyModel tm(w, kTrapH, uint32_t(w.frame) * 2654435761u + 3, eScale_);
          auto runs = tm.roll(nullptr, g.pc, g.pr, 16);
          std::vector<std::pair<double, int>> spots;  // (-odds, idx)
          std::vector<uint8_t> in(size_t(w.cols * w.rows));
          for (int k = 0; k < w.cols * w.rows; k++) {
            int d = dist[size_t(k)];
            if (d < 0 || d > 8) continue;
            int xc = k % w.cols, xr = k / w.cols;
            if (!canPlaceOn(w.at(xc, xr)) || w.bombAt(xc, xr) || spoils(xc, xr)) continue;
            std::fill(in.begin(), in.end(), 0);
            for (const Cell& x : blastCells(w, xc, xr, w.p.fire, w.p.pierce)) in[size_t(g.idx(x.c, x.r))] = 1;
            int tp = int(fpc_ * d) + 2 + 30;  // (placed, P1 gone)
            int hits = 0, n = 0;
            for (const EnemyRun& er : runs) n = std::max(n, int(er.rolls.size()));
            for (int i = 0; i < n; i++) {
              bool h = false;
              for (const EnemyRun& er : runs)
                if (i < int(er.rolls.size()))
                  for (const auto& sp : er.rolls[size_t(i)])
                    if (sp.t1 >= tp && w.inside(sp.c, sp.r) && in[size_t(g.idx(sp.c, sp.r))]) h = true;
              hits += h;
            }
            // A gap a block left (it may grow back; a bomb on it keeps it
            // open, and enemies come through it) ranks higher.
            double gap = softSeen_.count(k) ? kGapBonus : 0;
            if (n && hits * 10 >= n * 4) spots.push_back({-double(hits) / n - gap + d / 100.0, k});
          }
          std::sort(spots.begin(), spots.end());
          for (size_t i = 0; i < spots.size() && i < 3; i++) {
            size_t n0 = cs.size();
            int k = spots[i].second;
            bombCands(k % w.cols, k / w.cols, Cand::Live, "trap for " + tname, 2, cs, ambient());
            for (size_t j = n0; j < cs.size(); j++) {
              Cand& c = cs[j];
              int d1 = wpSteps(c.req.path), d2 = wpSteps(c.req.path2);
              c.req.detEnd = 0;
              c.afterA = c.afterB = 0;
              c.commit = kWalkFPT * (d1 + d2) + 2 * kSettle;
              c.req.frames = c.commit + tail_;
              char b[48];
              std::snprintf(b, sizeof b, " (odds %.2f%s)", -spots[i].first + double(d1) / 100.0 - (softSeen_.count(k) ? kGapBonus : 0),
                            softSeen_.count(k) ? ", on a gap" : "");
              c.what += b;
            }
          }
          if (!cs.empty() && tryCands(cs, live, o, 6)) {
            trapSince_ = w.frame;
            trapFor_ = killSlot_;
            return;
          }
          cs.clear();
        }
        if (w.p.remote && mine > 0 && w.p.bombs < 2 && w.frame - trapSince_ < kTrapWait)
          return survive(w, live, o, "traps out: waiting for an enemy");
        // The enemy model (enemies.hpp) gives the odds a bomb at x kills:
        // reached in d cells after standing `wait` frames, it goes off at
        // wait + fpc*d + 2 + fuse. The best few cells go to the oracle, each
        // with covers enemies are unlikely to come by, and with a few waits:
        // the game's random choices follow P1's moves, so another wait is
        // another draw.
        const Enemy& e = w.enemies[size_t(task.ref)];
        const int kMaxD = 10, kRolls = 16;
        const int horizon = int(fpc_ * kMaxD) + 48 + 2 + int((kNewFuse + kFlameFrames) * eScale_) + kTail + 40;
        {
          char eb[64];
          std::snprintf(eb, sizeof eb, "lag: x%.2f real frames per logic frame", eScale_);
          if (verbose) log(eb);
        }
        EnemyModel em(w, horizon, uint32_t(w.frame) * 2654435761u + 1, eScale_);
        {
          // How long each stopped enemy stays put: one run of the real game
          // with P1 holding still (rests on timers the world view lacks).
          SimReq probe;
          probe.path = g.waypoints({g.idx(g.pc, g.pr)});
          probe.frames = horizon;
          probe.wantEnemies = true;
          std::vector<SimOut> pout;
          o.run({probe}, pout);
          sims_++;
          if (!pout.empty() && !pout[0].etrace.empty()) {
            const auto& et = pout[0].etrace;
            const size_t nf = et.size() / kEnemySlots;
            em.hold.assign(w.enemies.size(), -1);
            for (size_t i = 0; i < w.enemies.size(); i++) {
              int sl = w.enemies[i].slot - 4;
              if (sl < 0 || sl >= kEnemySlots || et[size_t(sl)] < 0) continue;
              size_t f = 1;
              while (f < nf && et[f * kEnemySlots + size_t(sl)] == et[size_t(sl)]) f++;
              em.hold[i] = int(f);
            }
          }
        }
        // One option: bomb at x after `wait`, the cover picked by the odds
        // of meeting an enemy there; its odds are for that exact plan (the
        // chasers head for P1 in that cover). score = kill odds x the odds no
        // enemy comes by the cover.
        struct X { double p, score; int t; Cand c; };
        auto option = [&](int xc, int xr, int d, int wait, X& out) {
          int tp = wait + int(fpc_ * d + 0.5) + 2;
          int boom = tp + int(kNewFuse * eScale_ + 0.5);
          ModelBomb mb{xc, xr, tp, boom, w.p.fire, w.p.pierce};
          auto trackTo = [&](const Cand& c) {
            int d2 = int(c.req.path2.size() / 2) - 1;
            return std::vector<P1At>{{0, g.pc, g.pr}, {tp - 2, xc, xr}, {tp + int(fpc_ * d2), c.endC, c.endR}};
          };
          std::vector<Cand> first;
          bombCands(xc, xr, Cand::Kill, "", 1, first);
          if (first.empty()) return false;
          auto runs = em.roll(&mb, trackTo(first[0]), kRolls);
          Risk risk = [&runs](int c, int r, int t0, int t1) { return EnemyModel::nearOdds(runs, c, r, t0, t1); };
          std::vector<Cand> pick;
          bombCands(xc, xr, Cand::Kill, "", 1, pick, risk, wait);
          if (pick.empty()) return false;
          if (pick[0].endC != first[0].endC || pick[0].endR != first[0].endR) runs = em.roll(&mb, trackTo(pick[0]), kRolls);
          int d2 = int(pick[0].req.path2.size() / 2) - 1, ty = tp + int(fpc_ * d2);
          double p = EnemyModel::killOdds(runs);
          double safe = 1 - EnemyModel::nearOdds(runs, pick[0].endC, pick[0].endR, ty - 8, boom + kFlameFrames + kTail);
          out = {p, p * safe, boom, pick[0]};
          char what[120];
          std::snprintf(what, sizeof what, "%s (odds %.2f, cover %.2f, wait %d): bomb at (%d,%d), cover (%d,%d)", tname.c_str(), p,
                        safe, wait, xc, xr, out.c.endC, out.c.endR);
          out.c.what = what;
          out.c.req.pre.assign(size_t(wait), 0);
          out.c.commit += wait;
          out.c.req.frames += wait;
          return true;
        };
        auto attack = [&] {
          std::vector<X> xs;
          for (int k = 0; k < w.cols * w.rows; k++) {
            int d = dist[size_t(k)];
            if (d < 0 || d > kMaxD) continue;
            int xc = k % w.cols, xr = k / w.cols;
            if (!canPlaceOn(w.at(xc, xr)) || w.bombAt(xc, xr)) continue;
            bool any = false;  // (an enemy that could get into range at all)
            for (const Enemy& q : w.enemies)
              if (EnemyModel::modelled(q) && std::abs(q.col() - xc) + std::abs(q.row() - xr) <= w.p.fire + 8) any = true;
            if (!any) continue;
            X best{-1, -1, 0, {}};
            for (int wait : {0, 24, 48}) {
              X x;
              if (option(xc, xr, d, wait, x) && x.score - wait / 400.0 > best.score - (best.p < 0 ? 0 : (best.c.req.pre.size() / 400.0)))
                best = x;
            }
            if (best.p >= 0.15 && best.score >= 0.1) xs.push_back(best);
          }
          std::sort(xs.begin(), xs.end(), [](const X& a, const X& b) { return a.score - a.t / 1000.0 > b.score - b.t / 1000.0; });
          if (xs.size() > 4) xs.resize(4);
          std::vector<std::vector<Cand>> per;
          for (const X& x : xs) per.push_back({x.c});
          if (verbose)  // (the real enemy tracks, to hold the model to)
            for (auto& pc : per)
              for (Cand& c : pc) c.req.wantEnemies = true;
          for (int extra : {0, 8, 16})
            for (auto& pc : per)
              for (const Cand& c0 : pc) {
                Cand c = c0;
                c.req.pre.resize(c.req.pre.size() + size_t(extra), 0);
                c.commit += extra;
                c.req.frames += extra;
                if (extra) c.what += " +" + std::to_string(extra);
                cs.push_back(c);
              }
          // (last: the cells by the target or the cell it heads for)
          std::vector<std::pair<int, int>> near;
          for (int k = 0; k < w.cols * w.rows; k++) {
            if (dist[size_t(k)] < 0) continue;
            int xc = k % w.cols, xr = k / w.cols;
            if (std::abs(xc - e.col()) + std::abs(xr - e.row()) > w.p.fire + 3) continue;
            if (covers(w, xc, xr, e.col(), e.row()) || covers(w, xc, xr, e.tc, e.tr)) near.push_back({dist[size_t(k)], k});
          }
          std::sort(near.begin(), near.end());
          for (size_t i = 0, got = 0; i < near.size() && got < 2; i++) {  // (two cells that give a move)
            size_t n0 = cs.size();
            bombCands(near[i].second % w.cols, near[i].second / w.cols, Cand::Kill, tname, 1, cs);
            got += cs.size() > n0;
          }
          return tryCands(cs, live, o, 14);
        };
        if (attack()) return;
        // Stuck, and every spot undoes a done mode 1 panel: so be it, the plan
        // lights it again (5-1, fire 10: the last 0x8A up and down row 4 with
        // the panel (8,4) in it; 10000 frames beside it, the timer).
        if (stuck_ && cs.empty()) {
          undoPanels = true;
          const bool done = attack();
          undoPanels = false;
          if (done) return;
        }
        // No bomb gets it yet: close in a few cells, then look again. Not
        // where a 0x91 sees P1 (5-3: P1 waited 2 cells below one for 9000
        // frames; it stood still at hp 0xFF the whole time, then got P1).
        cs.clear();
        // With traps out, a cell clear of (and not next to) every one of
        // their blasts first: the stale rule sets them off only with P1 out
        // of them (3-7, world 3: three traps out, closing in swung between
        // (3,6) and (4,8), each in one; 108000 frames, the timer).
        std::vector<uint8_t> trapIn;
        if (!remoteOrder_.empty()) remoteTrigger(w, remoteOrder_, &trapIn, false, true);
        auto inTrapNear = [&](int c, int r) {
          if (trapIn.empty()) return false;
          for (auto& d : {std::pair<int, int>{0, 0}, {0, -1}, {0, 1}, {-1, 0}, {1, 0}})
            if (w.inside(c + d.first, r + d.second) && trapIn[size_t((r + d.second) * w.cols + c + d.first)]) return true;
          return false;
        };
        int bestK = -1, bestD = INT_MAX;
        bool clearOfTraps = false;  // (then walked all the way, not cut)
        for (int pass = 0; pass < 2 && bestK < 0; pass++)
          for (int k = 0; k < w.cols * w.rows; k++) {
            if (dist[size_t(k)] <= 0) continue;
            if (pass == 0 && !trapIn.empty() && inTrapNear(k % w.cols, k / w.cols)) continue;
            // (not into a soft block, with softpass: no bomb goes down there,
            // the next move only steps out again; 4-2, whole game: 16000
            // frames between (24,6) and (23,8), the timer)
            if (breakable(w.at(k % w.cols, k / w.cols))) continue;
            int d = std::abs(k % w.cols - e.col()) + std::abs(k / w.cols - e.row());
            if (d >= 2 && d < bestD && !EnemyModel::x91Sees(w, e, k % w.cols, k / w.cols)) bestD = d, bestK = k, clearOfTraps = pass == 0 && !trapIn.empty();
          }
        if (bestK >= 0) {
          auto p = g.pathTo(prev, g.pc, g.pr, bestK % w.cols, bestK / w.cols);
          if (!clearOfTraps) g.cut(p, 4);
          int k = p.back();
          Cand c = walkCand(k % w.cols, k / w.cols, Cand::Live, tname + " (closing in)");
          if (!hasJump(c.req.path) && !clearOfTraps) c.commit = std::min(c.commit, 40);  // (never end one in the air)
          cs.push_back(c);
        }
        if (!cs.empty() && tryCands(cs, live, o, 4)) return;
        return survive(w, live, o, tname.c_str());
      }
    }
    if (cs.empty() || !tryCands(cs, live, o, 12)) {
      itemFailed();
      survive(w, live, o, tname.c_str());
    }
    else if (undoneForSwitch) switchDone_ = true;

  };
  std::string why0;
  std::set<int> tried;
  for (size_t sj = si; sj < gp.steps.size() && tried.size() < 3; sj++) {
    // (a later step: one P1 walks to now, not the exit: that ends the
    // stage, leaving the rest)
    const Step& sp = gp.steps[sj];
    if (sj > si && (gp.tasks[size_t(sp.task)].kind == TaskKind::EnterGate || dist[size_t(g.idx(sp.standC, sp.standR))] < 0))
      continue;
    if (!tried.insert(sp.task).second) continue;
    deferSurvive_ = true;
    deferWhy_.clear();
    doStep(gp.steps[sj]);
    deferSurvive_ = false;
    if (deferWhy_.empty()) return;
    if (why0.empty()) why0 = deferWhy_;
  }
  survive(w, live, o, why0.c_str());
}

}  // namespace sbm2
