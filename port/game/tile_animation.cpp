// The animated background tiles: see tile_animation.hpp.
#include "tile_animation.hpp"

#include "tile_memory.hpp"
#include "wram.hpp"
#include "data.hpp"

namespace stage {
namespace {

// The flags: due to be sent, held; and when its pictures are through, the fuses burn out.
constexpr uint8_t kDue = 0x80, kHeld = 0x02, kFuses = 0x01, kLoopFrom = 0xF0, kPictureMask = 0x7F;

// (ROM) The lists: a record's flags, slot and period, then its pictures up to kNextRecord or kEnd.
constexpr data::Ref kWorldLists = data::Name::TileAnimationWorldLists, kArenaLists = data::Name::TileAnimationArenaLists, kBossList = data::Name::TileAnimationBossList;
constexpr uint32_t kListPointerBytes = 4;
constexpr uint16_t kBossLevel = 7;
constexpr uint8_t kNextRecord = 0xFE, kEnd = 0xFF;

// A picture of 16 x 16 pixels: two tiles, and the two a row of 16 tiles further on.
constexpr int kPartWords = 32, kNextRow = 0x100;

constexpr uint16_t kBurntOut = 0x0E, kBattleMode = 0x8000;

// C1:33CD  The record is held, and no longer due; outside battles the fuses are burnt out.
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
    load(boss ? kBossList : wram::rom24(kWorldLists + ((stage & 0xF0) >> 4) * kListPointerBytes));
}

void TileAnimation::load_for_battle() {
    load(wram::rom24(kArenaLists + (g_state->stage.number & 0x0F) * kListPointerBytes));
}

void TileAnimation::load(uint32_t source) {
    clear();
    g_state->graphics.animated_next.ready = false;
    for (AnimatedTile *tile = g_state->graphics.animated; wram::rom8(source) != kEnd; tile++) {
        *tile = {wram::rom8(source), wram::rom8(source + 1), wram::rom8(source + 2)};
        source += 3;
        uint8_t *picture = tile->pictures;
        do *picture = wram::rom8(source++);
        while (*picture != kNextRecord && *picture++ != kEnd);
        if (picture != tile->pictures && picture[-1] == kEnd) return;
    }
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
