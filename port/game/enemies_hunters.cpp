// The enemies that go after something: $96 (the extra life, which only wanders), $95 (heads for
// bombs and eats them) and $91 (chases the player and sets the cell next to it on fire).
#include <array>
#include <utility>

#include "bombs.hpp"
#include "enemies.hpp"
#include "enemy_fields.hpp"
#include "rom.hpp"
#include "sound.hpp"
#include "stage.hpp"
#include "tiles.hpp"

namespace enemy {
namespace {

constexpr uint16_t kBusyAnim = 0x000F;          // AnimFlags: hurt, dying, bursting or gone

// $95: per direction the distance to the nearest bomb and the bomb.
constexpr uint8_t kNoBomb = 0xFF;
constexpr int kSmell = 5;                       // cells it notices a bomb at
constexpr uint8_t kTooLateToEat = 4;            // ticks of fuse left
constexpr uint16_t kCannotEat = bombs::state::Exploding | bombs::state::Frozen;
struct Nose { Heading heading; uint16_t distance_field, bomb_field; };
constexpr Nose kNoses[] = {
    {Heading::Right, 0xBC, 0xCC},
    {Heading::Left, 0xBD, 0xCE},
    {Heading::Up, 0xBE, 0xDC},
    {Heading::Down, 0xBF, 0xDE},
};

// $91: the attack.
constexpr uint16_t kAttack = 0xBE;              // the bits below
constexpr uint16_t kAttacking = 0x0001, kStruck = 0x0002;
constexpr uint16_t kStruckTile = 0xEC;          // what the struck cell held
constexpr uint16_t kStruckCell = 0xEE;          // 0: none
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
// $96: the extra life

bool Enemy::give_life() const {
    if (u16(Cell) != Object(kPlayerOne).u16(Cell) || (u16(AnimFlags) & kBusyAnim)) return false;
    u16(State) = 0;
    wram::u16(wram::addr::Lives) += 1;
    sound::play(sound::Effect::ExtraLife);
    return true;
}

void Enemy::update_extra_life() const {
    if (!give_life()) update_generic();
}

// ---------------------------------------------------------------------------------------------
// $95: the bomb eater

void Enemy::eat_bomb() const {
    auto bomb = bomb_on(u16(Cell));
    if (!bomb || (bomb->state() & kCannotEat) || bomb->fuse() < kTooLateToEat) return;
    stage::Map::restore(bomb->cell(), bomb->gfx());
    bomb->clear_blast_map();
    player::Player(kPlayerOne).bomb_went_off();
    bomb->state() = 0;
}

void Enemy::smell(Heading heading, uint16_t distance_field, uint16_t bomb_field) const {
    u16(bomb_field) = 0;
    u8(distance_field) = kNoBomb;
    uint16_t cell = u16(Cell);
    for (int distance = 1; distance <= kSmell; distance++) {
        cell = uint16_t(cell + step_towards(heading));
        if (heading == Heading::Up && cell >= kMapEnd) return;
        if (wram::tile(cell) & tile::Solid) return;
        if (auto bomb = bomb_on(cell)) {
            u8(distance_field) = uint8_t(distance);
            u16(bomb_field) = bomb->ptr();
            return;
        }
    }
}

std::optional<Heading> Enemy::nearest_smell() const {
    struct Scent { uint8_t distance; Heading heading; };
    std::array<Scent, 4> scents{};
    for (int i = 0; i < 4; i++) scents[i] = {u8(kNoses[i].distance_field), kNoses[i].heading};
    // (This word is what release_own_entry() looks at next: the original's last scratch value.)
    wram::u16(wram::addr::LastCellTested) = uint16_t(scents[3].distance | uint16_t(scents[3].heading) << 8);
    // Farthest first, by exchanges: which of two equally near bombs ends up last depends on it.
    for (size_t i = 0; i < scents.size(); i++)
        for (size_t j = i + 1; j < scents.size(); j++)
            if (scents[j].distance > scents[i].distance) std::swap(scents[i], scents[j]);
    if (scents.back().distance == kNoBomb) return std::nullopt;
    return scents.back().heading;
}

void Enemy::turn_to_bomb(Heading heading) const {
    uint16_t next = uint16_t(u16(Cell) + step_towards(heading));
    wram::u16(wram::addr::LastCellTested) = next;
    if (cell_taken(next)) return;
    u16(off_step) = step_towards(heading);
    u16(off_target) = next;
    u16(off_heading) = uint16_t(heading);
    u16(AnimFlags) = 0;
    u16(AnimNumber) = kChaseAnims.of(heading);
    set_velocity();
}

void Enemy::seek_bomb() const {
    if (has(Move::Hurt)) return;
    if (wram::tile(u16(Cell)) == tile::BombTicking) {
        eat_bomb();
        return;
    }
    if (!near_cell_centre(rom::enemy_centre_tolerance(u16(off_speed)))) return;
    for (const Nose &nose : kNoses) smell(nose.heading, nose.distance_field, nose.bomb_field);
    auto heading = nearest_smell();
    if (heading && *heading != this->heading()) turn_to_bomb(*heading);
}

MoveStep Enemy::step_over_bombs() const {
    MoveStep step{Reach::NotThere, std::nullopt, StepResult::Walking};
    keep_to_lane();
    if (!(wram::tile(target_cell()) & tile::Solid)) {
        if (u16(Cell) != target_cell()) return step;
        if (!near_cell_centre(rom::enemy_centre_tolerance(u16(off_speed)))) return step;
        uint16_t next = uint16_t(u16(Cell) + u16(off_step));
        wram::u16(wram::addr::LastCellTested) = next;
        if (!(wram::tile(next) & tile::Solid) && !cell_taken(next)) {
            u16(off_target) = next;
            return step;
        }
    }
    stop_for_a_while(Move(0x7F00), kStandStill);
    step.result = StepResult::Stopped;
    return step;
}

void Enemy::update_bomb_eater() const {
    flame_and_tick();
    seek_bomb();
    if (resume_after_hurt() == Resume::Frozen) return;
    walk_with(&Enemy::step_over_bombs);
}

// ---------------------------------------------------------------------------------------------
// $91: the igniter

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

void Enemy::start_igniting(Heading heading) const {
    u16(AnimNumber) = kAttackAnims.of(heading);
    stop_on_cell_centre();
    u16(off_action) = 0;
    u16(Timer) = 0;
    u16(AnimFlags) = 0;
    u16(kStruckTile) = 0;
    u16(kStruckCell) = 0;
    u8(field::KeptHitPoints) = u8(field::HitPoints);
    u8(field::HitPoints) = kImmune;
    u16(kAttack) |= kAttacking;
}

bool Enemy::look_to_ignite() const {
    if (Object(kPlayerOne).u16(State) & player::state::Dying) return false;
    if (!near_cell_centre(rom::enemy_centre_tolerance(u16(off_speed)))) return false;
    for (Heading heading : kLookOrder)
        if (player_ahead(heading, kAttackReach)) {
            start_igniting(heading);
            return true;
        }
    return false;
}

void Enemy::ignite_neighbour() const {
    if (u16(kAttack) & kStruck) return;
    for (Heading heading : kLookOrder) {
        uint16_t cell = uint16_t(u16(Cell) + step_towards(heading));
        if (cell != Object(kPlayerOne).u16(Cell)) continue;
        u16(kStruckCell) = cell;
        u16(kStruckTile) = wram::tile(cell);
        wram::tile(cell) = tile::Flame;
        u16(kAttack) |= kStruck;
        return;
    }
}

void Enemy::end_igniting() const {
    u16(kAttack) = 0;
    u16(field::Chase) = 0;
    u16(off_move) = 0;
    u16(AnimFlags) = 0;
    u16(field::FacingShown) = 0;
    u16(off_target) = u16(Cell);
    u8(field::HitPoints) = u8(field::KeptHitPoints);
    uint16_t cell = u16(kStruckCell);
    if (!cell) return;
    // The struck cell gets its floor back, unless it held a flame or a bomb that is gone by now.
    uint16_t held = u16(kStruckTile);
    if (held == tile::Flame || (held == tile::BombTicking && !bomb_on(cell))) return;
    wram::tile(cell) = wram::cell_item(cell);
}

bool Enemy::ignite_tick() const {
    if (has(Move::Hurt)) return false;
    if (!(u16(kAttack) & kAttacking)) return look_to_ignite();
    if (u16(Timer) == kAnimationOver) {
        end_igniting();
        return false;
    }
    ignite_neighbour();
    return true;
}

void Enemy::update_igniter() const {
    flame_and_tick();
    if (ignite_tick()) return;
    if (resume_after_hurt() == Resume::Frozen) return;
    if (u16(field::Chase) & kChases) {
        face_heading(kChaseAnims);
        chase_update();
        return;
    }
    if (look_through_walls().in_sight()) u16(field::Chase) |= kChases;
    walk();
}

}  // namespace enemy
