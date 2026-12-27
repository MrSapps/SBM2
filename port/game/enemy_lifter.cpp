// The lifter mini-boss ($A4 / $A6): it picks up a bomb it stands on and throws it at the player.
#include "enemy_mini_boss.hpp"
#include "bombs.hpp"
#include "enemy_fields.hpp"
#include "stage.hpp"
#include "tiles.hpp"
#include "shared_constants.hpp"
#include "wram.hpp"
#include "data.hpp"

namespace enemy {
namespace {

constexpr uint16_t kCarries = 1;                // +$50: a bomb in its hands
constexpr uint16_t kThrowKeep = 0xFFF0;         // the move flags a throw keeps (bit 0 set)
constexpr HeadingAnims kLiftAnims{0x12, 0x16, 0x14, 0x10};
constexpr HeadingAnims kThrowAnims{0x1A, 0x1E, 0x1C, 0x18};
constexpr uint16_t kBorderItem = 0xC6;          // CellItems: the stage's border stops a look
constexpr uint16_t kBlindThrow = 3;             // cells it throws when it does not see the player
constexpr Heading kThrowLooks[] = {Heading::Right, Heading::Left, Heading::Up, Heading::Down};
constexpr uint16_t kNotLiftable = 0x5100;       // bomb state: exploding, frozen, ...
constexpr uint16_t kLiftable = 0x0800;          // bomb state: it may be lifted
constexpr uint8_t kLiftFuse = 2;                // a bomb with fewer fuse ticks is left alone

// What a mini-boss throws is dropped with the graphics rows of the distance (3-5 cells; any other: 3).
uint32_t thrown_tile_table(uint16_t distance) {
    uint16_t entry = distance >= 3 && distance < 6 ? distance : 3;
    return wram::rom24(data::at(data::Name::ThrowPaths) + entry * 4u);
}
uint16_t throw_step(Heading h) {
    switch (h) {
    case Heading::Right: return 2;
    case Heading::Left: return 0xFFFE;
    case Heading::Down: return 0x80;
    case Heading::Up: return 0xFF80;
    }
    return 0xFF80;
}

}  // namespace

void MiniBoss::lift_contact() const {
    uint16_t action = r_->action;
    if (action) {
        if (action == kCarries) throw_tick();
        return;
    }
    if (has(Move::Hurt)) return;
    const uint16_t cell = r_->cell;
    if (cells::tile(cell) != tile::BombTicking) return;
    for (int i = 0; const auto bomb = bombs::listed(i); i++) {
        const bombs::Bomb b = *bomb;
        g_state->bombs.looked_at = b.ptr();
        if (b.fuse() < kLiftFuse || (b.state() & kNotLiftable) || !(b.state() & kLiftable) || b.cell() != cell)
            continue;
        pick_up(b.ptr());
        return;
    }
}

void MiniBoss::throw_tick() const {
    if (has(Move::Throwing)) return finish_throw();
    if (r_->timer != kAnimationOver) return;               // the lift's animation runs
    set_move_flags(Move(uint16_t(r_->move & kThrowKeep)) | Move::Throwing);
    aim_throw();
}

void MiniBoss::finish_throw() const {
    if (r_->timer != kAnimationOver) return;
    r_->animation_number = r_->kept_animation;
    r_->timer = 0;
    r_->animation_flags &= uint16_t(~kRestartAnim);
    r_->action = 0;
    r_->move = 0;
}

void MiniBoss::aim_throw() const {
    const uint16_t player_cell = first_player()->cell;
    for (Heading h : kThrowLooks) {
        uint16_t step = throw_step(h), at = r_->cell, distance = 0;
        bool seen = true;
        while (at != player_cell) {
            distance++;
            at = uint16_t(at + step);
            if (cells::under(at) == kBorderItem) {
                seen = false;
                break;
            }
        }
        if (!seen) continue;
        r_->timer = 0;
        r_->animation_flags &= uint16_t(~kRestartAnim);
        r_->animation_number = kThrowAnims.of(h);
        throw_carried(uint16_t(h), distance);
        return;
    }
    r_->animation_number = heads(Heading::Right) ? kThrowAnims.right
                    : heads(Heading::Left)  ? kThrowAnims.left
                    : heads(Heading::Down)  ? kThrowAnims.down
                                            : kThrowAnims.up;
    r_->timer = 0;
    r_->animation_flags &= uint16_t(~kRestartAnim);
    throw_carried(r_->heading, kBlindThrow);
}

void MiniBoss::throw_carried(uint16_t heading, uint16_t distance) const {
    release_carried(heading, thrown_tile_table(distance));
}

void MiniBoss::pick_up(uint16_t bomb) const {
    stop_on_cell_centre();
    r_->action = kCarries;
    r_->lifted_animation = r_->animation_number;
    r_->kept_animation = r_->animation_number;
    r_->animation_number = heads(Heading::Up)    ? kLiftAnims.up
                    : heads(Heading::Right) ? kLiftAnims.right
                    : heads(Heading::Down)  ? kLiftAnims.down
                                            : kLiftAnims.left;
    r_->timer = 0;
    r_->animation_flags &= uint16_t(~kRestartAnim);
    stop_speeds(*this);
    bombs::Bomb b(bomb);
    b.state() = uint16_t(b.state() | bombs::state::Frozen);
    stage::Map::restore(b.cell(), b.gfx());
    r_->carried = bomb;
    b.clear_blast_map();
}

}  // namespace enemy
