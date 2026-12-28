// The animated background tiles: see tile_animation.hpp.
#include "tile_animation.hpp"

#include <algorithm>

#include "tile_memory.hpp"
#include "cells.hpp"
#include "stage_tables.hpp"

namespace stage {
namespace {

// The flags: due to be sent, held; and when its pictures are through, the fuses burn out.
constexpr uint8_t kDue = 0x80, kHeld = 0x02, kFuses = 0x01, kLoopFrom = 0xF0, kPictureMask = 0x7F;

constexpr uint16_t kBossLevel = 7;

// A picture of 16 x 16 pixels: two tiles, and the two a row of 16 tiles further on.
constexpr int kPartWords = 32, kNextRow = 0x100;

constexpr uint16_t kBurntOut = 0x0E, kBattleMode = 0x8000;

// The record is held, and no longer due; outside battles the fuses are burnt out.
void burn_out(AnimatedTile &tile) {
    tile.flags = uint8_t((tile.flags | kHeld) & ~kDue);
    if (g_state->mode.flags & kBattleMode) return;
    for (const auto &[cell, picture] : g_state->field.fuses) {
        cells::tile(cell) = kBurntOut;
        cells::under(cell) = kBurntOut;
    }
}

}  // namespace

void TileAnimation::clear() {
    for (AnimatedTile &tile : g_state->graphics.animated) tile = {};
}

void TileAnimation::load_for_stage() {
    const uint16_t stage = g_state->stage.number;
    const bool boss = (stage & 0x0F) == kBossLevel;
    load(boss ? stage_tables::all().boss_moving_tiles : stage_tables::world_of(stage).moving_tiles);
}

void TileAnimation::load_for_battle() {
    load(stage_tables::arena(g_state->stage.number & 0x0F).moving_tiles);
}

AnimatedTile TileAnimation::start(const stage_tables::MovingTile &tile) {
    constexpr uint8_t kLastPicture = 0xFF;
    AnimatedTile out{tile.flags, tile.place, tile.period};
    *std::copy(tile.pictures.begin(), tile.pictures.end(), out.pictures) = kLastPicture;
    return out;
}

void TileAnimation::load(const std::vector<stage_tables::MovingTile> &tiles) {
    clear();
    g_state->graphics.animated_next.ready = false;
    std::transform(tiles.begin(), tiles.end(), g_state->graphics.animated, start);
}

void TileAnimation::tick() {
    for (AnimatedTile *tile = g_state->graphics.animated; tile->flags != AnimatedTile::kEnd; tile++) {
        if (tile->flags & kHeld) continue;
        if (tile->wait > 1) {
            tile->wait--;
            continue;
        }
        tile->wait = tile->period;
        tile->flags |= kDue;
        if (tile->pictures[++tile->now] < kLoopFrom) continue;
        if (tile->flags & kFuses) burn_out(*tile);
        tile->now = 0;
    }
}

bool TileAnimation::prepare_next() {
    AnimatedTile *tile = g_state->graphics.animated;
    for (; !(tile->flags & kDue); tile++) {}
    if (tile->flags == AnimatedTile::kEnd) return false;
    constexpr uint16_t kTileWords = GraphicsState::kTileWords;
    const int picture = tile->pictures[tile->now] & kPictureMask;
    g_state->graphics.animated_next = {true, uint16_t(tile->place * kTileWords), uint16_t(picture * kTileWords)};
    tile->flags &= uint8_t(~kDue);
    return true;
}

void TileAnimation::update() {
    if (!prepare_next()) tick();
}

void TileAnimation::send() {
    auto &next = g_state->graphics.animated_next;
    if (!next.ready) return;
    next.ready = false;
    const uint16_t *const picture = g_state->graphics.animated_pictures + next.from;
    core::TileMemory::copy(next.place, picture, kPartWords);
    core::TileMemory::copy(next.place + kNextRow, picture + kNextRow, kPartWords);
}

}  // namespace stage
