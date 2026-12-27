// What flames and blasts do to an enemy: hurt, stun, dying and death (C1:4ED5 - 5177), and what a
// carrier does with what it carries when it is hurt.
#include "enemies.hpp"
#include "enemy_fields.hpp"
#include "rom.hpp"
#include "sound.hpp"
#include "tiles.hpp"
#include "wram.hpp"
#include "data.hpp"

namespace enemy {
namespace {

// The score an enemy is worth (C5:D412, in hundreds), the animation of its death (C5:D422) and the
// sound it makes when it falls apart (C5:D54E), each by the kind index in +$44 (or +$41).
uint16_t death_score(uint16_t kind) { return wram::rom16(data::at(data::Name::EnemyDamageDeathScore) + uint16_t(kind)); }
uint16_t death_anim(uint16_t kind) { return wram::rom16(data::at(data::Name::EnemyDamageDeathAnim) + uint16_t(kind)); }
uint16_t death_sound(uint16_t index) { return wram::rom16(data::at(data::Name::EnemyDamageDeathSound) + uint16_t(index)); }
// What a carrier carries is dropped with the graphics rows of its heading: C5:C0BA holds the
// pointer to a table of 4 bytes a heading (the first 3 are used).
uint32_t carried_tile_table() { return wram::rom24(data::at(data::Name::EnemyDamageCarriedTileTable)); }

constexpr uint16_t kContactless = 0xA000;     // Flags: set when it dies (bit 15 and bit 13)
constexpr uint16_t kBlastSignal = 0x2000;     // Flags: a blast-type effect has finished
constexpr uint8_t kHitPointsMask = 0x7F;      // +$43: the low 7 bits are the hit points, $7F = immune
constexpr uint16_t kFlameTile = 0x01;         // Tile: a flame is on the cell
constexpr uint16_t kHurtAnim = 0x10;
constexpr uint16_t kDeadAnim = 0x0C;
constexpr uint16_t kBurstPalette = 0x06;
constexpr uint16_t kMountTurned = 0x8000;     // +$BE bit 15: a Shooter that has become a mount
constexpr uint16_t kStunned = 0x0001;         // +$BE bit 0: a Shooter or Teleporter is stunned
constexpr uint16_t kStunGuardCount = 0x000F;
constexpr uint16_t kStunAnim = 0x04;
constexpr uint16_t kLetGoKeep = 0xFFF0;       // Move: what stays when a carrier lets go
constexpr uint16_t kLiveState = 0x9000;       // State of a new object in use
constexpr uint16_t kDroppedFlags = 0x0C00;
constexpr uint16_t kRowHeight = 0x10;         // what is carried drops one cell row (16 px) up
constexpr uint16_t kDroppedKind = 0xF1;       // the type of a dropped carried object
constexpr uint16_t kDroppedAnim = 0x14;
constexpr uint16_t kCarrierAnimBase = 0x08;   // the animations of a carrier that has let go: $08-$0E
constexpr uint16_t kLastAction = 7;           // action while the death animation runs
constexpr uint16_t kHurtKeep = 0x7FF0;        // AnimFlags kept when the hurt animation ends
constexpr uint16_t kEffectFirst = 0x24;       // types $24-$28 of the Kind's low 6 bits are blast effects
constexpr uint16_t kEffectEnd = 0x29;
// The stage's "an effect has finished" signal: two words the player code looks at, and the first
// player's object (its bit 11 = absent, bit 10 = the signal).
constexpr uint16_t kPlayerAbsent = 0x0800;
constexpr uint16_t kPlayerSignalled = 0x0400;

bool is_carrier(uint16_t kind) {
    return kind == uint16_t(EnemyType::CarrierA) || kind == uint16_t(EnemyType::CarrierB);
}
bool is_mounting(uint16_t kind) {
    return kind == uint16_t(EnemyType::Shooter) || kind == uint16_t(EnemyType::Teleporter);
}
bool immune(const Enemy &e) { return (e->hit_points & kHitPointsMask) == kHitPointsMask; }

}  // namespace

void Enemy::flame_check() const {
    if (r_->animation_flags & uint16_t(AnimFlag::Hurt)) return;
    if (r_->flags & kFlashing) return;
    if (immune(*this)) return;
    if (r_->tile != kFlameTile) return;
    hurt();
    uint8_t left = r_->hit_points;
    if (left <= 1) start_dying();                           // that was the last hit point
    else r_->hit_points = uint8_t(left - 1);
}

void Enemy::flame_and_tick() const {
    flame_check();
    common_tick();
}

void Enemy::common_tick() const {
    if (r_->animation_flags & uint16_t(AnimFlag::Hurt)) timer_done();
    move();
    drift();
    flash();
    update_tile();
}

void Enemy::hurt() const {
    if (is_carrier(r_->kind)) let_go();
    freeze_hurt();
}

void Enemy::struck() const {
    if (is_mounting(r_->kind)) stun();
    else take_hit();
}

void Enemy::stun() const {
    uint16_t mount = r_->mount_state;
    if (mount & kMountTurned) return;
    if (mount & kStunned) return;
    if (r_->stun_guard & kStunGuardCount) return;
    r_->mount_state = uint16_t(r_->mount_state | kStunned);
    r_->action = 0;
    r_->animation_number = kStunAnim;
    r_->timer = 0;
    r_->animation_flags = uint16_t((r_->animation_flags & ~kRestartAnim) | uint16_t(AnimFlag::Hurt));
    stop_speeds(*this);
    r_->flags = uint16_t(r_->flags | kFlashing);
    r_->flash_time = 0xFF;
}

void Enemy::take_hit() const {
    if (immune(*this)) return;
    if (is_carrier(r_->kind) && r_->action) return;     // busy with what it carries
    freeze_hurt();
    uint8_t left = r_->hit_points;
    if (left <= 1) start_dying();                           // that was the last hit point
    else r_->hit_points = uint8_t(left - 1);
}

void Enemy::freeze_hurt() const {
    r_->action = 0;
    r_->kept_animation = r_->animation_number;
    r_->animation_number = kHurtAnim;
    r_->timer = 0;
    r_->animation_flags = uint16_t((r_->animation_flags & ~kRestartAnim) | uint16_t(AnimFlag::Hurt));
    stop_speeds(*this);
    set_move_flags((move_flags() & ~Move::Recovered) | Move::Hurt);
}

void Enemy::let_go() const {
    if (!r_->action) return;                           // it carries nothing
    if (!has(Move::Dropped)) drop_carried();
    r_->move = uint16_t(r_->move & kLetGoKeep);
    // Face the way it was walking: +$08 up .. +$0E right, by the direction bits of the animation.
    r_->animation_number = uint16_t(kCarrierAnimBase + (r_->animation_number & 0x0006));
}

void Enemy::drop_carried() const { release_carried(r_->heading, carried_tile_table()); }

void Enemy::release_carried(uint16_t heading, uint32_t tiles) const {
    auto dropped = Object::allocate();
    if (!dropped) return;
    dropped->clear();
    set_move_flags(move_flags() | Move::Dropped);
    (*dropped)->state = kLiveState;
    (*dropped)->flags = kDroppedFlags;
    (*dropped)->x = r_->x;
    (*dropped)->y = uint16_t(uint16_t(r_->y - kRowHeight) & g_state->stage.y_mask);
    // The dropped object takes the heading and the graphics rows of that heading.
    (*dropped)->heading = heading;
    (*dropped)->carried = r_->carried;
    uint16_t row = uint16_t(heading << 2);
    (*dropped)->flight = wram::rom24(tiles + row);
    (*dropped)->own_palette = r_->own_palette;
    (*dropped)->palette = r_->own_palette;
    (*dropped)->kind = kDroppedKind;
    (*dropped)->base_tile = r_->base_tile;
    (*dropped)->animation_number = kDroppedAnim;
    (*dropped)->started = 1;
    (*dropped)->animations[0] = r_->animations[0];
}

void Enemy::recover() const {
    r_->action = 0;
    r_->animation_number = r_->kept_animation;
    r_->animation_flags = uint16_t(r_->animation_flags & kHurtKeep);
    r_->palette = r_->own_palette;
    r_->base_tile = r_->base_tile_kept;
    r_->flags = uint16_t(r_->flags & ~kFlashing);
    set_move_flags(move_flags() | Move::Recovered);
}

void Enemy::start_dying() const {
    r_->animation_flags = uint16_t(r_->animation_flags | uint16_t(AnimFlag::Dying));
    r_->flags = uint16_t(r_->flags | kFlashing);
    r_->flash_time = 0xFF;
}

void Enemy::timer_done() const {
    if (r_->timer != kAnimationOver) return;
    uint16_t f = r_->animation_flags;
    if (f & uint16_t(AnimFlag::Gone)) {
        die();
    } else if (f & uint16_t(AnimFlag::Bursting)) {
        uint16_t kind = r_->kind;
        if (kind == uint16_t(EnemyType::ExtraLife) || (is_mounting(kind) && (r_->mount_state & kMountTurned)))
            die();
        else
            start_death_animation();
    } else if (f & uint16_t(AnimFlag::Dying)) {
        end_dying();
    } else {
        recover();
    }
}

void Enemy::die() const {
    r_->action = 0;
    r_->animation_number = kDeadAnim;
    r_->animation_flags = uint16_t(r_->animation_flags & 0xFFF0);
    r_->flags = uint16_t(r_->flags & ~kFlashing);
    r_->palette = r_->own_palette;
    r_->base_tile = r_->base_tile_kept;
    r_->flags = uint16_t(r_->flags | kContactless);
    r_->y = 0;
    if (is_mounting(r_->kind)) {
        cells::tile(r_->cell) = cells::under(r_->cell);       // the floor it stood on comes back
    } else {
        g_state->player.score_hundreds =
            uint16_t(g_state->player.score_hundreds + death_score(r_->kind_index));
    }
}

void Enemy::start_death_animation() const {
    r_->action = kLastAction;
    r_->animation_flags = uint16_t((r_->animation_flags & ~kRestartAnim) | uint16_t(AnimFlag::Gone));
    r_->base_tile = 0;
    r_->animation_number = death_anim(r_->kind_index);
}

void Enemy::end_dying() const {
    uint16_t kind = r_->kind & tile::TypeMask;
    if (kind >= kEffectFirst && kind < kEffectEnd) {         // a blast-type effect: tell the stage
        g_state->stage.intro_runs = 0xFFFF;
        g_state->stage.walk_in = 0;
        r_->flags = uint16_t(r_->flags | kBlastSignal);
        const Object player = first_player();
        if (!(player->state & kPlayerAbsent)) {
            player->state |= kPlayerSignalled;
            player->pad = 0;
        }
        return;
    }
    r_->action = kLastAction;
    uint16_t index = uint16_t((r_->burst_sound << 1) & 0xFF);
    r_->animation_number = index;
    sound::play_code(uint8_t(death_sound(index)));
    r_->animation_flags = uint16_t((r_->animation_flags & ~kRestartAnim) | uint16_t(AnimFlag::Bursting));
    r_->base_tile = 0;
    r_->flags = uint16_t(r_->flags & ~kFlashing);
    r_->palette = kBurstPalette;
}

void Enemy::copy_carried_tiles(const Object &dropped) const {
    // (C1:525E for a hook: the heading and tiles of an object a carrier has just let go.)
    dropped->heading = r_->heading;
    dropped->carried = r_->carried;
    uint16_t row = uint16_t(r_->heading << 2);
    dropped->flight = wram::rom24(carried_tile_table() + row);
}

}  // namespace enemy
