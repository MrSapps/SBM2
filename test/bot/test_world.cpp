// World view parsing (docs/worldview.md).
#include <dirent.h>

#include "capture.hpp"
#include "game/boss_dropper.hpp"
#include "goap.hpp"
#include "state.hpp"
#include "test.hpp"
#include "world.hpp"

using namespace sbm2;

static const char* kTiny = R"(worldview 1
stage 10   # 1-1
frame 500
time 200
origin 8 0
size 5 4
light none
gate 3 1 closed
player x=24 y=40 dir=r hearts=1 flash=0 bombs=1 e0=1 fire=2 pierce=0 remote=0 glove=0 softpass=0 lock=0000 ride=0 f4=0600 f60=0000
bomb c=2 r=2 fuse=40 range=2 owner=p1 remote=0 pierce=0 magnet=0 slot=0 flags=80
enemy slot=5 type=94 x=56 y=23 vx=-0.5 vy=0 step=l target=3,1 wait=0 hp=1 f4=0C20 c0=8000 d0=0000 be=0000 bc=0000 ba=0000 off=0
panel 1 1 todo mode=0
future thing=1
map
#####
#P.g#
#.b%#
#####
under
#####
#..g#
#...#
#####
)";

TEST("world: tiny snapshot parses") {
  World w;
  std::string err;
  CHECK(parseWorld(kTiny, w, &err));
  CHECK_EQ(err, std::string());
  CHECK_EQ(w.stage, 0x10);
  CHECK_EQ(w.cols, 5);
  CHECK_EQ(w.rows, 4);
  CHECK_EQ(w.p.col(), 1);
  CHECK_EQ(w.p.row(), 2);
  CHECK_EQ(w.p.fire, 2);
  CHECK_EQ(w.p.dir, 'r');
  CHECK_EQ(w.at(2, 2), 'b');
  CHECK_EQ(w.at(3, 2), '%');
  CHECK_EQ(w.underAt(3, 2), '.');
  CHECK_EQ(w.at(-1, 0), '#');  // outside = wall
  CHECK_EQ(w.at(9, 9), '#');
  CHECK(w.hasGate && !w.gateOpen);
  CHECK(w.bombAt(2, 2) != nullptr);
  CHECK_EQ(w.bombAt(2, 2)->fuse, 40);
  CHECK_EQ(int(w.enemies.size()), 1);
  CHECK_EQ(w.enemies[0].type, 0x94);
  CHECK_EQ(w.enemies[0].vx, -0.5);
  CHECK_EQ(w.enemies[0].tc, 3);
  CHECK(w.enemies[0].flashing());
  CHECK(!w.enemies[0].dormant());
  CHECK_EQ(int(w.panels.size()), 1);
  CHECK(!w.panels[0].done);
  CHECK(w.raw.empty());
  CHECK_EQ(w.rawAt(1, 1), -1);
}

TEST("world: errors name the line") {
  World w;
  std::string err;
  CHECK(!parseWorld("worldview 1\nmap\n#\n", w, &err));
  CHECK_EQ(err, std::string("line 2: map before size"));
  CHECK(!parseWorld("worldview 2\nsize 1 1\nmap\n#\n", w, &err));
  CHECK(!parseWorld("worldview 1\nsize 3 2\nmap\n###\n", w, &err));
  CHECK_EQ(err, std::string("line 4: map layer ends early"));
}

// Every committed snapshot loads, and its map agrees with its raw layer.
TEST("world: committed snapshots load") {
  DIR* d = opendir(sbm2test::worldsDir.c_str());
  CHECK(d != nullptr);
  if (!d) return;
  int n = 0;
  while (dirent* e = readdir(d)) {
    std::string name = e->d_name;
    if (name.size() < 4 || name.substr(name.size() - 4) != ".txt") continue;
    World w;
    std::string err;
    bool ok = loadWorld(sbm2test::worldsDir + "/" + name, w, &err);
    if (!ok) std::printf("  %s: %s\n", name.c_str(), err.c_str());
    CHECK(ok);
    if (!ok) continue;
    n++;
    CHECK(w.inside(w.p.col(), w.p.row()));
    for (int r = 0; r < w.rows; r++)
      for (int c = 0; c < w.cols; c++)
        if (w.at(c, r) == '?') {
          std::printf("  %s: unclassified tile %02X at (%d,%d)\n", name.c_str(), w.rawAt(c, r), c, r);
          sbm2test::failures++;
        }
  }
  closedir(d);
  CHECK(n > 0);
}

