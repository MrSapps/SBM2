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
    const uint16_t cell0 = u16(Cell);
    const uint16_t player_cell = first_player().u16(Cell);
    const bool back = player_cell < cell0;
    const uint16_t one = axis == Axis::Row ? kRowStep : kColumnStep;
    Sight sight{axis == Axis::Row ? (back ? Heading::Left : Heading::Right)
                                  : (back ? Heading::Up : Heading::Down),
                back ? uint16_t(-one) : one, axis};
    uint16_t cell = cell0;
    for (uint16_t left = range;;) {
        cell = uint16_t(cell + sight.step);
        if (cell == player_cell) {
            if (note == Note::Target) u16(off_target) = uint16_t(cell0 + sight.step);
            return sight;
        }
        if (!through_walls) {
            uint16_t tile_here = wram::tile(cell);
            if ((tile_here & tile::Solid) || tile_here == tile::BombTicking) return std::nullopt;
        }
        if (--left == 0) return std::nullopt;
    }
}

std::optional<Sight> Enemy::look_for_player(uint16_t range, bool through_walls, Note note) const {
    Object player = first_player();
    if ((player.u16(Y) & kBand) == (u16(Y) & kBand)) return look_along(Axis::Row, note, range, through_walls);
    if ((player.u16(X) & kBand) != (u16(X) & kBand)) return std::nullopt;
    return look_along(Axis::Column, note, range, through_walls);
}

std::optional<Sight> Enemy::look_around(uint16_t range) const {
    wram::u16(kSightRangeWord) = range;
    wram::u16(kSightFlagsWord) = 0;
    return look_for_player(range, false);
}

bool Enemy::look_through_walls() const {
    wram::u16(kSightRangeWord) = kXRayRange;
    wram::u16(kSightFlagsWord) = kSightThroughWalls;
    return look_for_player(kXRayRange, true).has_value();
}

void Enemy::aim_at_player() const {
    Object player = first_player();
    constexpr uint16_t kAimMask = 0x000F;
    uint16_t aim = u16(field::Chase) & ~kAimMask;
    uint16_t mine = u16(X) & kBand, theirs = player.u16(X) & kBand;
    if (theirs != mine) aim |= theirs >= mine ? uint16_t(Heading::Right) : uint16_t(Heading::Left);
    mine = u16(Y) & kBand;
    theirs = player.u16(Y) & kBand;
    if (theirs != mine) aim |= theirs >= mine ? uint16_t(Heading::Down) : uint16_t(Heading::Up);
    u16(field::Chase) = aim;
}

}  // namespace enemy
