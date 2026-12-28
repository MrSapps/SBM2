// What several families of enemies do alike: make a new object, pose on the cell's centre, restart the
// animation, move with the tile update, and look for the player in line.
#include "enemies.hpp"
#include "enemy_fields.hpp"
#include "enemy_tables.hpp"
#include "stage.hpp"
#include "tiles.hpp"
#include "cells.hpp"

namespace enemy {

void set_traits(const Object &o, const Traits &traits) {
    o->tile_set = traits.tile_set;
    o->burst_sound = traits.burst_sound;
    o->palette_id = traits.palette;
    o->hit_points = traits.hit_points;
    o->score_class = traits.score_class;
    o->speed = traits.speed.whole;
    o->speed_fraction = traits.speed.fraction;
}

std::optional<Object> Enemy::launch(uint16_t kind) const {
    auto o = Object::allocate();
    if (!o) return std::nullopt;
    o->clear();
    (*o)->state = kNewObject;
    (*o)->flags = kLaunchedFlags;
    (*o)->x = r_->x;
    (*o)->y = r_->y;
    (*o)->own_palette = r_->own_palette;
    (*o)->palette = r_->own_palette;
    (*o)->kind = kind;
    (*o)->started = kLaunched;
    (*o)->animation_number = kLaunchedAnim;
    return o;
}

void Enemy::pose_on_centre(uint16_t anim) const {
    stop_on_cell_centre();
    r_->action = 0;
    r_->animation_number = anim;
    r_->timer = 0;
    r_->animation_flags = 0;
}

void Enemy::restart_animation() const {
    r_->timer = 0;
    r_->animation_flags &= uint16_t(~uint16_t(AnimFlag::Restart));
}

void Enemy::move_and_tile() const {
    move();
    drift();
    update_tile();
}

bool Enemy::player_ahead(Heading heading, int cells) const {
    uint16_t cell = r_->cell;
    for (int i = 0; i < cells; i++) {
        cell = uint16_t(cell + step_towards(heading));
        if (heading == Heading::Up && cell >= kMapEnd) return false;
        uint16_t tile = cells::tile(cell);
        if ((tile & tile::Solid) || tile == tile::BombTicking) return false;
        if (cell == Object(kPlayerOne)->cell) return true;
    }
    return false;
}

}  // namespace enemy