// The list of hidden items ({cell, kind}; kind bit 14: its block broke): a hidden item sits in an unbroken soft block, a visible one is a
// 0x44 tile; both carry their kind.
TEST("capture: items keep their kind; ones still in a block are hidden") {
  TestState t;
  t.walls(1, 2, 6, 2);
  t.tile(3, 2) = 0xC2;  // soft block, bomb up inside
  t.tile(5, 2) = 0x44;  // fire up, out
  t.tile(6, 2) = 0xC2;  // soft block, nothing listed
  auto entry = [&](int i, int c, int r, int kind) {
    t.g.field.hidden[2 * i] = cellNumber(c, r), t.g.field.hidden[2 * i + 1] = uint16_t(kind);
  };
  entry(0, 3, 2, 0);
  entry(1, 5, 2, 2 | 0x4000);
  entry(2, 4, 9, 11 | 0x4000);  // (broke, picked up: no tile there now)
  t.g.field.hidden[6] = 0xFFFF;
  t.p1().kit.bombs = 3;
  t.p1().kit.bombs_left = 2;
  World w = captureWorld(t.g, 0);
  CHECK_EQ(w.p.maxbombs, 3);
  CHECK_EQ(w.p.bombs, 2);
  CHECK_EQ(w.hidden.size(), size_t(1));
  CHECK(w.hidden.size() == 1 && w.hidden[0].c == 3 && w.hidden[0].r == 2 && w.hidden[0].kind == kItemBomb);
  CHECK_EQ(w.items.size(), size_t(1));
  CHECK(w.items.size() == 1 && w.items[0].c == 5 && w.items[0].kind == kItemFire && !w.items[0].heart);
  // ...and the text form keeps them.
  World x;
  CHECK(parseWorld(encodeWorld(w), x));
  CHECK(x.hidden.size() == 1 && x.hidden[0].kind == kItemBomb && x.items.size() == 1 && x.items[0].kind == kItemFire);
  CHECK_EQ(x.p.maxbombs, 3);
}

// 0xC9 is the closed gate's tile, but an idle mount writes it to its own
// cell while P1 rides another (solid): only the gate's cell reads 'g'.
TEST("capture: a 0xC9 off the gate's cell is a wall (an idle mount)") {
  TestState t;
  t.walls(1, 2, 6, 2);
  t.tile(2, 1) = 0xC9;  // the gate
  t.tile(4, 2) = 0xC9;  // a mount
  t.g.exit.gate_cell = cellNumber(2, 1);
  World w = captureWorld(t.g, 0);
  CHECK(w.hasGate && w.gateC == 2 && w.gateR == 1 && !w.gateOpen);
  CHECK_EQ(w.at(2, 1), 'g');
  CHECK_EQ(w.at(4, 2), '#');
}

// The game refuses a bomb on a tile with bit 6 or low bits 0x01/0x11: the
// done panel 0x70 is floor P1 can't bomb from (2-5: (3,5), behind a push
// block, made the agent retry the push for 8000 frames).
TEST("capture: a done panel is floor that takes no bomb") {
  TestState t;
  t.walls(1, 2, 6, 2);
  t.tile(2, 2) = 0x70;
  t.tile(3, 2) = 0x11;
  World w = captureWorld(t.g, 0);
  CHECK_EQ(w.at(1, 2), '.');
  CHECK_EQ(w.at(2, 2), 'n');
  CHECK_EQ(w.at(3, 2), 'n');
  CHECK(walkableClass('n') && !canPlaceOn('n') && canPlaceOn('.'));
}

// 2-8: a falling bomb and its marker (same x) are a range-10 bomb due when the faller lands; a marker with no faller
// yet is due in 60.
TEST("capture: 2-8 boss drops are bombs due when they land") {
  TestState t;
  t.walls(1, 1, 14, 12);
  t.g.stage.number = 0x27;
  auto part = [&](int record, BossRecord::State does, int x, int y) {
    BossRecord& b = t.g.boss.records[record];
    b.state = does, b.x = uint16_t(x), b.y = uint16_t(y);
  };
  part(2, Boss::state<&DroppedBomb::fall>, 128, -3);  // falling over (8,7)
  part(3, Boss::state<&DropMarker::blink>, 128, 120);
  part(4, Boss::state<&DropMarker::blink>, 80, 168);  // (5,10): nothing falling yet
  World w = captureWorld(t.g, 0);
  CHECK_EQ(w.bombs.size(), size_t(2));
  for (const Bomb& b : w.bombs) {
    CHECK(b.range == 10 && b.enemyOwned && b.slot == -1);
    if (b.c == 8) CHECK(b.r == 7 && b.fuse == (120 + 3) / 2 - 3);
    else CHECK(b.c == 5 && b.r == 10 && b.fuse == 60);
  }
  t.g.stage.number = 0x26;  // other stages: not read
  CHECK(captureWorld(t.g, 0).bombs.empty());
}

// The TileMap is a 32x32 ring (the game masks the index): 2-3's off-screen
// enemies in the top rooms read y = 600 on a 29-row map; they are at row
// 37 & 31 = 5.
TEST("capture: enemy positions wrap like the 32x32 map") {
  TestState t;
  t.walls(1, 1, 14, 12);
  ObjectRecord& o = t.enemy(1, 0x92);
  o.state = 0xA000;  // live, off screen
  o.hit_points = 1;
  o.x = 136, o.y = 600;
  World w = captureWorld(t.g, 0);
  CHECK_EQ(w.enemies.size(), size_t(1));
  CHECK(w.enemies.size() == 1 && w.enemies[0].col() == 8 && w.enemies[0].row() == 5);
}
