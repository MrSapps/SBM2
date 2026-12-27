// Looking for the player: along a row or a column of cells (C1:9325-942A), the test that the two are in
// line (C1:8AF9), and the aim a chaser takes from the two positions (C1:906D).
#include "enemies.hpp"
#include "enemy_fields.hpp"
#include "tiles.hpp"

namespace enemy {
namespace {

constexpr uint16_t kXRayRange = 8;      // cells the chasers that look through walls see

}  // namespace

std::optional<Sight> Enemy::look_along(Axis axis, Note note, uint16_t range, bool through_walls) const {
    const uint16_t cell0 = r_->cell;
    const uint16_t player_cell = first_player()->cell;
    const bool back = player_cell < cell0;
    const uint16_t one = axis == Axis::Row ? kRowStep : kColumnStep;
    Sight sight{axis == Axis::Row ? (back ? Heading::Left : Heading::Right)
                                  : (back ? Heading::Up : Heading::Down),
                back ? uint16_t(-one) : one, axis};
    uint16_t cell = cell0;
    for (uint16_t left = range;;) {
        cell = uint16_t(cell + sight.step);
        if (cell == player_cell) {
            if (note == Note::Target) r_->target = uint16_t(cell0 + sight.step);
            return sight;
        }
        if (!through_walls) {
            uint16_t tile_here = cells::tile(cell);
            if ((tile_here & tile::Solid) || tile_here == tile::BombTicking) return std::nullopt;
        }
        if (--left == 0) return std::nullopt;
    }
}

std::optional<Sight> Enemy::look_for_player(uint16_t range, bool through_walls, Note note) const {
    Object player = first_player();
    if ((player->y & kBand) == (r_->y & kBand)) return look_along(Axis::Row, note, range, through_walls);
    if ((player->x & kBand) != (r_->x & kBand)) return std::nullopt;
    return look_along(Axis::Column, note, range, through_walls);
}

std::optional<Sight> Enemy::look_around(uint16_t range) const {
    g_state->enemies.sight_range = range;
    g_state->enemies.sight_flags = 0;
    return look_for_player(range, false);
}

bool Enemy::look_through_walls() const {
    g_state->enemies.sight_range = kXRayRange;
    g_state->enemies.sight_flags = kSightThroughWalls;
    return look_for_player(kXRayRange, true).has_value();
}

void Enemy::aim_at_player() const {
    Object player = first_player();
    constexpr uint16_t kAimMask = 0x000F;
    uint16_t aim = r_->chase & ~kAimMask;
    uint16_t mine = r_->x & kBand, theirs = player->x & kBand;
    if (theirs != mine) aim |= theirs >= mine ? uint16_t(Heading::Right) : uint16_t(Heading::Left);
    mine = r_->y & kBand;
    theirs = player->y & kBand;
    if (theirs != mine) aim |= theirs >= mine ? uint16_t(Heading::Down) : uint16_t(Heading::Up);
    r_->chase = aim;
}

}  // namespace enemy
