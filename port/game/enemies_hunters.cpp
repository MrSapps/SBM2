// The enemies that go after something: 0x96 (the extra life, which only wanders), 0x95 (heads for
// bombs and eats them) and 0x91 (chases the player and sets the cell next to it on fire).
#include <array>
#include <utility>

#include "bombs.hpp"
#include "enemies_hunters.hpp"
#include "enemy_fields.hpp"
#include "tables.hpp"
#include "sound.hpp"
#include "stage.hpp"
#include "tiles.hpp"
#include "cells.hpp"

namespace enemy {
namespace {

constexpr uint16_t kBusyAnim = 0x000F;          // AnimFlags: hurt, dying, bursting or gone

// 0x95: per direction the distance to the nearest bomb and the bomb.
constexpr uint8_t kNoBomb = 0xFF;
constexpr int kSmell = 5;                       // cells it notices a bomb at
constexpr uint8_t kTooLateToEat = 4;            // ticks of fuse left
constexpr uint16_t kCannotEat = bombs::state::Exploding | bombs::state::Frozen;

// 0x91: the attack.
constexpr uint16_t kAttacking = 0x0001, kStruck = 0x0002;
constexpr int kAttackReach = 4;
constexpr HeadingAnims kAttackAnims{0x14, 0x18, 0x16, 0x12};
constexpr Heading kLookOrder[] = {Heading::Right, Heading::Left, Heading::Down, Heading::Up};

std::optional<bombs::Bomb> bomb_on(uint16_t cell) {
    for (int i = 0; auto bomb = bombs::listed(i); i++)
        if (bomb->cell() == cell) return bomb;
    return std::nullopt;
}

}  // namespace

// ---------------------------------------------------------------------------------------------
// 0x96: the extra life

bool Hunter::give_life() const {
    if (r_->cell != Object(kPlayerOne)->cell || (r_->animation_flags & kBusyAnim)) return false;
    r_->state = 0;
    g_state->mode.lives += 1;
    sound::play(sound::Effect::ExtraLife);
    return true;
}

void Hunter::update_extra_life() const {
    if (!give_life()) update_generic();
}

// ---------------------------------------------------------------------------------------------
// 0x95: the bomb eater

void Hunter::eat_bomb() const {
    auto bomb = bomb_on(r_->cell);
    if (!bomb || (bomb->state() & kCannotEat) || bomb->fuse() < kTooLateToEat) return;
    stage::Map::restore(bomb->cell(), bomb->gfx());
    bomb->clear_blast_map();
    player::Player(kPlayerOne).bomb_went_off();
    bomb->state() = 0;
}

void Hunter::smell(Heading heading, uint8_t &distance_to, uint16_t &bomb_there) const {
    bomb_there = 0;
    distance_to = kNoBomb;
    uint16_t cell = r_->cell;
    for (int distance = 1; distance <= kSmell; distance++) {
        cell = uint16_t(cell + step_towards(heading));
        if (heading == Heading::Up && cell >= kMapEnd) return;
        if (cells::tile(cell) & tile::Solid) return;
        if (auto bomb = bomb_on(cell)) {
            distance_to = uint8_t(distance);
            bomb_there = bomb->ptr();
            return;
        }
    }
}

std::optional<Heading> Hunter::nearest_smell() const {
    struct Scent { uint8_t distance; Heading heading; };
    std::array<Scent, 4> scents{{{r_->bomb_distance_right, Heading::Right},
                                 {r_->bomb_distance_left, Heading::Left},
                                 {r_->bomb_distance_up, Heading::Up},
                                 {r_->bomb_distance_down, Heading::Down}}};
    // (This word is what release_own_entry() looks at next: the original's last scratch value.)
    g_state->objects.last_cell_tested = uint16_t(scents[3].distance | uint16_t(scents[3].heading) << 8);
    // Farthest first, by exchanges: which of two equally near bombs ends up last depends on it.
    for (size_t i = 0; i < scents.size(); i++)
        for (size_t j = i + 1; j < scents.size(); j++)
            if (scents[j].distance > scents[i].distance) std::swap(scents[i], scents[j]);
    if (scents.back().distance == kNoBomb) return std::nullopt;
    return scents.back().heading;
}

void Hunter::turn_to_bomb(Heading heading) const {
    uint16_t next = uint16_t(r_->cell + step_towards(heading));
    g_state->objects.last_cell_tested = next;
    if (cell_taken(next)) return;
    r_->step = step_towards(heading);
    r_->target = next;
    r_->heading = uint16_t(heading);
    r_->animation_flags = 0;
    r_->animation_number = kChaseAnims.of(heading);
    set_velocity();
}

void Hunter::seek_bomb() const {
    if (has(Move::Hurt)) return;
    if (cells::tile(r_->cell) == tile::BombTicking) {
        eat_bomb();
        return;
    }
    if (!near_cell_centre(tables::enemy_centre_tolerance(r_->speed))) return;
    smell(Heading::Right, r_->bomb_distance_right, r_->bomb_right);
    smell(Heading::Left, r_->bomb_distance_left, r_->bomb_left);
    smell(Heading::Up, r_->bomb_distance_up, r_->bomb_up);
    smell(Heading::Down, r_->bomb_distance_down, r_->bomb_down);
    auto heading = nearest_smell();
    if (heading && *heading != this->heading()) turn_to_bomb(*heading);
}

void Hunter::step_over_bombs() const {
    keep_to_lane();
    if (!(cells::tile(target_cell()) & tile::Solid)) {
        if (r_->cell != target_cell()) return;
        if (!near_cell_centre(tables::enemy_centre_tolerance(r_->speed))) return;
        uint16_t next = uint16_t(r_->cell + r_->step);
        g_state->objects.last_cell_tested = next;
        if (!(cells::tile(next) & tile::Solid) && !cell_taken(next)) {
            r_->target = next;
            return;
        }
    }
    stop_for_a_while(Move(0x7F00), kStandStill);
}

void Hunter::update_bomb_eater() const {
    flame_and_tick();
    seek_bomb();
    if (frozen_by_hurt()) return;
    if (moving()) step_over_bombs();
    else wander();
}

// ---------------------------------------------------------------------------------------------
// 0x91: the igniter

void Hunter::start_igniting(Heading heading) const {
    r_->animation_number = kAttackAnims.of(heading);
    stop_on_cell_centre();
    r_->action = 0;
    r_->timer = 0;
    r_->animation_flags = 0;
    r_->bitten_tile = 0;
    r_->bitten_cell = 0;
    r_->kept_hit_points = r_->hit_points;
    r_->hit_points = kImmune;
    r_->attack |= kAttacking;
}

bool Hunter::look_to_ignite() const {
    if (Object(kPlayerOne)->state & player::state::Dying) return false;
    if (!near_cell_centre(tables::enemy_centre_tolerance(r_->speed))) return false;
    for (Heading heading : kLookOrder)
        if (player_ahead(heading, kAttackReach)) {
            start_igniting(heading);
            return true;
        }
    return false;
}

void Hunter::ignite_neighbour() const {
    if (r_->attack & kStruck) return;
    for (Heading heading : kLookOrder) {
        uint16_t cell = uint16_t(r_->cell + step_towards(heading));
        if (cell != Object(kPlayerOne)->cell) continue;
        r_->bitten_cell = cell;
        r_->bitten_tile = cells::tile(cell);
        cells::tile(cell) = tile::Flame;
        r_->attack |= kStruck;
        return;
    }
}

void Hunter::end_igniting() const {
    r_->attack = 0;
    r_->chase = 0;
    r_->move = 0;
    r_->animation_flags = 0;
    r_->facing_shown = 0;
    r_->target = r_->cell;
    r_->hit_points = r_->kept_hit_points;
    uint16_t cell = r_->bitten_cell;
    if (!cell) return;
    // The struck cell gets its floor back, unless it held a flame or a bomb that is gone by now.
    uint16_t held = r_->bitten_tile;
    if (held == tile::Flame || (held == tile::BombTicking && !bomb_on(cell))) return;
    cells::tile(cell) = cells::under(cell);
}

bool Hunter::ignite_tick() const {
    if (has(Move::Hurt)) return false;
    if (!(r_->attack & kAttacking)) return look_to_ignite();
    if (r_->timer == kAnimationOver) {
        end_igniting();
        return false;
    }
    ignite_neighbour();
    return true;
}

void Hunter::update_igniter() const {
    flame_and_tick();
    if (ignite_tick()) return;
    if (frozen_by_hurt()) return;
    if (r_->chase & kChases) {
        face_heading(kChaseAnims);
        chase_update();
        return;
    }
    if (look_through_walls()) r_->chase |= kChases;
    walk();
}

}  // namespace enemy
