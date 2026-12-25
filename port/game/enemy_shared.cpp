// What several families of enemies do alike: make a new object, pose on the cell's centre, restart the
// animation, move with the tile update, and look for the player in line.
#include "enemies.hpp"
#include "enemy_fields.hpp"
#include "stage.hpp"
#include "tiles.hpp"

namespace enemy {

std::optional<Object> Enemy::launch(uint16_t kind) const {
    auto o = Object::allocate();
    if (!o) return std::nullopt;
    o->clear();
    o->u16(State) = kNewObject;
    o->u16(Flags) = kLaunchedFlags;
    o->u16(X) = u16(X);
    o->u16(Y) = u16(Y);
    o->u16(field::NormalPalette) = u16(field::NormalPalette);
    o->u16(field::Palette) = u16(field::NormalPalette);
    o->u16(Kind) = kind;
    o->u16(kLaunchedAt) = kLaunched;
    o->u16(AnimNumber) = kLaunchedAnim;
    return o;
}

void Enemy::pose_on_centre(uint16_t anim) const {
    stop_on_cell_centre();
    u16(off_action) = 0;
    u16(AnimNumber) = anim;
    u16(Timer) = 0;
    u16(AnimFlags) = 0;
}

void Enemy::restart_animation() const {
    u16(Timer) = 0;
    u16(AnimFlags) &= uint16_t(~uint16_t(AnimFlag::Restart));
}

void Enemy::move_and_tile() const {
    move();
    drift();
    update_tile();
}

bool Enemy::player_ahead(Heading heading, int cells) const {
    uint16_t cell = u16(Cell);
    for (int i = 0; i < cells; i++) {
        cell = uint16_t(cell + step_towards(heading));
        if (heading == Heading::Up && cell >= kMapEnd) return false;
        uint16_t tile = wram::tile(cell);
        if ((tile & tile::Solid) || tile == tile::BombTicking) return false;
        if (cell == Object(kPlayerOne).u16(Cell)) return true;
    }
    return false;
}

}  // namespace enemy
