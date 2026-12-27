// What several bosses share: see boss_shared.hpp.
#include "boss_shared.hpp"

#include "bombs.hpp"
#include "tiles.hpp"
#include "cells.hpp"
#include "data.hpp"

namespace boss_shared {
void add_score(uint16_t hundreds) { g_state->player.score_hundreds += hundreds; }

void expand_scene_map(uint32_t map, uint32_t words) {
    for (uint16_t row = 0; row < kSceneRows; ++row)
        for (uint16_t column = 0; column < kSceneColumns; ++column) {
            uint8_t index = data::byte(map);
            map = (map & 0xFF0000) | uint16_t(map + 1);   // (the high byte of the pointer stays)
            g_state->graphics.boss_map[row * kSceneRowStride + column] = data::word(words + 2 * index);
        }
}

bombs::Bomb put_down_bomb(uint16_t cell, uint16_t gfx) {
    std::optional<bombs::Bomb> slot = bombs::Bomb::allocate();
    bombs::Bomb bomb = slot ? *slot : bombs::Bomb::slot(bombs::kSlots);
    if (slot) {
        bomb.state() = uint16_t((bomb.state() & 0xFF00) | bombs::state::Live | kLandedBombKind);
        bomb.gfx() = gfx;
        bomb.fuse() = 1;
        bomb.owner() = 0;
        bomb.attributes() = 4;
        bomb.serial() = uint8_t(++g_state->boss.bombs_dropped);
        bomb.timer() = 1;
        bomb.frame() = 0;
        bomb.cell() = cell;
        cells::tile(cell) = tile::BombTicking;
        bomb.range() = kLandedBombRange;
    }
    return bomb;
}
void set_off_put_down_bomb(bombs::Bomb bomb) {
    bombs::light_cell(bomb);
    for (bombs::Side s : {bombs::Side::Up, bombs::Side::Down, bombs::Side::Left, bombs::Side::Right}) bomb.extend(s);
}

}  // namespace boss_shared
