// A game state to fill in by hand.
#pragma once
#include <memory>

#include "game/state.hpp"

struct TestState {
  std::unique_ptr<GameState> held = std::make_unique<GameState>();
  GameState& g = *held;

  uint16_t& tile(int c, int r) { return g.field.maps.tiles[r * 64 + c]; }
  // Hard wall everywhere but for floor in a rectangle of cells, its ends included.
  void walls(int c0, int r0, int c1, int r1) {
    for (int r = 0; r < 32; r++)
      for (int c = 0; c < 32; c++) tile(c, r) = r >= r0 && r <= r1 && c >= c0 && c <= c1 ? 0x00 : 0xC3;
  }
  ObjectRecord& p1() { return g.objects.records[0]; }
  void p1At(int x, int y) { p1().x = uint16_t(x), p1().y = uint16_t(y); }
  ObjectRecord& enemy(int slot, int kind) {
    ObjectRecord& o = g.objects.records[4 + slot];
    o.state = 0x9000, o.kind = uint16_t(kind);
    return o;
  }
};

inline uint16_t cellNumber(int c, int r) { return uint16_t(r << 7 | c << 1); }
