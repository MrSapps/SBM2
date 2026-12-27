#include "capture.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "boss_state.hpp"
#include "readings.hpp"

namespace sbm2 {

namespace {

constexpr int kMapW = kFieldSize, kMapH = kFieldSize;

// The number of a cell of the field: row << 7 | column << 1.
struct CellAt {
  explicit CellAt(uint16_t cell) : c((cell & 0x7F) / 2), r(cell >> 7) {}
  int c, r;
  operator std::pair<int, int>() const { return {c, r}; }
};

// Tile code -> cell class (docs/worldview.md).
struct ClassTable {
  char t[256];
  ClassTable() {
    for (int i = 0; i < 256; i++) t[i] = '?';
    for (int i = 0x04; i <= 0x3F; i++) t[i] = '.';
    t[0x00] = '.';
    for (int i = 0x01; i <= 0x03; i++) t[i] = '*';
    for (int i = 0x40; i <= 0x43; i++) t[i] = 'b';
    // Floor the game won't take a bomb on (C0:30C8: the tile under P1 has
    // bit 6, or its low 6 bits are $01/$11): done panels etc. (2-5: a bomb
    // on the done panel $70 at (3,5) to push (5,5) was never placed).
    for (int i : {0x6F, 0x70, 0x72, 0x11}) t[i] = 'n';
    t[0x6B] = 'v';
    t[0x44] = 'i';
    for (int i = 0xC3; i <= 0xCF; i++) t[i] = '#';
    t[0xC2] = '%';
    t[0xC9] = 'g';
    t[0x49] = 'g';
    t[0xD3] = 'O';
    t[0xE2] = 'X';
    t[0xF5] = 'x';
    t[0xD0] = 'w';
    for (int i : {0xD2, 0xD5, 0xE0, 0xE1}) t[i] = 'm';
    t[0xD6] = 'B';
    t[0xE7] = 'F';
    t[0xCD] = 'K';
    t[0x4D] = 'k';
    t[0x4C] = 'S';
    t[0x36] = 'L';
    t[0x71] = '#';  // 4-4 (2,5), on top and under, where the spawner was bombed: solid as far as seen
    t[0x6A] = 'a';  // platform spawner (a flame on it: one more $DC)  // platform lane end (board cell, docs/mechanics.md 7)
    t[0x4B] = 'T';
    t[0x63] = 't';
    t[0x25] = 'c';
    t[0x65] = 'C';
    for (int i : {0x69, 0x73, 0x74}) t[i] = 'P';
    t[0x68] = 'y';
    t[0x64] = t[0x6E] = 's';
    t[0x14] = 'p';
    t[0x0E] = 'f';
    t[0x66] = '^';
    for (int i = 0x17; i <= 0x1A; i++) t[i] = '=';
  }
};
const ClassTable kClass;

char stepName(int v) {
  if (v >= 0x8000) v -= 0x10000;
  if (v == -0x80) return 'u';
  if (v == 0x80) return 'd';
  if (v == -2) return 'l';
  if (v == 2) return 'r';
  return '-';
}

}  // namespace

World captureWorld(const GameState& g, int frame) {
  World w;
  w.version = 1;
  w.frame = frame;
  w.stage = uint8_t(g.stage.number);
  w.time = g.clock.minutes * 60 + g.clock.seconds;
  w.ox = int16_t(g.scroll.stage_x);
  w.oy = int16_t(g.scroll.stage_y);
  const SpecialCell& light = g.field.light_switch[0];
  w.light = light.is_end() ? "none" : ((light.state & 1) ? "on" : "off");
  w.intro = g.stage.intro_runs != 0;

  auto raw = [&](int c, int r) { return int(tileAt(g, c, r)); };
  auto under = [&](int c, int r) { return int(tileUnder(g, c, r)); };
  int fill = raw(kMapW - 1, kMapH - 1), maxC = 0, maxR = 0;
  for (int r = 0; r < kMapH; r++)
    for (int c = 0; c < kMapW; c++)
      if (raw(c, r) != fill) {
        if (c > maxC) maxC = c;
        if (r > maxR) maxR = r;
      }
  w.cols = maxC + 1;
  w.rows = maxR + 1;
  for (int r = 0; r < w.rows; r++)
    for (int c = 0; c < w.cols; c++) {
      w.raw.push_back(uint8_t(raw(c, r)));
      w.rawUnder.push_back(uint8_t(under(c, r)));
      w.map.push_back(kClass.t[raw(c, r)]);
      w.under.push_back(kClass.t[under(c, r)]);
    }

  const uint16_t gate = g.exit.gate_cell;
  if (gate != 0 && gate != 0xFFFF) {
    w.hasGate = true;
    w.gateC = CellAt(gate).c;
    w.gateR = CellAt(gate).r;
    w.gateOpen = w.gateR < kMapH && raw(w.gateC, w.gateR) == 0x49;
  }
  // $C9 off the gate's cell: a mount standing idle while P1 rides one
  // (C1:C75A writes $C9 to its cell, solid, until P1 gets off; 3-3 rode
  // into one in a 1-wide way and stood there for 12000 frames).
  for (int r = 0; r < w.rows; r++)
    for (int c = 0; c < w.cols; c++)
      if (raw(c, r) == 0xC9 && !(w.hasGate && c == w.gateC && r == w.gateR)) w.map[size_t(r * w.cols + c)] = '#';

  Player& p = w.p;
  const ObjectRecord& one = playerOne(g);
  const int d = one.heading;
  p.x = playerAt(g).x;
  p.y = playerAt(g).y;
  p.dir = (d & 8) ? 'u' : (d & 4) ? 'd' : (d & 2) ? 'l' : (d & 1) ? 'r' : '-';
  p.hearts = one.kit.hearts;
  p.flash = (one.flags & 0x20) ? one.flash_time : 0;
  p.bombs = one.kit.bombs_left;
  p.maxbombs = one.kit.bombs;
  p.e0 = one.kit.speeds;
  p.fire = one.kit.flames + 1;
  p.pierce = one.kit.bomb_kind & 4;
  p.remote = one.kit.bomb_kind & 1;
  p.glove = one.kit.gloves;
  p.softpass = one.kit.block_pass;
  p.kick = one.kit.bomb_pass;
  p.lock = one.status;
  p.ride = one.mode & 0x8000;
  p.f4 = one.flags;
  p.f60 = one.mount;

  for (int i = 0; i < BombsState::kMost; i++) {
    const BombRecord& bomb = g.bombs.records[i];
    const int flags = bomb.state >> 8, kind = bomb.state & 0xFF;
    if (!(flags & 0x80)) continue;
    Bomb b;
    b.slot = i;
    b.c = (bomb.picture & 0x3F) / 2;
    b.r = bomb.picture >> 6;
    b.fuse = (flags & 0x40) ? 0 : bomb.fuse * 2;
    b.range = bomb.range + 1;
    b.enemyOwned = flags & 0x08;
    b.remote = kind & 1;
    b.pierce = kind & 4;
    b.magnet = flags & 0x10;
    b.flags = flags;
    w.bombs.push_back(b);
  }
  // 2-8 boss drops (docs/enemies.md 6b): a bomb falls at 2 px/f onto the
  // marker under it (same x) and goes off on landing, range 10. Each marker
  // is a bomb due when the faller lands (none seen yet: 60 frames).
  // slot -1: not in the bomb table.
  if (w.stage == 0x27) {
    std::vector<std::pair<int, int>> falls;
    for (int i = 1; i < kMostBossRecords; i++) {
      const BossRecord& part = g.boss.records[i];
      if (whatBossDoes(part) == BossDoes::BombFalls) falls.push_back({part.x, int16_t(part.y)});
    }
    for (int i = 1; i < kMostBossRecords; i++) {
      const BossRecord& part = g.boss.records[i];
      if (whatBossDoes(part) != BossDoes::MarksDrop) continue;
      int mx = part.x, my = part.y, t = 60;
      for (auto& f : falls)
        if (std::abs(f.first - mx) <= 2) t = std::max(0, (my - f.second) / 2 - 3);
      Bomb b;
      b.slot = -1;
      b.c = (mx + w.ox) / 16;
      b.r = (my + w.oy) / 16;
      b.fuse = t;
      b.range = 10;
      b.enemyOwned = true;
      bool dup = false;
      for (const Bomb& o : w.bombs) dup |= o.c == b.c && o.r == b.r;
      if (!dup) w.bombs.push_back(b);
    }
  }

  for (int slot = 0; slot < kEnemySlots; slot++) {
    const ObjectRecord& o = enemy(g, slot);
    const int in = o.state & 0xF000;
    if (in != 0x9000 && in != 0xA000) continue;
    auto speed = [&](uint16_t whole, uint16_t fraction, int negative) {
      const double v = whole + fraction / 65536.0;
      return (o.state & negative) ? -v : v;
    };
    Enemy e;
    e.slot = kFirstEnemySlot + slot;
    e.type = uint8_t(o.kind);
    // (positions wrap at 512 px like the field: 2-3's off-screen enemies in
    // the top rooms read 32 rows too far down)
    e.x = inWorld(g, o.x, o.y).x & 511;
    e.y = inWorld(g, o.x, o.y).y & 511;
    e.vx = speed(o.x_speed, o.x_speed_fraction, 1);
    e.vy = speed(o.y_speed, o.y_speed_fraction, 2);
    e.spd = o.speed + (o.speed_fraction >> 8) / 256.0;
    e.step = stepName(o.step);
    e.tc = CellAt(o.target).c;
    e.tr = CellAt(o.target).r & 0x1F;
    e.wait = o.wait;
    e.hp = e.type ? o.hit_points : 0;
    e.f4 = o.flags;
    e.c0 = o.move;
    e.d0 = o.chase;
    e.be = o.mount_state;
    e.bc = o.carried;
    e.ba = o.random_number;
    e.offscreen = in == 0xA000;
    w.enemies.push_back(e);
  }

  const uint16_t panels = g.exit.panels;
  if (panels != 0xFFFF) {
    for (const SpecialCell& panel : g.field.gold_panels) {
      if (panel.is_end()) break;
      const CellAt at(panel.cell);
      bool done = (panels & 1) == 0 ? raw(at.c, at.r) != 0x69 : (panel.state & 1) != 0;
      w.panels.push_back({at.c, at.r, panels & 1, done});
    }
  }
  // (only where blocks grow back)
  constexpr int kMostGrowing = 0x400;
  for (int i = 0; i < kMostGrowing && g.field.grow_places[i].cell; i++) w.regrowCells.push_back(CellAt(g.field.grow_places[i].cell));
  if (!w.regrowCells.empty()) {
    w.regrowIn = g.blocks.frames_to_next;
    if (g.field.growing.picture) w.regrowing = CellAt(g.field.growing.cell);
  }
  if (!light.is_end()) w.lightSwitch = CellAt(light.cell);

  // The item list: {cell, kind}; kind bit 14 is set once its block broke.
  int kindAt[kMapH][64];
  std::fill(&kindAt[0][0], &kindAt[0][0] + kMapH * 64, -1);
  for (int i = 0; i < 64; i++) {
    const uint16_t cell = g.field.hidden[2 * i], kind = g.field.hidden[2 * i + 1];
    if (cell & 0x8000) break;
    const auto [c, r] = CellAt(cell);
    if (r >= kMapH) continue;
    kindAt[r][c] = kind & 0x3FFF;
    if (!(kind & 0x4000) && kClass.t[raw(c, r)] == '%') w.hidden.push_back({c, r, (kind & 0x3FFF) == kItemHeart, kind & 0x3FFF});
  }
  for (int r = 0; r < kMapH; r++)
    for (int c = 0; c < kMapW; c++)
      if (raw(c, r) == 0x44) w.items.push_back({c, r, kindAt[r][c] == kItemHeart, kindAt[r][c]});

  static const char kMd[8] = {'u', 0, 'r', 0, 'd', 0, 'l', 0};
  for (const MagnetRecord& magnet : g.field.magnets) {
    const auto [c, r] = CellAt(magnet.cell);
    const int dir = magnet.facing;
    if (dir < 8 && kMd[dir] && r < kMapH && kClass.t[raw(c, r)] == 'm') w.magnets.push_back({c, r, kMd[dir]});
  }
  return w;
}

namespace {
// Integers plain, else up to 4 decimals, trailing 0s cut.
std::string num(double v) {
  if (v == 0) return "0";
  if (v == std::floor(v) && std::fabs(v) < 1e9) return std::to_string(long(v));
  char b[64];
  std::snprintf(b, sizeof b, "%.4f", v);
  std::string s = b;
  while (!s.empty() && s.back() == '0') s.pop_back();
  if (!s.empty() && s.back() == '.') s.pop_back();
  return s;
}
}  // namespace

std::string encodeWorld(const World& w) {
  std::string o;
  char b[512];
  auto add = [&](const std::string& s) { o += s + "\n"; };
  add("worldview 1");
  std::snprintf(b, sizeof b, "stage %02X", w.stage);
  add(b);
  add("frame " + std::to_string(w.frame));
  add("time " + std::to_string(w.time));
  std::snprintf(b, sizeof b, "origin %d %d", w.ox, w.oy);
  add(b);
  std::snprintf(b, sizeof b, "size %d %d", w.cols, w.rows);
  add(b);
  add("light " + w.light);
  if (w.intro) add("intro 1");
  if (w.hasGate) {
    std::snprintf(b, sizeof b, "gate %d %d %s", w.gateC, w.gateR, w.gateOpen ? "open" : "closed");
    add(b);
  }
  const Player& p = w.p;
  std::snprintf(b, sizeof b,
                "player x=%d y=%d dir=%c hearts=%d flash=%d bombs=%d maxbombs=%d e0=%d fire=%d pierce=%d remote=%d glove=%d "
                "softpass=%d lock=%04X ride=%d f4=%04X f60=%04X",
                p.x, p.y, p.dir, p.hearts, p.flash, p.bombs, p.maxbombs, p.e0, p.fire, int(p.pierce), int(p.remote), p.glove,
                p.softpass, p.lock, int(p.ride), p.f4, p.f60);
  if (p.kick) std::snprintf(b + std::strlen(b), sizeof b - std::strlen(b), " kick=%d", p.kick);  // (only when held: older snapshots have none)
  add(b);
  for (const Bomb& m : w.bombs) {
    std::snprintf(b, sizeof b, "bomb c=%d r=%d fuse=%d range=%d owner=%s remote=%d pierce=%d magnet=%d slot=%d flags=%02X", m.c,
                  m.r, m.fuse, m.range, m.enemyOwned ? "enemy" : "p1", int(m.remote), int(m.pierce), int(m.magnet),
                  m.slot, m.flags);
    add(b);
  }
  for (const Enemy& e : w.enemies) {
    std::snprintf(b, sizeof b,
                  "enemy slot=%d type=%02X x=%d y=%d vx=%s vy=%s step=%c target=%d,%d wait=%d hp=%d f4=%04X c0=%04X "
                  "d0=%04X be=%04X bc=%04X ba=%04X off=%d%s",
                  e.slot, e.type, e.x, e.y, num(e.vx).c_str(), num(e.vy).c_str(), e.step, e.tc, e.tr, e.wait, e.hp,
                  e.f4, e.c0, e.d0, e.be, e.bc, e.ba, int(e.offscreen),
                  e.spd > 0 ? (" spd=" + num(e.spd)).c_str() : "");
    add(b);
  }
  for (const Panel& pn : w.panels) {
    std::snprintf(b, sizeof b, "panel %d %d %s mode=%d", pn.c, pn.r, pn.done ? "done" : "todo", pn.mode);
    add(b);
  }
  for (const Ride& rd : w.rides) {
    std::snprintf(b, sizeof b, "ride %d %d %d %d dock_c=%d dock_r=%d", rd.c, rd.r, rd.tc, rd.tr, rd.dc, rd.dr);
    add(b);
  }
  if (w.lightSwitch) {
    std::snprintf(b, sizeof b, "switch %d %d", w.lightSwitch->first, w.lightSwitch->second);
    add(b);
  }
  if (!w.regrowCells.empty()) {
    std::string t = "regrow in=" + std::to_string(w.regrowIn);
    if (w.regrowing) t += " growing=" + std::to_string(w.regrowing->first) + "," + std::to_string(w.regrowing->second);
    t += " cells=";
    for (size_t i = 0; i < w.regrowCells.size(); i++)
      t += (i ? ";" : "") + std::to_string(w.regrowCells[i].first) + "," + std::to_string(w.regrowCells[i].second);
    add(t);
  }
  for (const Item& it : w.items) {
    std::snprintf(b, sizeof b, "item %d %d %s kind=%d", it.c, it.r, it.heart ? "heart" : "item", it.kind);
    add(b);
  }
  for (const Item& it : w.hidden) {
    std::snprintf(b, sizeof b, "hidden %d %d kind=%d", it.c, it.r, it.kind);
    add(b);
  }
  for (const Magnet& m : w.magnets) {
    std::snprintf(b, sizeof b, "magnet %d %d dir=%c", m.c, m.r, m.dir);
    add(b);
  }
  for (const BossObj& m : w.bosses) {
    std::string s;
    std::snprintf(b, sizeof b, "boss record=%d does=%s x=%d y=%d hp=%d hurt=%d", m.record, nameOf(m.does), m.x, m.y, m.hp,
                  int(m.hurt));
    s = b;
    if (m.hasBox) {
      std::snprintf(b, sizeof b, " box=%d,%d,%d,%d", m.box[0], m.box[1], m.box[2], m.box[3]);
      s += b;
    }
    if (!m.sense.empty()) {
      s += " sense=";
      for (size_t i = 0; i < m.sense.size(); i++) {
        std::snprintf(b, sizeof b, "%s%d,%d", i ? ";" : "", m.sense[i].first, m.sense[i].second);
        s += b;
      }
    }
    add(s);
  }
  auto grid = [&](const char* name, const std::vector<char>& v) {
    add(name);
    for (int r = 0; r < w.rows; r++) add(std::string(v.begin() + r * w.cols, v.begin() + (r + 1) * w.cols));
  };
  auto hexGrid = [&](const char* name, const std::vector<uint8_t>& v) {
    add(name);
    for (int r = 0; r < w.rows; r++) {
      std::string s;
      for (int c = 0; c < w.cols; c++) {
        std::snprintf(b, sizeof b, "%s%02X", c ? " " : "", v[size_t(r * w.cols + c)]);
        s += b;
      }
      add(s);
    }
  };
  grid("map", w.map);
  if (!w.under.empty()) grid("under", w.under);
  if (!w.raw.empty()) hexGrid("raw", w.raw);
  if (!w.rawUnder.empty()) hexGrid("rawunder", w.rawUnder);
  return o;
}

}  // namespace sbm2
