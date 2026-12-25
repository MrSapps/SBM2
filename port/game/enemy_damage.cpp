// What flames and blasts do to an enemy: hurt, stun, dying and death (C1:4ED5 - 5177), and what a
// carrier does with what it carries when it is hurt.
#include "enemies.hpp"
#include "enemy_fields.hpp"
#include "rom.hpp"
#include "sound.hpp"
#include "tiles.hpp"

namespace enemy {
namespace {

// The score an enemy is worth (C5:D412, in hundreds), the animation of its death (C5:D422) and the
// sound it makes when it falls apart (C5:D54E), each by the kind index in +$44 (or +$41).
uint16_t death_score(uint16_t kind) { return wram::rom16(0xC5D412u + uint16_t(kind)); }
uint16_t death_anim(uint16_t kind) { return wram::rom16(0xC5D422u + uint16_t(kind)); }
uint16_t death_sound(uint16_t index) { return wram::rom16(0xC5D54Eu + uint16_t(index)); }
// What a carrier carries is dropped with the graphics rows of its heading: C5:C0BA holds the
// pointer to a table of 4 bytes a heading (the first 3 are used).
uint32_t carried_tile_table() { return wram::rom24(0xC5C0BAu); }

constexpr uint16_t kContactless = 0xA000;     // Flags: set when it dies (bit 15 and bit 13)
constexpr uint16_t kBlastSignal = 0x2000;     // Flags: a blast-type effect has finished
constexpr uint8_t kHitPointsMask = 0x7F;      // +$43: the low 7 bits are the hit points, $7F = immune
constexpr uint16_t kFlameTile = 0x01;         // Tile: a flame is on the cell
constexpr uint16_t kHurtAnim = 0x10;
constexpr uint16_t kDeadAnim = 0x0C;
constexpr uint16_t kBurstPalette = 0x06;
constexpr uint16_t kMountTurned = 0x8000;     // +$BE bit 15: a Shooter that has become a mount
constexpr uint16_t kStunned = 0x0001;         // +$BE bit 0: a Shooter or Teleporter is stunned
constexpr uint16_t kStunGuard = 0xD0;         // word: a count in the low 4 bits keeps the stun off
constexpr uint16_t kStunGuardCount = 0x000F;
constexpr uint16_t kStunAnim = 0x04;
constexpr uint16_t kLetGoKeep = 0xFFF0;       // Move: what stays when a carrier lets go
constexpr uint16_t kLiveState = 0x9000;       // State of a new object in use
constexpr uint16_t kDroppedFlags = 0x0C00;
constexpr uint16_t kRowHeight = 0x10;         // what is carried drops one cell row (16 px) up
constexpr uint32_t kCoordinateMask = 0x7E5D3C;   // a mask the stage keeps for object coordinates
constexpr uint16_t kDroppedKind = 0xF1;       // the type of a dropped carried object
constexpr uint16_t kDroppedAnim = 0x14;
constexpr uint16_t kDroppedStart = 0x08;      // word: 1 = just started
constexpr uint16_t kCarriedTiles = 0xAC;      // the 3 graphics bytes of the dropped object
constexpr uint32_t kDropTiles = 0x7E5C08;     // ... and where the graphics code finds them (every 2nd byte)
constexpr uint16_t kCarrierAnimBase = 0x08;   // the animations of a carrier that has let go: $08-$0E
constexpr uint16_t kLastAction = 7;           // action while the death animation runs
constexpr uint16_t kHurtKeep = 0x7FF0;        // AnimFlags kept when the hurt animation ends
constexpr uint16_t kKindIndex = 0x41;         // byte: index of the sound it makes when it bursts
constexpr uint16_t kEffectFirst = 0x24;       // types $24-$28 of the Kind's low 6 bits are blast effects
constexpr uint16_t kEffectEnd = 0x29;
// The stage's "an effect has finished" signal: two words the player code looks at, and the first
// player's object (its bit 11 = absent, bit 10 = the signal).
constexpr uint32_t kSignalWord = 0x7E5E48;
constexpr uint32_t kSignalMirror = 0x7E5E4A;
constexpr uint32_t kPlayerPending = 0x7E806E;
constexpr uint16_t kPlayerAbsent = 0x0800;
constexpr uint16_t kPlayerSignalled = 0x0400;

bool is_carrier(uint16_t kind) {
    return kind == uint16_t(EnemyType::CarrierA) || kind == uint16_t(EnemyType::CarrierB);
}
bool is_mounting(uint16_t kind) {
    return kind == uint16_t(EnemyType::Shooter) || kind == uint16_t(EnemyType::Teleporter);
}
bool immune(const Enemy &e) { return (e.u8(field::HitPoints) & kHitPointsMask) == kHitPointsMask; }

}  // namespace

void Enemy::flame_check() const {
    if (u16(AnimFlags) & uint16_t(AnimFlag::Hurt)) return;
    if (u16(Flags) & kFlashing) return;
    if (immune(*this)) return;
    if (u8(Tile) != kFlameTile) return;
    hurt();
    uint8_t left = u8(field::HitPoints);
    if (left <= 1) start_dying();                           // that was the last hit point
    else u8(field::HitPoints) = uint8_t(left - 1);
}

void Enemy::flame_and_tick() const {
    flame_check();
    common_tick();
}

void Enemy::common_tick() const {
    if (u16(AnimFlags) & uint16_t(AnimFlag::Hurt)) timer_done();
    move();
    drift();
    flash();
    update_tile();
}

void Enemy::hurt() const {
    if (is_carrier(u16(Kind))) let_go();
    freeze_hurt();
}

void Enemy::struck() const {
    if (is_mounting(u16(Kind))) stun();
    else take_hit();
}

void Enemy::stun() const {
    uint16_t mount = u16(field::Mount);
    if (mount & kMountTurned) return;
    if (mount & kStunned) return;
    if (u16(kStunGuard) & kStunGuardCount) return;
    u16(field::Mount) = uint16_t(u16(field::Mount) | kStunned);
    u16(off_action) = 0;
    u16(AnimNumber) = kStunAnim;
    u16(Timer) = 0;
    u16(AnimFlags) = uint16_t((u16(AnimFlags) & ~kRestartAnim) | uint16_t(AnimFlag::Hurt));
    stop_speeds(*this);
    u16(Flags) = uint16_t(u16(Flags) | kFlashing);
    u8(field::FlashTime) = 0xFF;
}

void Enemy::take_hit() const {
    if (immune(*this)) return;
    if (is_carrier(u16(Kind)) && u16(off_action)) return;     // busy with what it carries
    freeze_hurt();
    uint8_t left = u8(field::HitPoints);
    if (left <= 1) start_dying();                           // that was the last hit point
    else u8(field::HitPoints) = uint8_t(left - 1);
}

void Enemy::freeze_hurt() const {
    u16(off_action) = 0;
    u16(field::SavedAnim) = u16(AnimNumber);
    u16(AnimNumber) = kHurtAnim;
    u16(Timer) = 0;
    u16(AnimFlags) = uint16_t((u16(AnimFlags) & ~kRestartAnim) | uint16_t(AnimFlag::Hurt));
    stop_speeds(*this);
    set_move_flags((move_flags() & ~Move::Recovered) | Move::Hurt);
}

void Enemy::let_go() const {
    if (!u16(off_action)) return;                           // it carries nothing
    if (!has(Move::Dropped)) drop_carried();
    u16(off_move) = uint16_t(u16(off_move) & kLetGoKeep);
    // Face the way it was walking: +$08 up .. +$0E right, by the direction bits of the animation.
    u16(AnimNumber) = uint16_t(kCarrierAnimBase + (u16(AnimNumber) & 0x0006));
}

void Enemy::drop_carried() const { release_carried(u16(off_heading), carried_tile_table()); }

void Enemy::release_carried(uint16_t heading, uint32_t tiles) const {
    auto dropped = Object::allocate();
    if (!dropped) return;
    dropped->clear();
    set_move_flags(move_flags() | Move::Dropped);
    dropped->u16(State) = kLiveState;
    dropped->u16(Flags) = kDroppedFlags;
    dropped->u16(X) = u16(X);
    dropped->u16(Y) = uint16_t(uint16_t(u16(Y) - kRowHeight) & wram::u16(kCoordinateMask));
    // The dropped object takes the heading and the graphics rows of that heading.
    dropped->u16(off_heading) = heading;
    dropped->u16(field::CarriedWord) = u16(field::CarriedWord);
    uint16_t row = uint16_t(heading << 2);
    for (uint16_t i = 0; i < 3; i++) {
        uint8_t b = wram::rom8(tiles + row + i);
        wram::u8(kDropTiles + 2 * i) = b;
        dropped->u8(kCarriedTiles + i) = b;
    }
    dropped->u16(field::NormalPalette) = u16(field::NormalPalette);
    dropped->u16(field::Palette) = u16(field::NormalPalette);
    dropped->u16(Kind) = kDroppedKind;
    dropped->u16(field::FrameCount) = u16(field::FrameCount);
    dropped->u16(AnimNumber) = kDroppedAnim;
    dropped->u16(kDroppedStart) = 1;
    for (uint16_t i = 0; i < 3; i++) dropped->u8(AiRoutine + i) = u8(AiRoutine + i);
}

void Enemy::recover() const {
    u16(off_action) = 0;
    u16(AnimNumber) = u16(field::SavedAnim);
    u16(AnimFlags) = uint16_t(u16(AnimFlags) & kHurtKeep);
    u16(field::Palette) = u16(field::NormalPalette);
    u16(field::FrameCount) = u16(field::FrameCountStart);
    u16(Flags) = uint16_t(u16(Flags) & ~kFlashing);
    set_move_flags(move_flags() | Move::Recovered);
}

void Enemy::start_dying() const {
    u16(AnimFlags) = uint16_t(u16(AnimFlags) | uint16_t(AnimFlag::Dying));
    u16(Flags) = uint16_t(u16(Flags) | kFlashing);
    u8(field::FlashTime) = 0xFF;
}

void Enemy::timer_done() const {
    if (u16(Timer) != kAnimationOver) return;
    uint16_t f = u16(AnimFlags);
    if (f & uint16_t(AnimFlag::Gone)) {
        die();
    } else if (f & uint16_t(AnimFlag::Bursting)) {
        uint16_t kind = u16(Kind);
        if (kind == uint16_t(EnemyType::ExtraLife) || (is_mounting(kind) && (u16(field::Mount) & kMountTurned)))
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
    u16(off_action) = 0;
    u16(AnimNumber) = kDeadAnim;
    u16(AnimFlags) = uint16_t(u16(AnimFlags) & 0xFFF0);
    u16(Flags) = uint16_t(u16(Flags) & ~kFlashing);
    u16(field::Palette) = u16(field::NormalPalette);
    u16(field::FrameCount) = u16(field::FrameCountStart);
    u16(Flags) = uint16_t(u16(Flags) | kContactless);
    u16(Y) = 0;
    if (is_mounting(u16(Kind))) {
        wram::tile(u16(Cell)) = wram::cell_item(u16(Cell));       // the floor it stood on comes back
    } else {
        wram::u16(wram::addr::ScoreHundreds) =
            uint16_t(wram::u16(wram::addr::ScoreHundreds) + death_score(u16(off_kind)));
    }
}

void Enemy::start_death_animation() const {
    u16(off_action) = kLastAction;
    u16(AnimFlags) = uint16_t((u16(AnimFlags) & ~kRestartAnim) | uint16_t(AnimFlag::Gone));
    u16(field::FrameCount) = 0;
    u16(AnimNumber) = death_anim(u16(off_kind));
}

void Enemy::end_dying() const {
    uint16_t kind = u16(Kind) & tile::TypeMask;
    if (kind >= kEffectFirst && kind < kEffectEnd) {         // a blast-type effect: tell the stage
        wram::u16(kSignalWord) = 0xFFFF;
        wram::u16(kSignalMirror) = 0;
        u16(Flags) = uint16_t(u16(Flags) | kBlastSignal);
        uint16_t player = wram::u16(wram::addr::Player1);
        if (!(player & kPlayerAbsent)) {
            wram::u16(wram::addr::Player1) = uint16_t(player | kPlayerSignalled);
            wram::u16(kPlayerPending) = 0;
        }
        return;
    }
    u16(off_action) = kLastAction;
    uint16_t index = uint16_t((u8(kKindIndex) << 1) & 0xFF);
    u16(AnimNumber) = index;
    uint16_t word = death_sound(index);
    sound::Command burst{uint8_t(word), uint8_t(word >> 8), 0, 0};
    sound::Queue::push(burst);
    u16(AnimFlags) = uint16_t((u16(AnimFlags) & ~kRestartAnim) | uint16_t(AnimFlag::Bursting));
    u16(field::FrameCount) = 0;
    u16(Flags) = uint16_t(u16(Flags) & ~kFlashing);
    u16(field::Palette) = kBurstPalette;
}

void Enemy::copy_carried_tiles(const Object &dropped) const {
    // (C1:525E for a hook: the heading and tiles of an object a carrier has just let go.)
    dropped.u16(off_heading) = u16(off_heading);
    dropped.u16(field::CarriedWord) = u16(field::CarriedWord);
    uint16_t row = uint16_t(u16(off_heading) << 2);
    for (uint16_t i = 0; i < 3; i++) {
        uint8_t b = wram::rom8(carried_tile_table() + row + i);
        wram::u8(kDropTiles + 2 * i) = b;
        dropped.u8(kCarriedTiles + i) = b;
    }
}

}  // namespace enemy
