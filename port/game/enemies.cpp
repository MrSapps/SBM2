#include "enemies.hpp"
#include "player.hpp"

#include "bombs.hpp"
#include "boss_engine.hpp"
#include "bridge.hpp"
#include "object_kinds.hpp"
#include "object_list.hpp"
#include "rom.hpp"
#include "sound.hpp"
#include "stage.hpp"
#include "tiles.hpp"

extern "C" {
#include "hook.h"

// The tables in the ROM that only this file reads.
namespace rom {
// The score an enemy is worth (C5:D412, in hundreds), the animation of its death (C5:D422) and the
// sound it makes when it falls apart (C5:D54E), each by the kind index in +$44 (or +$41).
inline uint16_t enemy_score(uint16_t kind) { return wram::rom16(0xC5D412u + uint16_t(kind)); }
inline uint16_t enemy_death_anim(uint16_t kind) { return wram::rom16(0xC5D422u + uint16_t(kind)); }
inline uint16_t enemy_death_sound(uint16_t index) { return wram::rom16(0xC5D54Eu + uint16_t(index)); }
// The four headings in the order an enemy's random pick numbers them (0 up, 1 down, 2 left,
// 3 right): where the neighbour's tile and cell are kept in the record (+$D2.. / +$C2..), the
// walking animation, the direction bits (+$6C) and the cell step (+$4A).
inline uint16_t heading_tile_field(uint16_t h) { return wram::rom16(0xC5D910u + h * 4u); }
inline uint16_t heading_cell_field(uint16_t h) { return wram::rom16(0xC5D912u + h * 4u); }
inline uint16_t heading_anim(uint16_t h) { return wram::rom16(0xC5D920u + h * 4u); }
inline uint16_t heading_bits(uint16_t h) { return wram::rom16(0xC5D922u + h * 4u); }
// C5:D8D4  The state bits (+$00 low byte) of a player a jump pad throws: [0] a right pad, [1] a left one.
inline uint16_t jump_pad_throw_state(uint16_t i) { return wram::rom16(0xC5D8D4u + i * 2u); }
// C5:D8D8 / D8E0  ... its motion words: [0] / [1] the speed and fraction along y / x, [2] / [3]
// what changes it each frame.
inline uint16_t jump_pad_throw_y(uint16_t i) { return wram::rom16(0xC5D8D8u + i * 2u); }
inline uint16_t jump_pad_throw_x(uint16_t i) { return wram::rom16(0xC5D8E0u + i * 2u); }
inline uint16_t heading_step(uint16_t h) { return wram::rom16(0xC5D930u + h * 4u); }
// Enemies: the types that never hurt on contact ($FFFF-ended list, C5:D850), and the table of the
// per-type routines (C1:623E, 3 bytes a type, indexed by the type's low 6 bits).
inline uint16_t enemy_never_hurts(uint16_t position) { return wram::rom16(0xC5D850u + position); }
constexpr uint32_t kEnemyRoutineTable = 0xC1623E;
// The kinds a burning exit never lets out ($8000-ended list, C5:D554; `position` in bytes).
inline uint16_t exit_keeps_kind(uint16_t position) { return wram::rom16(0xC5D554u + position); }
// What a carrier carries is dropped with the graphics rows of its heading: C5:C0BA holds the
// pointer to a table of 4 bytes a heading (the first 3 are used).
inline uint32_t carried_tile_table() { return wram::rom24(0xC5C0BAu); }
// ... and what a mini-boss throws, with those of the distance (3-5 cells; any other: 3).
inline uint32_t thrown_tile_table(uint16_t distance) {
    uint16_t entry = distance >= 3 && distance < 6 ? distance : 3;
    return wram::rom24(0xC5C0B6u + entry * 4u);
}
}  // namespace rom
}

namespace enemy {
namespace {

constexpr uint16_t kFirstEnemyEntry = 8;      // the first entries of the object lists are the players
constexpr uint16_t kListEnd = 0xFFFF;
constexpr uint16_t kFrozenWait = 0x20;        // frames an enemy that cannot go on stands still
constexpr uint16_t kTopRowEnd = 0x80;         // cells below this offset have no row above them
constexpr uint16_t kMapSize = 0x2000;         // the cell maps are 32 rows of $80 bytes
constexpr uint16_t kHeadings = 4;             // up, down, left, right
constexpr uint16_t kRestartAnim = 0x8000;     // AnimFlags: restart the animation
// What stays of the move flags when a move ends: all but Moving (a finished step), or only the
// type's own bits (bits 8-14: a stopped walker forgets its low byte too).
constexpr Move kKeepAfterFinish = Move(0x7FFF);
constexpr Move kKeepAfterStop = Move(0x7F00);
constexpr Move kKeepOnResume = Move(0xC000);  // Moving and the type bit 14: what a hurt enemy keeps

// The cell an enemy tested last for other enemies (cell_taken / try_continue /
// try_pick_direction). This is real game state, not scratch: try_pick_direction looks at it while
// it frees the enemy's own list entry, so what an earlier enemy tested this frame changes what a
// later one may pick.
constexpr uint32_t kLastCellTested = wram::addr::LastCellTested;

// Damage and death.
constexpr uint16_t kFlashing = 0x0020;        // Flags: it is flashing (just hit): immune for now
constexpr uint16_t kContactless = 0xA000;     // Flags: set when it dies (bit 15 and bit 13)
constexpr uint16_t kBlastSignal = 0x2000;     // Flags: a blast-type effect has finished
constexpr uint16_t kFlashTime = 0xB9;         // byte: frames of flashing left ($FF = until stopped)
constexpr uint16_t kHitPoints = 0x43;         // byte: low 7 bits are the hit points, $7F = immune
constexpr uint8_t kHitPointsMask = 0x7F;
constexpr uint16_t kFlameTile = 0x01;         // Tile: a flame is on the cell
constexpr uint16_t kSavedAnim = 0x66;         // the walking animation, kept while it is hurt
constexpr uint16_t kHurtAnim = 0x10;
constexpr uint16_t kDeadAnim = 0x0C;
constexpr uint16_t kPalette = 0x06;           // palette now / as it should be (+$2A)
constexpr uint16_t kNormalPalette = 0x2A;
constexpr uint16_t kBurstPalette = 0x06;
constexpr uint16_t kFrameCount = 0x88;        // frame counter of the animation / the one to restart at
constexpr uint16_t kFrameCountStart = 0x8A;
constexpr uint16_t kMountFlag = 0xBE;         // word: bit 15 set once a shooter has become a mount
constexpr uint16_t kMountTurned = 0x8000;     // +$BE bit 15: a Shooter that has become a mount
constexpr uint16_t kStunned = 0x0001;         // +$BE bit 0: a Shooter or Teleporter is stunned
constexpr uint16_t kStunGuard = 0xD0;         // word: a count in the low 4 bits keeps the stun off
constexpr uint16_t kStunGuardCount = 0x000F;
constexpr uint16_t kStunAnim = 0x04;
constexpr uint16_t kLetGoKeep = 0xFFF0;       // Move: what stays when a carrier lets go
constexpr uint16_t kLiveState = 0x9000;        // State of a new object in use
constexpr uint16_t kDroppedFlags = 0x0C00;
constexpr uint16_t kRowHeight = 0x10;         // what is carried drops one cell row (16 px) up
constexpr uint32_t kCoordinateMask = 0x7E5D3C;   // a mask the stage keeps for object coordinates
constexpr uint16_t kDroppedKind = 0xF1;       // the type of a dropped carried object
constexpr uint16_t kDroppedAnim = 0x14;
constexpr uint16_t kDroppedStart = 0x08;      // word: 1 = just started
constexpr uint16_t kCarriedWord = 0xBC;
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

}  // namespace

CellScan Enemy::scan_cells(uint16_t cell) {
    for (uint16_t i = kFirstEnemyEntry;; i += 2) {
        uint16_t there = wram::u16(wram::addr::ObjectCells + i);
        if (there & 0x8000) return {false, i, there};     // the end of the list
        if (there == cell) return {true, i, there};
        uint16_t target = wram::u16(wram::addr::ObjectTargetCells + i);
        if (target == cell) return {true, i, target};
    }
}

bool Enemy::cell_taken(uint16_t cell) { return scan_cells(cell).taken; }

void Enemy::read_neighbours() const {
    uint16_t cell = u16(Cell);
    if (uint16_t(cell - kTopRowEnd) >= kMapSize) return;   // the top row has no row above
    for (uint16_t h = 0; h < kHeadings; h++) {
        uint16_t next = uint16_t(cell + rom::heading_step(h));
        u16(rom::heading_cell_field(h)) = next;
        u16(rom::heading_tile_field(h)) = wram::tile(next);
    }
}

void Enemy::release_own_entry() const {
    for (uint16_t i = kFirstEnemyEntry;; i += 2) {
        uint16_t object = wram::u16(wram::addr::ObjectList + i);
        if (object == kListEnd) return;
        if (object == ptr()) {
            wram::u16(wram::addr::ObjectCells + i) = 0;
            wram::u16(wram::addr::ObjectTargetCells + i) = 0;
            return;
        }
        // (The original compares with the cell tested last, whoever tested it: an enemy that
        // has just picked its target blocks the release of every later one this frame.)
        if (wram::u16(wram::addr::ObjectTargetCells + i) == wram::u16(kLastCellTested)) return;
    }
}

std::optional<DirectionPick> Enemy::count_down_wait() const {
    uint16_t wait = u16(off_wait);
    // (A wait that runs out is not written back: it stays 1.)
    if (wait && --wait) {
        u16(off_wait) = wait;
        return DirectionPick{Pick::Waiting, 0, wait, {}};
    }
    return std::nullopt;
}

DirectionPick Enemy::try_pick_direction() const {
    if (auto waiting = count_down_wait()) return *waiting;
    release_own_entry();
    return pick_heading(wram::u16(wram::addr::RandomWord) & 3);
}

DirectionPick Enemy::pick_heading(uint16_t h) const {
    uint16_t tile = u16(rom::heading_tile_field(h));
    if (tile & tile::Solid) return {Pick::Wall, h, tile, {}};
    if (tile == tile::BombTicking) return {Pick::Bomb, h, tile, {}};
    return take_heading(h, tile);
}

DirectionPick Enemy::take_heading(uint16_t h, uint16_t tile) const {
    uint16_t cell = u16(rom::heading_cell_field(h));
    wram::u16(kLastCellTested) = cell;
    CellScan scan = scan_cells(cell);
    if (scan.taken) return {Pick::Taken, h, tile, scan};
    u16(off_action) = 0;
    u16(off_target) = cell;
    u16(AnimNumber) = rom::heading_anim(h);
    u16(off_step) = rom::heading_step(h);
    u16(off_heading) = rom::heading_bits(h);
    return {Pick::Picked, h, tile, scan};
}

void Enemy::start_move() const {
    set_move_flags(move_flags() | Move::Moving);
    u16(AnimFlags) &= uint16_t(~kRestartAnim);
    set_velocity();
}

void Enemy::set_velocity() const {
    stop_y();
    stop_x();
    u16(State) &= ~(RunsLeft | RunsUp);
    if (moves_horizontally()) {
        if (heads(Heading::Left)) u16(State) |= RunsLeft;
        u16(XSpeed) = u16(off_speed);
        u16(XSpeedFrac) = u16(off_speed_frac);
    } else {
        if (heads(Heading::Up)) u16(State) |= RunsUp;
        u16(YSpeed) = u16(off_speed);
        u16(YSpeedFrac) = u16(off_speed_frac);
    }
}

Continuation Enemy::try_continue() const {
    uint16_t cell = uint16_t(u16(Cell) + u16(off_step));
    wram::u16(kLastCellTested) = cell;
    uint16_t tile = wram::tile(cell);
    if (tile & tile::Solid) return {Blocker::Wall, cell, tile, 0};
    if (tile == tile::BombTicking) return {Blocker::Bomb, cell, tile, 0};
    CellScan scan = scan_cells(cell);
    if (scan.taken) return {Blocker::Taken, cell, tile, scan.index};
    u16(off_target) = cell;
    return {Blocker::None, cell, tile, scan.index};
}

void Enemy::keep_to_lane() const {
    stage::CellCentre at = stage::Map::centre(u16(Cell));
    if (moves_horizontally()) u16(Y) = at.y;
    else u16(X) = at.x;
}

Reach Enemy::reach() const {
    keep_to_lane();
    uint16_t target = target_cell();
    uint16_t tile = wram::tile(target);
    if (tile == tile::BombTicking || (tile & tile::Solid)) return Reach::Blocked;
    if (u16(Cell) != target) return Reach::NotThere;
    if (!near_cell_centre(rom::enemy_centre_tolerance(u16(off_speed)))) return Reach::NotCentred;
    return Reach::Centred;
}

void Enemy::stop_for_a_while(Move keep, uint16_t rest) const {
    u16(off_wait) = rest;
    stop_at_cell_centre();
    set_move_flags(move_flags() & keep);
}

MoveStep Enemy::move_step() const { return step_or_rest(kFrozenWait); }

MoveStep Enemy::step_or_rest(uint16_t rest) const {
    MoveStep step{reach(), std::nullopt, StepResult::Walking};
    if (step.reach == Reach::NotThere || step.reach == Reach::NotCentred) return step;
    if (step.reach == Reach::Centred) {
        step.cont = try_continue();
        if (*step.cont) return step;
    }
    stop_for_a_while(kKeepAfterStop, rest);
    step.result = StepResult::Stopped;
    return step;
}

StepResult Enemy::finish_step(Reach *how) const {
    Reach r = reach();
    if (how) *how = r;
    if (r == Reach::NotThere || r == Reach::NotCentred) return StepResult::Walking;
    stop_for_a_while(kKeepAfterFinish, kFrozenWait);
    return StepResult::Stopped;
}

Head Enemy::flame_and_tick() const {
    Head head{flame_check(), u16(Cell)};
    common_tick();
    return head;
}

Resume Enemy::hurt_check() const {
    if (!has(Move::Hurt)) return Resume::NotHurt;
    return has(Move::Recovered) ? Resume::Resumed : Resume::Frozen;
}

void Enemy::forget_hurt() const { set_move_flags(move_flags() & kKeepOnResume); }

Resume Enemy::resume_after_hurt() const {
    Resume r = hurt_check();
    if (r == Resume::Resumed) {
        forget_hurt();
        start_move();
    }
    return r;
}

Walk Enemy::walk() const { return walk_with(&Enemy::move_step); }

Walk Enemy::walk_with(MoveStep (Enemy::*step)() const) const {
    Walk w{};
    if (moving()) {
        w.stepped = true;
        w.step = (this->*step)();
        return w;
    }
    return wander();
}

Walk Enemy::wander() const {
    Walk w{};
    w.top_row = uint16_t(u16(Cell) - kTopRowEnd) >= kMapSize;
    read_neighbours();
    w.pick = try_pick_direction();
    if (w.pick) {
        start_move();
        w.started = true;
    }
    return w;
}

GenericTick Enemy::update_generic() const {
    GenericTick tick{flame_and_tick(), Resume::NotHurt, {}};
    tick.resume = resume_after_hurt();
    if (tick.resume != Resume::Frozen) tick.walk = walk();
    return tick;
}

// ---------------------------------------------------------------------------------------------
// Damage and death (C1:4ED5 - 5177)

FlameResult Enemy::flame_check() const {
    if (u16(AnimFlags) & uint16_t(AnimFlag::Hurt)) return FlameResult::AlreadyHurt;
    if (u16(Flags) & kFlashing) return FlameResult::Flashing;
    if ((u8(kHitPoints) & kHitPointsMask) == kHitPointsMask) return FlameResult::Immune;
    if (u8(Tile) != kFlameTile) return FlameResult::NoFlame;
    hurt();
    uint8_t left = u8(kHitPoints);
    if (left <= 1) {                                        // that was the last hit point
        start_dying();
        return FlameResult::Dying;
    }
    u8(kHitPoints) = uint8_t(left - 1);
    return FlameResult::Wounded;
}

void Enemy::hurt() const {
    if (u16(Kind) == uint16_t(EnemyType::CarrierA) || u16(Kind) == uint16_t(EnemyType::CarrierB)) let_go();
    freeze_hurt();
}

Blow Enemy::struck() const {
    if (u16(Kind) == uint16_t(EnemyType::Shooter) || u16(Kind) == uint16_t(EnemyType::Teleporter)) return stun();
    return take_hit();
}

Blow Enemy::stun() const {
    uint16_t mount = u16(kMountFlag);
    if (mount & kMountTurned) return Blow::Mounted;
    if (mount & kStunned) return Blow::AlreadyStunned;
    if (u16(kStunGuard) & kStunGuardCount) return Blow::Busy;
    u16(kMountFlag) = uint16_t(u16(kMountFlag) | kStunned);
    u16(off_action) = 0;
    u16(AnimNumber) = kStunAnim;
    u16(Timer) = 0;
    u16(AnimFlags) = uint16_t((u16(AnimFlags) & ~uint16_t(AnimFlag::Restart)) | uint16_t(AnimFlag::Hurt));
    u16(XSpeed) = 0;
    u16(XSpeedFrac) = 0;
    u16(YSpeed) = 0;
    u16(YSpeedFrac) = 0;
    u16(Flags) = uint16_t(u16(Flags) | kFlashing);
    u8(kFlashTime) = 0xFF;
    return Blow::Stunned;
}

Blow Enemy::take_hit() const {
    if ((u8(kHitPoints) & kHitPointsMask) == kHitPointsMask) return Blow::Immune;
    if ((u16(Kind) == uint16_t(EnemyType::CarrierA) || u16(Kind) == uint16_t(EnemyType::CarrierB)) && u16(off_action))
        return Blow::Shielded;
    freeze_hurt();
    uint8_t left = u8(kHitPoints);
    if (left <= 1) {                                        // that was the last hit point
        start_dying();
        return Blow::Dying;
    }
    u8(kHitPoints) = uint8_t(left - 1);
    return Blow::Wounded;
}

void Enemy::freeze_hurt() const {
    u16(off_action) = 0;
    u16(kSavedAnim) = u16(AnimNumber);
    u16(AnimNumber) = kHurtAnim;
    u16(Timer) = 0;
    u16(AnimFlags) = uint16_t((u16(AnimFlags) & ~uint16_t(AnimFlag::Restart)) | uint16_t(AnimFlag::Hurt));
    u16(XSpeed) = 0;
    u16(XSpeedFrac) = 0;
    u16(YSpeed) = 0;
    u16(YSpeedFrac) = 0;
    set_move_flags((move_flags() & ~Move::Recovered) | Move::Hurt);
}

void Enemy::let_go() const {
    if (!u16(off_action)) return;                           // it carries nothing
    if (!has(Move::Dropped)) drop_carried();
    u16(off_move) = uint16_t(u16(off_move) & kLetGoKeep);
    // Face the way it was walking: +$08 up .. +$0E right, by the direction bits of the animation.
    u16(AnimNumber) = uint16_t(kCarrierAnimBase + (u16(AnimNumber) & 0x0006));
}

bool Enemy::drops_carried() const { return u16(off_action) && !has(Move::Dropped); }

bool Enemy::drop_carried() const { return release_carried(u16(off_heading), rom::carried_tile_table()); }

bool Enemy::release_carried(uint16_t heading, uint32_t tiles) const {
    auto dropped = Object::allocate();
    if (!dropped) return false;
    dropped->clear();
    set_move_flags(move_flags() | Move::Dropped);
    dropped->u16(State) = kLiveState;
    dropped->u16(Flags) = kDroppedFlags;
    dropped->u16(X) = u16(X);
    dropped->u16(Y) = uint16_t(uint16_t(u16(Y) - kRowHeight) & wram::u16(kCoordinateMask));
    copy_tiles(*dropped, heading, tiles);
    dropped->u16(kNormalPalette) = u16(kNormalPalette);
    dropped->u16(kPalette) = u16(kNormalPalette);
    dropped->u16(Kind) = kDroppedKind;
    dropped->u16(kFrameCount) = u16(kFrameCount);
    dropped->u16(AnimNumber) = kDroppedAnim;
    dropped->u16(kDroppedStart) = 1;
    for (uint16_t i = 0; i < 3; i++) dropped->u8(AiRoutine + i) = u8(AiRoutine + i);
    return true;
}

void Enemy::copy_carried_tiles(const Object &dropped) const {
    copy_tiles(dropped, u16(off_heading), rom::carried_tile_table());
}

void Enemy::copy_tiles(const Object &released, uint16_t heading, uint32_t tiles) const {
    released.u16(off_heading) = heading;
    released.u16(kCarriedWord) = u16(kCarriedWord);
    uint16_t row = uint16_t(heading << 2);
    for (uint16_t i = 0; i < 3; i++) {
        uint8_t b = wram::rom8(tiles + row + i);
        wram::u8(kDropTiles + 2 * i) = b;
        released.u8(kCarriedTiles + i) = b;
    }
}

void Enemy::recover() const {
    u16(off_action) = 0;
    u16(AnimNumber) = u16(kSavedAnim);
    u16(AnimFlags) = uint16_t(u16(AnimFlags) & kHurtKeep);
    u16(kPalette) = u16(kNormalPalette);
    u16(kFrameCount) = u16(kFrameCountStart);
    u16(Flags) = uint16_t(u16(Flags) & ~kFlashing);
    set_move_flags(move_flags() | Move::Recovered);
}

void Enemy::start_dying() const {
    u16(AnimFlags) = uint16_t(u16(AnimFlags) | uint16_t(AnimFlag::Dying));
    u16(Flags) = uint16_t(u16(Flags) | kFlashing);
    u8(kFlashTime) = 0xFF;
}

TimerResult Enemy::timer_done(std::optional<sound::Command> *burst) const {
    if (u16(Timer) != 0x0FFF) return TimerResult::Running;
    uint16_t f = u16(AnimFlags);
    if (f & uint16_t(AnimFlag::Gone)) {
        die();
        return TimerResult::Died;
    }
    if (f & uint16_t(AnimFlag::Bursting)) {
        uint16_t kind = u16(Kind);
        if (kind == uint16_t(EnemyType::ExtraLife)) {
            die();
            return TimerResult::Died;
        }
        if ((kind == uint16_t(EnemyType::Shooter) || kind == uint16_t(EnemyType::Teleporter)) &&
            (u16(kMountFlag) & 0x8000)) {
            die();
            return TimerResult::Died;
        }
        start_death_animation();
        return TimerResult::DeathAnimation;
    }
    if (f & uint16_t(AnimFlag::Dying)) {
        auto queued = end_dying();
        if (burst) *burst = queued;
        return TimerResult::DyingOver;
    }
    recover();
    return TimerResult::Recovered;
}

void Enemy::die() const {
    u16(off_action) = 0;
    u16(AnimNumber) = kDeadAnim;
    u16(AnimFlags) = uint16_t(u16(AnimFlags) & 0xFFF0);
    u16(Flags) = uint16_t(u16(Flags) & ~kFlashing);
    u16(kPalette) = u16(kNormalPalette);
    u16(kFrameCount) = u16(kFrameCountStart);
    u16(Flags) = uint16_t(u16(Flags) | kContactless);
    u16(Y) = 0;
    uint16_t kind = u16(Kind);
    if (kind == uint16_t(EnemyType::Shooter) || kind == uint16_t(EnemyType::Teleporter)) {
        wram::tile(u16(Cell)) = wram::cell_item(u16(Cell));       // the floor it stood on comes back
    } else {
        wram::u16(wram::addr::ScoreHundreds) =
            uint16_t(wram::u16(wram::addr::ScoreHundreds) + rom::enemy_score(u16(off_kind)));
    }
}

void Enemy::start_death_animation() const {
    u16(off_action) = kLastAction;
    u16(AnimFlags) = uint16_t((u16(AnimFlags) & ~uint16_t(AnimFlag::Restart)) | uint16_t(AnimFlag::Gone));
    u16(kFrameCount) = 0;
    u16(AnimNumber) = rom::enemy_death_anim(u16(off_kind));
}

std::optional<sound::Command> Enemy::end_dying() const {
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
        return std::nullopt;
    }
    u16(off_action) = kLastAction;
    uint16_t index = uint16_t((u8(kKindIndex) << 1) & 0xFF);
    u16(AnimNumber) = index;
    uint16_t word = rom::enemy_death_sound(index);
    sound::Command cmd{uint8_t(word), uint8_t(word >> 8), 0, 0};
    sound::Queue::push(cmd);
    u16(AnimFlags) = uint16_t((u16(AnimFlags) & ~uint16_t(AnimFlag::Restart)) | uint16_t(AnimFlag::Bursting));
    u16(kFrameCount) = 0;
    u16(Flags) = uint16_t(u16(Flags) & ~kFlashing);
    u16(kPalette) = kBurstPalette;
    return cmd;
}

void Enemy::common_tick() const {
    if (u16(AnimFlags) & uint16_t(AnimFlag::Hurt)) timer_done();
    move();
    drift();
    flash();
    update_tile();
}

}  // namespace enemy

// ---------------------------------------------------------------------------------------------
// The dispatch, the cell notes, the contact with the players and the update loop.
namespace enemy {
namespace {
constexpr uint16_t kHiddenFlag = 0x0040;          // Flags: hidden: no cell, no contact
constexpr uint16_t kHiddenOrFlashing = 0x0060;
constexpr uint16_t kDormantFlag = 0x8000;         // Flags: off screen, asleep
constexpr uint16_t kIsEnemy = 0x0080;             // Kind: bit 7 set = an enemy type
constexpr uint16_t kIsGadget = 0x0040;            // Kind: ... and bit 6 set = a gadget that never hurts
constexpr uint16_t kHarmlessByte = 0x41;          // byte: bit 7 = its record says it hurts nobody
constexpr uint8_t kHarmlessBit = 0x80;
constexpr uint16_t kRiderArmed = 0x0100;          // the Rider's +$D0 bit 8: it can hurt
constexpr uint16_t kRiderState = 0xD0;
constexpr uint16_t kMountHidden = 0x4000;         // +$BE bit 14: ... a Teleporter that is away
constexpr uint16_t kHeartsEndless = 0x80;
constexpr uint8_t kPlayerFlashTime = 0xC0;
constexpr uint16_t kBlackAnimating = 0x0002;      // AnimFlags: dying

constexpr uint16_t kListPosition = 0x1C;          // the update loop's position in the list (read by the types)
constexpr uint32_t kStageProgress = 0x7E5E40;     // stage x-7: bit 15 set once the cutscene lock is over
constexpr uint32_t kDispatchGuard = 0x7E5D82;     // bit 15 is cleared before every type routine
constexpr uint32_t kScreenBrightness = 0x30;      // INIDISP shadow
constexpr uint8_t kFullBrightness = 0x0F;
constexpr uint8_t kWorld5Brightness = 0x07;       // world 5's enemies act from here on
constexpr uint16_t kWorld5 = 0x50;
constexpr uint16_t kWorldMask = 0xF0;
constexpr uint16_t kFrozenStageMask = 0x0F;
constexpr uint16_t kFrozenStage = 6;              // the stage code's low nibble in stage x-7
constexpr uint16_t kTypeMask = 0x3F;
constexpr uint16_t kPlayer1 = 0x8000;             // the first player's object
constexpr uint16_t kRowStep = 2;                  // the cell offset of one column to the right
constexpr uint16_t kColumnStep = 0x80;            // ... and of one row down
constexpr uint16_t kSolidTile = 0x0080;           // a tile with this bit set blocks the sight
constexpr uint16_t kBombTile = 0x43;
constexpr uint16_t kChase = 0xD0;                // a chaser's state: the aim in the low nibble
constexpr uint16_t kAimCopy = 0xCE;               // the aim a leg was started with
constexpr uint16_t kAimMask = 0x000F;
constexpr uint16_t kHorizontalAim = 0x0003;       // the Right and Left bits
constexpr uint16_t kVerticalAim = 0x000C;         // the Down and Up bits
constexpr uint16_t kDefaultAim = 0x000A;          // up and left
constexpr uint16_t kBand = 0x01F8;                // positions compare in 8-pixel bands
// The chaser's state word (+$D0): the aim in the low nibble and the progress of its leg.
constexpr uint16_t kLegStarted = 0x0020;
constexpr uint16_t kStepDone = 0x0040;            // the step towards the target cell is finished
constexpr uint16_t kDetouring = 0x4000;           // a detour has been started
constexpr uint16_t kDetourDue = 0x8000;           // the leg is over: detour
constexpr uint16_t kDetourOver = 0x1FDF;          // what stays of the state when a detour is over
constexpr uint16_t kRowSide = 0xDC;               // detour side along the row (0: right, 1: left)
constexpr uint16_t kColumnSide = 0xDE;            // ... and along the column (0: down, 1: up)
constexpr uint16_t kDetourLegs = 0xCC;            // legs a detour may still go
constexpr uint16_t kFirstDetourLegs = 3;
constexpr uint32_t kRandomRow = 0x000402;         // the random words the detour sides come from
constexpr uint32_t kRandomColumn = 0x000400;
constexpr uint16_t kChasing = 0x0080;             // +$D0 bit 7: it chases (for good)
constexpr uint16_t kFacing = 0xDA;                // the heading whose animation it shows
constexpr uint16_t kHurtChaseSpeed = 1;           // $82 chases at 1 px a frame
// The stage's sight words: the range of a look and (bit 15) whether it goes through walls; the
// looks that set them leave them there.
constexpr uint32_t kSightRangeWord = 0x7E5D96;
constexpr uint32_t kSightFlagsWord = 0x7E5D98;
constexpr uint16_t kXRayRange = 8;
constexpr uint16_t kSightThroughWalls = 0x8000;
// The blasters.
constexpr uint16_t kStepDoneAndChasing = 0x00C0;  // +$D0: a blaster chases from its first move on
constexpr uint16_t kAttackCount = 0xBE;           // frames counted towards the next attack
constexpr uint16_t kBlastCountdown = 0xBC;        // frames the blast still holds it (nothing sets it)
constexpr uint16_t kGfxCell = 0xAA;               // the graphics index of its cell
constexpr uint16_t kTypeStateFirst = 0xC0;        // +$C0-$DF: the type's state, cleared by reset_ai
constexpr uint16_t kTypeStateEnd = 0xE0;
constexpr uint16_t kWalkAnim = 0x0C;
constexpr uint16_t kCrouchAnim = 0x12;
constexpr uint16_t kRestAnim = 0x16;
constexpr uint16_t kAnimOver = 0x0FFF;            // +$0C: the animation has run out
constexpr uint16_t kNoBlastTile = 0x0040;         // standing on such a tile, a blaster does not attack
constexpr uint16_t kQuickPeriod = 0x0140;         // $88: 320 frames between attacks
constexpr uint16_t kPeriod = 0x01C0;              // $89: 448 frames
constexpr uint16_t kBlastFuse = 1;                // the blast goes off at once
constexpr uint16_t kBlastOwner = 1;
constexpr uint16_t kShortRange = 3, kFullRange = 9;   // flame reach before world 4 / from world 4 on
constexpr uint16_t kFullRangeWorld = 0x40;
constexpr uint16_t kBlastAttr = 4;                // the bomb's sprite attribute word
// $93.
constexpr uint16_t kHitsTaken = 0xBE;             // the hits it got over (it speeds up after three)
constexpr uint16_t kSpeedUps = 3;
constexpr uint16_t kFirstSpeedUp = 1, kNextSpeedUp = 2;   // what it notes in its action word
constexpr uint16_t kHalfPixel = 0x8000;
// $8C.
constexpr uint32_t kPullClaim = 0x7E5D9A;         // bit 15: a puller holds the player ...
constexpr uint32_t kPullOwner = 0x7E5D9C;         // ... this one (its record)
constexpr uint16_t kHeld = 0x8000;
constexpr uint16_t kPullCount = 0xEC;             // counts up to kPullRest before it looks
constexpr uint16_t kPullRest = 0x40;
constexpr uint16_t kPullFrames = 0xBE;            // how long it has held the player ...
constexpr uint16_t kPullLimit = 0x140;            // ... and at most
constexpr uint16_t kPullRange = 4;
constexpr uint16_t kPullAnim = 0x12;
constexpr Move kHoldBits = Move(0x000F);          // what letting go clears of the move flags
// $8A / $97.
constexpr uint32_t kSwitchState = 0x7E5AAC;       // the switch panel: bit 0 which way, $FFFF none
constexpr uint16_t kNotedSwitch = 0xBE;           // the state it last noted
constexpr uint16_t kNoSwitch = 0xFFFF;
constexpr uint16_t kChaserSpeed = 1, kChaserSpeedFrac = 0x4000;   // 1.25 px a frame
constexpr uint16_t kWalkerSpeed = 0, kWalkerSpeedFrac = 0x8000;   // 0.5
constexpr uint16_t kSwitchPalette = 0x90, kChaserPalette = 0x93, kWalkerPalette = 0x96;   // 3 bytes each
constexpr uint16_t kOffAimTarget = 0x4C;
// $86.
constexpr uint16_t kWarmCount = 0xBC;             // counts its first frames ...
constexpr uint16_t kWarmFrames = 0x40;            // ... up to 64
constexpr uint16_t kDashedCells = 0xBE;           // the cells of the dash so far ...
constexpr uint16_t kDashCells = 4;                // ... at most
constexpr uint16_t kDashRest = 0x80;              // frames it rests after a dash
constexpr uint16_t kDashRestAnim = 0x12;
constexpr uint16_t kDashSightRange = 8;
// $8B.
constexpr uint16_t kLurkRest = 0x500;             // frames it rests where a move stopped
constexpr uint16_t kLurkCrouchAt = 0x20;          // ... crouching for the last of them
constexpr uint16_t kLurkCrouchAnim = 0x16;
constexpr uint16_t kLurkRestAnim = 0x12;
// $87.
constexpr uint16_t kMovesCounted = 0xBE;          // the moves it started since the last block ...
constexpr uint16_t kMovesPerBlock = 3;            // ... a block every third
constexpr uint16_t kLaidBlockGfx = 0x0C02;        // the graphics word of the soft block
// $8E: the tiles that stop it.
constexpr uint16_t kPasserWallA = 0xC5, kPasserWallB = 0xC6;
// The jump pads; the player's fields they set.
constexpr uint16_t kPadFlying = 0x8000;           // +$C0: it threw the player
constexpr uint16_t kPadHolding = 0x0001;          // +$C0: it holds the player
constexpr uint16_t kRiding = 0x4000;              // +$C0 of what caught the player
constexpr uint16_t kPadLanding = 0xC2;            // the landing cell (flying) / the hold count
constexpr uint16_t kPadHold = 0x24;               // frames it holds the player
constexpr uint16_t kPadSpringAnim = 2;
constexpr uint16_t kCatchReach = 8;               // pixels each way
constexpr uint16_t kPlayerBusy = 0x0803;          // the player's status: what stops a catch
constexpr uint16_t kPlayerThrown = 0x0801;        // ... set while it is held and thrown
constexpr uint16_t kRidingFlag = 0x8000;          // the player's mount word: it rides an object
constexpr uint16_t kCaughtAnim = 8, kThrownAnim = 4;
constexpr uint16_t kThrownSprite = 2;
constexpr uint16_t kFrozenCtrl = 0x3000, kCtrlKeep = 0x3FFF;   // the player's control word
constexpr uint16_t kAnimTimerOver = 0x0FFF;
constexpr uint16_t kThrowCells = 0x10, kThrowCellsLeft = 0xFFF0;   // 8 cells right / left
constexpr uint16_t kFacingRight = 2, kFacingLeft = 4;
constexpr uint16_t kStateLowByte = 0x00FF;
// The player's fields (beyond player::off): the motion words of each axis.
constexpr uint16_t kPXFrac = 0x12, kPXSpeed = 0x14, kPXSpeedFrac = 0x16, kPXAccel = 0x24, kPXAccelFrac = 0x26;
constexpr uint16_t kPYFrac = 0x1A, kPYSpeed = 0x1C, kPYSpeedFrac = 0x1E, kPYAccel = 0x2C, kPYAccelFrac = 0x2E;
constexpr uint16_t kPMountedOn = 0xC2;            // the player's side word after a landing
constexpr uint16_t kSetOffCount = 0xBE;           // cleared when it sets off (nothing reads it)
bool stops_passer_target(uint16_t tile) {        // (the target cell of a move)
    return tile == tile::BombTicking || tile == kPasserWallB || tile == kPasserWallA;
}
bool stops_passer(uint16_t tile) {               // (a cell it is to go into)
    return tile == kPasserWallB || tile == kPasserWallA || tile == tile::BombTicking || tile == tile::Flame;
}
// The player's slide along x (+$20 / +$22) and y (+$30 / +$32): a pull holds the step word of
// its axis at kSlideHold; the pad direction it is pushed in goes to player::off::Wanted.
constexpr uint16_t kSlideX = 0x20, kSlideXStep = 0x22, kSlideY = 0x30, kSlideYStep = 0x32;
constexpr uint16_t kSlideHold = 0x8FFF;
constexpr uint16_t kPadRight = 0x0100, kPadLeft = 0x0200, kPadDown = 0x0400, kPadUp = 0x0800;
// The pad direction that pulls a player seen `towards` (heading bits) back to the puller.
constexpr uint16_t pull_pad(uint16_t towards) {
    return towards & uint16_t(Heading::Right) ? kPadLeft
         : towards & uint16_t(Heading::Left)  ? kPadRight
         : towards & uint16_t(Heading::Down)  ? kPadUp
                                              : kPadDown;
}
}  // namespace

Enemy::Noting Enemy::note_cells() const {
    uint16_t index = kFirstEnemyEntry;
    while (wram::u16(wram::addr::ObjectList + index) != kListEnd && wram::u16(wram::addr::ObjectList + index) != ptr())
        index += 2;
    if (wram::u16(wram::addr::ObjectList + index) == kListEnd) return {Noted::NotListed, index};
    Noted how = Noted::Visible;
    uint16_t kind = u16(Kind);
    if (u16(Flags) & kHiddenFlag) how = Noted::Hidden;
    else if ((kind == uint16_t(EnemyType::Shooter) || kind == uint16_t(EnemyType::Teleporter)) &&
             (u16(kMountFlag) & kMountHidden))
        how = Noted::HiddenMount;
    bool hidden = how != Noted::Visible;
    wram::u16(wram::addr::ObjectTargetCells + index) = hidden ? 0 : uint16_t(u16(off_target));
    wram::u16(wram::addr::ObjectCells + index) = hidden ? 0 : uint16_t(u16(Cell));
    return {how, index};
}

Enemy::HarmlessScan Enemy::scan_harmless_types() const {
    uint16_t type = u16(Kind) & 0x7F;
    for (uint16_t position = 0;; position += 2) {
        uint16_t entry = rom::enemy_never_hurts(position);
        if ((entry & 0x8000) || entry == type) return {entry == type, position, entry};
    }
}

std::optional<Skip> Enemy::skipped_for(uint16_t cell) const {
    if (u16(Flags) & kHiddenOrFlashing) return Skip::Hidden;
    if (scan_harmless_types().harmless) return Skip::NeverHurts;
    uint16_t kind = u16(Kind);
    if (kind == uint16_t(EnemyType::Rider)) {
        if (!(u16(kRiderState) & kRiderArmed)) return Skip::NotArmed;
    } else if (kind == uint16_t(EnemyType::Teleporter) || kind == uint16_t(EnemyType::Shooter)) {
        if (u16(kMountFlag) & kMountTurned) return Skip::Turned;
    }
    if (!(kind & kIsEnemy) || (kind & kIsGadget)) return Skip::NotAnEnemy;
    if (u8(kHarmlessByte) & kHarmlessBit) return Skip::Harmless;
    if (u16(Flags) & kDormantFlag) return Skip::Sleeping;
    if (u16(Cell) != cell) return Skip::OtherCell;
    if (u16(AnimFlags) & kBlackAnimating) return Skip::Dying;
    return std::nullopt;
}

CellOccupant Enemy::on_cell(uint16_t cell) {
    CellOccupant result{std::nullopt, 0, std::nullopt};
    for (uint16_t index = 0;; index += 2) {
        result.index = index;
        uint16_t p = wram::u16(wram::addr::ObjectList + index);
        if (p == kListEnd) return result;
        Enemy e(p);
        result.last_skip = e.skipped_for(cell);
        if (!result.last_skip) {
            result.enemy = e;
            return result;
        }
    }
}

Touch Enemy::touch_player(const player::Player &p) {
    using namespace player;
    uint16_t mode = p.u16(off::Mode);
    if ((mode & mode::Absent) || (p.u16(off::State) & state::Offstage) || (mode & mode::Untouchable) ||
        (p.u16(off::Flags) & flag::Flashing))
        return Touch::Ignored;
    wram::u16(wram::addr::HazardKind) = 0;
    if (!on_cell(p.u16(off::Cell)).enemy) return Touch::Clear;
    if (p.u16(off::Mount) & 0x8000) {
        p.lose_mount();
        return Touch::Dismounted;
    }
    uint8_t hearts = p.u8(off::Hearts);
    if (hearts == 0) {
        p.die();
        return Touch::Killed;
    }
    if (hearts < kHeartsEndless) p.u8(off::Hearts) = uint8_t(hearts - 1);
    p.u16(off::Flags) = p.u16(off::Flags) | flag::Flashing;
    p.u8(off::FlashTimer) = kPlayerFlashTime;
    return Touch::Hurt;
}

bool Enemy::awake_screen() {
    uint8_t brightness = wram::u8(kScreenBrightness) & kFullBrightness;
    if ((wram::u16(wram::addr::CurrentStage) & kWorldMask) == kWorld5) return brightness >= kWorld5Brightness;
    return brightness == kFullBrightness;
}

uint32_t Enemy::ai_routine(uint16_t *table_offset) const {
    uint16_t type = u16(Kind) & kTypeMask;
    uint16_t offset = uint16_t(type * 3);
    if (table_offset) *table_offset = offset;
    return wram::rom24(rom::kEnemyRoutineTable + offset);
}

std::optional<TypeRun> Enemy::dispatch() const {
    if (!awake_screen()) return std::nullopt;
    wram::u16(kDispatchGuard) = wram::u16(kDispatchGuard) & 0x7FFF;
    Routine routine = Routine(ai_routine());
    switch (routine) {
    case Routine::Generic: return TypeRun{Routine::Generic, update_generic()};
    case Routine::XRayChaser: return TypeRun{Routine::XRayChaser, update_xray_chaser()};
    case Routine::HurtChaser: return TypeRun{Routine::HurtChaser, update_hurt_chaser()};
    case Routine::QuickBlaster: return TypeRun{Routine::QuickBlaster, update_blaster(BlastKind::Plain)};
    case Routine::Blaster: return TypeRun{Routine::Blaster, update_blaster(BlastKind::Piercing)};
    case Routine::QuickeningChaser: return TypeRun{Routine::QuickeningChaser, update_quickening_chaser()};
    case Routine::Puller: return TypeRun{Routine::Puller, update_puller()};
    case Routine::EvenSwitchChaser:
        return TypeRun{Routine::EvenSwitchChaser, update_switch_chaser(SwitchParity::Even)};
    case Routine::OddSwitchChaser:
        return TypeRun{Routine::OddSwitchChaser, update_switch_chaser(SwitchParity::Odd)};
    case Routine::Dasher: return TypeRun{Routine::Dasher, update_dasher()};
    case Routine::Lurker: return TypeRun{Routine::Lurker, update_lurker()};
    case Routine::BlockLayer: return TypeRun{Routine::BlockLayer, update_block_layer()};
    case Routine::BlockPasser: return TypeRun{Routine::BlockPasser, update_block_passer()};
    case Routine::JumpPad: return TypeRun{Routine::JumpPad, update_jump_pad()};
    case Routine::Lunger: return TypeRun{Routine::Lunger, update_lunger()};
    case Routine::Charger: return TypeRun{Routine::Charger, update_charger()};
    case Routine::Exit: return TypeRun{Routine::Exit, update_exit()};
    case Routine::Shot: return TypeRun{Routine::Shot, update_shot()};
    case Routine::Lifter: return TypeRun{Routine::Lifter, update_mini_boss(MiniBoss::Lifter)};
    case Routine::Juggler: return TypeRun{Routine::Juggler, update_mini_boss(MiniBoss::Juggler)};
    default: break;
    }
    if (update_plain(routine)) return TypeRun{routine, PlainTick{}};
    return std::nullopt;                                    // (no other routine is in the table)
}

bool Enemy::update_plain(Routine routine) const {
    switch (routine) {
    case Routine::ExtraLife: update_extra_life(); return true;
    case Routine::BombEater: update_bomb_eater(); return true;
    case Routine::Igniter: update_igniter(); return true;
    case Routine::Shooter: update_shooter(); return true;
    case Routine::Teleporter: update_teleporter(); return true;
    case Routine::Rider: update_rider(); return true;
    case Routine::Cart: update_cart(); return true;
    case Routine::Shuttle: update_shuttle(); return true;
    case Routine::TrackBlock: update_track_block(); return true;
    case Routine::LiftOff: update_lift_off(); return true;
    case Routine::Furnace: update_furnace(); return true;
    case Routine::PushBlock: update_push_block(); return true;
    case Routine::SpatBomb: update_spat_bomb(); return true;
    case Routine::PulledBomb: update_pulled_bomb(); return true;
    case Routine::KickedBomb: update_kicked_bomb(); return true;
    case Routine::WalkingBomb: update_walking_bomb(); return true;
    case Routine::ThrownBomb: update_thrown_bomb(); return true;
    case Routine::SunSpawner: BossEngine::start(BossEngine::Kind::Sun, base()); return true;
    case Routine::DropperSpawner: BossEngine::start(BossEngine::Kind::Dropper, base()); return true;
    case Routine::BouncerSpawner: BossEngine::start(BossEngine::Kind::Bouncer, base()); return true;
    case Routine::RobotSpawner: BossEngine::start(BossEngine::Kind::Robot, base()); return true;
    case Routine::FinalSpawner: BossEngine::start(BossEngine::Kind::Final, base()); return true;
    default: return false;
    }
}

LineOfSight Enemy::look_along(Axis axis, Note note, uint16_t range, bool through_walls) const {
    const uint16_t cell0 = u16(Cell);
    const uint16_t player_cell = Object(kPlayer1).u16(Cell);
    const bool back = player_cell < cell0;
    const uint16_t one = axis == Axis::Row ? kRowStep : kColumnStep;
    LineOfSight line{LineEnd::OutOfRange, std::nullopt, back ? uint16_t(-one) : one, cell0, range, 0};
    if (note == Note::Heading)
        line.heading = axis == Axis::Row ? (back ? Heading::Left : Heading::Right)
                                         : (back ? Heading::Up : Heading::Down);
    for (;;) {
        line.cell = uint16_t(line.cell + line.step);
        if (line.cell == player_cell) {
            if (note == Note::Target) u16(off_target) = uint16_t(cell0 + line.step);
            line.end = LineEnd::Reached;
            return line;
        }
        if (!through_walls) {
            line.tile = wram::tile(line.cell);
            if (line.tile & kSolidTile) { line.end = LineEnd::Wall; return line; }
            if (line.tile == kBombTile) { line.end = LineEnd::Bomb; return line; }
        }
        if (--line.left == 0) return line;
    }
}

Sighting Enemy::look_for_player(uint16_t range, bool through_walls, Note note) const {
    Object player(kPlayer1);
    Sighting seen{false, false, 0, 0, {LineEnd::OutOfRange, std::nullopt, 0, 0, 0, 0}};
    seen.band = player.u16(Y) & kBand;
    seen.own_band = u16(Y) & kBand;
    if (seen.band == seen.own_band) {
        seen.aligned_row = true;
        seen.line = look_along(Axis::Row, note, range, through_walls);
        return seen;
    }
    seen.band = player.u16(X) & kBand;
    seen.own_band = u16(X) & kBand;
    if (seen.band != seen.own_band) return seen;
    seen.aligned_column = true;
    seen.line = look_along(Axis::Column, note, range, through_walls);
    return seen;
}

void Enemy::aim_at_player() const {
    Object player(kPlayer1);
    uint16_t aim = u16(kChase) & ~kAimMask;
    uint16_t mine = u16(X) & kBand, theirs = player.u16(X) & kBand;
    if (theirs != mine) aim |= theirs >= mine ? uint16_t(Heading::Right) : uint16_t(Heading::Left);
    mine = u16(Y) & kBand;
    theirs = player.u16(Y) & kBand;
    if (theirs != mine) aim |= theirs >= mine ? uint16_t(Heading::Down) : uint16_t(Heading::Up);
    u16(kChase) = aim;
}

Enemy::LegStart Enemy::start_leg() const {
    uint16_t aim = u16(kChase) & kAimMask;
    if (aim == 0) {                                          // on top of the player: up and left
        u16(kChase) = uint16_t(u16(kChase) | kDefaultAim);
        u16(kAimCopy) = kDefaultAim;
        aim = kDefaultAim;
    }
    if (!(aim & kVerticalAim)) {
        start_leg_horizontal();
        return {Leg::Horizontal, std::nullopt};
    }
    if (!(u16(kChase) & kHorizontalAim)) {
        start_leg_vertical();
        return {Leg::Vertical, std::nullopt};
    }
    Object player(kPlayer1);
    // (the original takes the absolute value of the 16-bit difference as a signed number)
    auto distance = [](uint16_t a, uint16_t b) {
        uint16_t d = uint16_t(a - b);
        return (d & 0x8000) ? uint16_t(-d) : d;
    };
    uint16_t dy = distance(u16(Y), player.u16(Y)), dx = distance(u16(X), player.u16(X));
    if (dx < dy) start_leg_vertical(); else start_leg_horizontal();
    return {dx < dy ? Leg::Vertical : Leg::Horizontal, dy};
}

void Enemy::start_leg_horizontal() const {
    stop_y();
    stop_x();
    clear_fractions();
    u16(XSpeed) = u16(off_speed);
    u16(XSpeedFrac) = u16(off_speed_frac);
    u16(State) = u16(State) & ~(RunsLeft | RunsUp);
    uint16_t step = kRowStep;
    if (u16(kChase) & uint16_t(Heading::Left)) {
        u16(State) = u16(State) | RunsLeft;
        step = uint16_t(-kRowStep);
    }
    u16(off_step) = step;
    u16(off_target) = uint16_t(step + u16(Cell));
    u16(off_heading) = u16(kChase) & (uint16_t(Heading::Right) | uint16_t(Heading::Left));
}

void Enemy::start_leg_vertical() const {
    stop_y();
    stop_x();
    clear_fractions();
    u16(YSpeed) = u16(off_speed);
    u16(YSpeedFrac) = u16(off_speed_frac);
    u16(State) = u16(State) & ~(RunsLeft | RunsUp);
    uint16_t step = kColumnStep;
    if (u16(kChase) & uint16_t(Heading::Up)) {
        u16(State) = u16(State) | RunsUp;
        step = uint16_t(-kColumnStep);
    }
    u16(off_step) = step;
    u16(off_target) = uint16_t(step + u16(Cell));
    u16(off_heading) = u16(kChase) & kVerticalAim;
}

uint16_t Enemy::side_step(Axis axis) const {
    return axis == Axis::Row ? (u16(kRowSide) ? uint16_t(-kRowStep) : kRowStep)
                             : (u16(kColumnSide) ? uint16_t(-kColumnStep) : kColumnStep);
}

void Enemy::choose_detour_sides() const {
    uint16_t heading = u16(off_heading);
    if (moves_horizontally()) {
        u16(kRowSide) = heading & uint16_t(Heading::Right) ? 1 : 0;
        u16(kColumnSide) = wram::u16(kRandomColumn) & 1;
    } else {
        u16(kColumnSide) = heading & uint16_t(Heading::Down) ? 1 : 0;
        u16(kRowSide) = wram::u16(kRandomRow) & 1;
    }
}

void Enemy::turn_to(Axis axis) const {
    uint16_t step = side_step(axis);
    bool back = step & 0x8000;
    Heading heading = axis == Axis::Row ? (back ? Heading::Left : Heading::Right)
                                        : (back ? Heading::Up : Heading::Down);
    u16(off_heading) = uint16_t(heading);
    u16(off_step) = step;
    u16(off_target) = uint16_t(u16(Cell) + step);
    set_velocity();
}

namespace {
bool blocked_tile(uint16_t tile) { return tile == tile::BombTicking || (tile & tile::Solid); }
}

DetourTurn Enemy::detour_turn() const {
    // A walker on the row tries the column first, one on the column the row.
    Axis first = moves_horizontally() ? Axis::Column : Axis::Row;
    Axis second = first == Axis::Row ? Axis::Column : Axis::Row;
    DetourTurn turn{false, false, 0};
    for (Axis axis : {first, second}) {
        uint16_t step = side_step(axis);
        turn.probe = uint16_t(u16(Cell) + step);
        if (blocked_tile(wram::tile(turn.probe))) continue;
        if (u16(off_step) != step) {
            stop_at_cell_centre();
            turn_to(axis);
            turn.turned = true;
        }
        return turn;
    }
    turn.blocked = true;
    return turn;
}

void Enemy::first_detour_move() const {
    // Aside along the other axis when that side is free, else along its own.
    Axis other = moves_horizontally() ? Axis::Column : Axis::Row;
    Axis own = other == Axis::Row ? Axis::Column : Axis::Row;
    bool free = !blocked_tile(wram::tile(uint16_t(u16(Cell) + side_step(other))));
    turn_to(free ? other : own);
}

void Enemy::start_detour() const {
    u16(kChase) |= kDetouring;
    choose_detour_sides();
    first_detour_move();
    u16(kDetourLegs) = kFirstDetourLegs;
}

DetourStep Enemy::detour_step() const {
    DetourStep step{reach(), std::nullopt, false, std::nullopt, true};
    if (step.reach == Reach::NotThere || step.reach == Reach::NotCentred) {
        step.over = false;
        return step;
    }
    if (step.reach == Reach::Centred) {
        step.turn = detour_turn();
        if (!step.turn->blocked) {
            uint16_t legs = u16(kDetourLegs);
            if (legs <= 1) {
                step.out_of_legs = true;
            } else {
                u16(kDetourLegs) = uint16_t(legs - 1);
                step.cont = try_continue();
                if (*step.cont) {
                    step.over = false;
                    return step;
                }
            }
        }
    }
    stop_at_cell_centre();
    return step;
}

DetourStep Enemy::detour() const {
    if (!(u16(kChase) & kDetouring)) start_detour();
    DetourStep step = detour_step();
    if (step.over) u16(kChase) &= kDetourOver;
    return step;
}

ChaseLeg Enemy::chase_leg() const {
    ChaseLeg leg{reach(), std::nullopt, false, true};
    if (leg.reach == Reach::NotThere || leg.reach == Reach::NotCentred) {
        leg.stopped = false;
        return leg;
    }
    if (leg.reach == Reach::Centred) {
        leg.cont = try_continue();
        if (*leg.cont) {
            aim_at_player();
            leg.aim_changed = (u16(kChase) & kAimMask) != u16(kAimCopy);
            if (!leg.aim_changed) {
                leg.stopped = false;
                return leg;
            }
        }
    }
    u16(off_wait) = 0;
    stop_at_cell_centre();
    u16(kChase) |= kDetourDue;
    return leg;
}

ChaseTick Enemy::chase_update() const {
    ChaseTick tick{};
    if (!(u16(kChase) & kStepDone)) {
        if (finish_step(&tick.finished) == StepResult::Walking) {
            set_velocity();
            tick.last = ChaseTick::Last::Velocity;
            return tick;
        }
        u16(kChase) |= kStepDone;
    }
    if (u16(kChase) & kDetourDue) {
        tick.detour = detour();
        tick.last = ChaseTick::Last::Detour;
        return tick;
    }
    if (!(u16(kChase) & kLegStarted)) {
        u16(kChase) |= kLegStarted;
        aim_at_player();
        u16(kAimCopy) = u16(kChase) & kAimMask;
        start_leg();
    }
    tick.leg = chase_leg();
    tick.last = ChaseTick::Last::Leg;
    return tick;
}

bool Enemy::chasing() const { return u16(kChase) & kChasing; }

Sighting Enemy::look_through_walls() const {
    wram::u16(kSightRangeWord) = kXRayRange;
    wram::u16(kSightFlagsWord) = kSightThroughWalls;
    return look_for_player(kXRayRange, true);
}

bool Enemy::face_heading(const HeadingAnims &anims, Action action) const {
    uint16_t heading = u16(off_heading);
    if (heading == u16(kFacing)) return false;
    u16(kFacing) = heading;
    u16(AnimFlags) = u16(AnimFlags) & ~uint16_t(AnimFlag::Restart);
    if (action == Action::Restart) u16(off_action) = 0;
    u16(AnimNumber) = heads(Heading::Right) ? anims.right
                    : heads(Heading::Left)  ? anims.left
                    : heads(Heading::Down)  ? anims.down
                                            : anims.up;
    return true;
}

ChaserTick Enemy::update_xray_chaser() const {
    ChaserTick tick{};
    tick.head = flame_and_tick();
    tick.resume = resume_after_hurt();
    if (tick.resume == Resume::Frozen) return tick;
    if (chasing()) {
        tick.chasing = true;
        tick.chase = chase_update();
        return tick;
    }
    tick.sighting = look_through_walls();
    if (tick.sighting->in_sight()) {
        u16(kChase) = u16(kChase) | kChasing;
        tick.spotted = true;
    }
    tick.walk = walk();
    return tick;
}

ChaserTick Enemy::update_hurt_chaser() const {
    ChaserTick tick{};
    tick.head = flame_and_tick();
    tick.resume = hurt_check();
    if (tick.resume == Resume::Frozen) return tick;
    if (tick.resume == Resume::Resumed) {                  // got over the hit: a chaser from now on
        forget_hurt();
        u16(kChase) = u16(kChase) | kChasing;
        u16(off_speed) = kHurtChaseSpeed;
        u16(off_speed_frac) = 0;
        start_move();
    }
    if (chasing()) {
        tick.chasing = true;
        face_heading(kHurtChaseAnims);
        tick.chase = chase_update();
        return tick;
    }
    tick.walk = walk();
    return tick;
}

bool Enemy::speed_up_after_hit() const {
    uint16_t hits = u16(kHitsTaken);
    if (hits >= kSpeedUps) return false;
    u16(off_action) = hits == 0 ? kFirstSpeedUp : kNextSpeedUp;
    u16(off_speed) = 1;
    u16(off_speed_frac) = hits == 0 ? 0 : kHalfPixel;
    u16(kHitsTaken) = uint16_t(hits + 1);
    u16(AnimFlags) = u16(AnimFlags) & ~uint16_t(AnimFlag::Restart);
    return true;
}

ChaserTick Enemy::update_quickening_chaser() const {
    ChaserTick tick{};
    tick.head = flame_and_tick();
    tick.resume = hurt_check();
    if (tick.resume == Resume::Frozen) return tick;
    if (tick.resume == Resume::Resumed) {
        forget_hurt();
        speed_up_after_hit();
        start_move();
    }
    if (chasing()) {
        tick.chasing = true;
        face_heading(kChaseAnims, Action::Keep);
        tick.chase = chase_update();
        return tick;
    }
    tick.sighting = look_through_walls();
    if (tick.sighting->in_sight()) {
        u16(kChase) = u16(kChase) | kChasing;
        tick.spotted = true;
    }
    tick.walk = walk();
    return tick;
}

namespace {
void free_player() {
    wram::u16(kPullClaim) = 0;
    Object player(kPlayer1);
    player.u16(kSlideX) = 0;
    player.u16(kSlideXStep) = 0;
    player.u16(player::off::Wanted) = 0;
    player.u16(kSlideY) = 0;
    player.u16(kSlideYStep) = 0;
}
}  // namespace

void Enemy::let_go_of_player() const {
    free_player();
    u16(kPullCount) = 0;
    set_move_flags(move_flags() & ~kHoldBits);
}

void Enemy::stop_pulling() const {
    free_player();
    u16(Timer) = 0;
    u16(AnimFlags) = 0;
    u16(off_move) = 0;
    u16(kChase) = 0;
    u16(kPullCount) = 0;
    u16(off_action) = 0;
    u16(AnimNumber) = kWalkAnim;
}

bool Enemy::pull_player(uint16_t towards) {
    Object player(kPlayer1);
    bool vertical = towards >= uint16_t(Heading::Down);
    player.u16(player::off::Wanted) = pull_pad(towards);
    player.u16(kSlideX) = 0;
    player.u16(kSlideXStep) = vertical ? 0 : kSlideHold;
    player.u16(kSlideY) = 0;
    player.u16(kSlideYStep) = vertical ? kSlideHold : 0;
    return vertical;
}

void Enemy::stop_on_cell_centre() const {
    stop_y();
    stop_x();
    stage::CellCentre at = stage::Map::centre(u16(Cell));
    u16(X) = at.x;
    u16(Y) = at.y;
}

void Enemy::start_pulling(uint16_t towards) const {
    stop_on_cell_centre();
    wram::u16(kPullClaim) = kHeld;
    wram::u16(kPullOwner) = ptr();
    set_move_flags(move_flags() | Move::Pulling);
    u16(kPullFrames) = 0;
    pull_player(towards);
    u16(Timer) = 0;
    u16(AnimFlags) = u16(AnimFlags) & ~uint16_t(AnimFlag::Restart);
    u16(off_action) = 0;
    u16(AnimNumber) = kPullAnim;
}

bool Enemy::claim_player(uint16_t towards) const {
    if ((wram::u16(kPullClaim) & kHeld) && wram::u16(kPullOwner) != ptr()) {
        stop_pulling();
        return false;
    }
    start_pulling(towards);
    return true;
}

PullTick Enemy::look_to_pull() const {
    PullTick tick{Pull::PlayerDying, 0, 0, 0, 0, 0, std::nullopt};
    tick.player_state = Object(kPlayer1).u16(player::off::State);
    if (tick.player_state & player::state::Dying) return tick;
    tick.tolerance = rom::enemy_centre_tolerance(u16(off_speed));
    tick.how = Pull::OffCentre;
    if (!near_cell_centre(tick.tolerance)) return tick;
    wram::u16(kSightRangeWord) = kPullRange;
    wram::u16(kSightFlagsWord) = 0;
    tick.sighting = look_for_player(kPullRange, false);
    tick.how = Pull::Unseen;
    if (!tick.sighting->line.in_sight()) return tick;
    tick.towards = uint16_t(*tick.sighting->line.heading);
    tick.how = claim_player(tick.towards) ? Pull::Started : Pull::Taken;
    return tick;
}

PullTick Enemy::keep_pulling() const {
    PullTick tick{Pull::Escaped, 0, 0, 0, 0, 0, std::nullopt};
    wram::u16(kSightRangeWord) = kPullRange;
    wram::u16(kSightFlagsWord) = 0;
    tick.sighting = look_for_player(kPullRange, false);
    if (tick.sighting->line.in_sight()) {
        tick.count = uint16_t(u16(kPullFrames) + 1);
        u16(kPullFrames) = tick.count;
        if (tick.count < kPullLimit) {
            tick.how = Pull::Holding;
            return tick;
        }
        tick.how = Pull::Tired;
    }
    stop_pulling();
    return tick;
}

PullTick Enemy::pull_tick() const {
    uint16_t count = uint16_t(u16(kPullCount) + 1);
    u16(kPullCount) = count;
    if (count < kPullRest) return PullTick{Pull::Resting, count, 0, 0, 0, 0, std::nullopt};
    uint16_t moves = u16(off_move);
    if (has(Move::Hurt)) {
        PullTick tick{Pull::Hurt, count, moves, 0, 0, 0, std::nullopt};
        if (has(Move::Pulling) && !has(Move::LetGo)) {
            let_go_of_player();
            set_move_flags(move_flags() | Move::LetGo);
            tick.how = Pull::LetGo;
        }
        return tick;
    }
    PullTick tick = has(Move::Pulling) ? keep_pulling() : look_to_pull();
    tick.moves = moves;
    return tick;
}

PullerTick Enemy::update_puller() const {
    PullerTick tick{};
    tick.head = flame_and_tick();
    tick.pull = pull_tick();
    if (tick.pull.busy()) return tick;
    tick.resume = resume_after_hurt();
    if (tick.resume == Resume::Frozen) return tick;
    if (chasing()) {
        tick.chasing = true;
        tick.heading = u16(off_heading);
        tick.facing_before = u16(kFacing);
        face_heading(kChaseAnims);
        tick.chase = chase_update();
        return tick;
    }
    u16(kChase) = u16(kChase) | kStepDoneAndChasing;
    tick.walk = walk();
    return tick;
}

namespace {
bool noted_odd(uint16_t noted) { return noted != kNoSwitch && (noted & 1); }
}  // namespace

void Enemy::switch_ways(SwitchParity parity) const {
    stop_on_cell_centre();
    u16(kChase) = 0;
    u16(off_move) = 0;
    u16(AnimFlags) = 0;
    u16(kFacing) = 0;
    u16(kOffAimTarget) = u16(Cell);
    bool odd = noted_odd(u16(kNotedSwitch));
    bool fast = odd == (parity == SwitchParity::Odd);
    u16(off_speed) = fast ? kChaserSpeed : kWalkerSpeed;
    u16(off_speed_frac) = fast ? kChaserSpeedFrac : kWalkerSpeedFrac;
    uint16_t from = odd ? kChaserPalette : kWalkerPalette;
    for (uint16_t i = 0; i < 3; i++) u8(uint16_t(kSwitchPalette + i)) = u8(uint16_t(from + i));
}

bool Enemy::chases_at(SwitchParity parity) const {
    uint16_t noted = u16(kNotedSwitch);
    return noted != kNoSwitch && bool(noted & 1) == (parity == SwitchParity::Odd);
}

SwitchChaserTick Enemy::update_switch_chaser(SwitchParity parity) const {
    SwitchChaserTick tick{};
    if (!has(Move::Hurt)) {
        tick.checked = true;
        tick.tolerance = rom::enemy_centre_tolerance(u16(off_speed));
        tick.centred = near_cell_centre(tick.tolerance);
        if (tick.centred) {
            tick.state = wram::u16(kSwitchState);
            tick.noted = u16(kNotedSwitch);
            if (tick.state != tick.noted) {
                u16(kNotedSwitch) = tick.state;
                switch_ways(parity);
                tick.switched = true;
            }
        }
    }
    tick.chases = chases_at(parity);
    if (!tick.chases) {
        tick.walker = update_generic();
        return tick;
    }
    ChaserTick &c = tick.chaser;
    c.head = flame_and_tick();
    c.resume = resume_after_hurt();
    if (c.resume == Resume::Frozen) return tick;
    if (chasing()) {
        c.chasing = true;
        tick.heading = u16(off_heading);
        tick.facing_before = u16(kFacing);
        face_heading(kChaseAnims);
        c.chase = chase_update();
        return tick;
    }
    c.sighting = look_through_walls();
    if (c.sighting->in_sight()) {
        u16(kChase) = u16(kChase) | kChasing;
        c.spotted = true;
    }
    c.walk = walk();
    return tick;
}

bool Enemy::warming_up(uint16_t *count) const {
    uint16_t n = u16(kWarmCount);
    if (count) *count = n;
    if (n >= kWarmFrames) return false;
    u16(kWarmCount) = uint16_t(n + 1);
    u16(off_wait) = 0;
    return true;
}

namespace {
// Start the animation `anim` from its first frame (the timer and the restart flag cleared).
void start_pose(const Enemy &e, uint16_t anim) {
    e.u16(Object::Timer) = 0;
    e.u16(Object::AnimFlags) &= uint16_t(~kRestartAnim);
    e.u16(Object::AnimNumber) = anim;
}
}  // namespace

Dash Enemy::dash_reach(DashStep &step) const {
    step.ahead = uint16_t(u16(Cell) + u16(off_step));
    step.tile = wram::tile(step.ahead);
    if (blocked_tile(step.tile)) return Dash::AheadBlocked;
    step.target = target_cell();
    step.tile = wram::tile(step.target);
    if (blocked_tile(step.tile)) return Dash::TargetBlocked;
    if (u16(Cell) != target_cell()) return Dash::NotThere;
    return Dash::NotCentred;
}

DashStep Enemy::dash_step() const {
    DashStep step{};
    keep_to_lane();
    step.how = dash_reach(step);
    if (step.how == Dash::NotThere) return step;
    if (step.how == Dash::NotCentred) {
        step.tolerance = rom::enemy_centre_tolerance(u16(off_speed));
        if (!near_cell_centre(step.tolerance)) return step;
        step.cells = uint16_t(u16(kDashedCells) + 1);
        u16(kDashedCells) = step.cells;
        step.how = Dash::Done;
        if (step.cells < kDashCells) {
            step.cont = try_continue();
            step.how = *step.cont ? Dash::Continued : Dash::Stuck;
        }
    }
    if (!step.stopped()) return step;
    stop_for_a_while(kKeepAfterStop, kDashRest);
    start_pose(*this, kDashRestAnim);
    return step;
}

namespace {
// The index (0-3: up, down, left, right) of the heading a look noted.
uint16_t heading_index(Heading h) {
    switch (h) {
    case Heading::Up: return 0;
    case Heading::Down: return 1;
    case Heading::Left: return 2;
    case Heading::Right: return 3;
    }
    return 3;
}
}  // namespace

DashPick Enemy::pick_dash_direction() const {
    DashPick p{};
    if (auto waiting = count_down_wait()) {
        p.pick = *waiting;
        return p;
    }
    release_own_entry();
    wram::u16(kSightRangeWord) = kDashSightRange;
    wram::u16(kSightFlagsWord) = 0;
    p.sighting = look_for_player(kDashSightRange, false);
    uint16_t h = p.sighting->in_sight() ? heading_index(*p.sighting->line.heading)
                                        : uint16_t(wram::u16(wram::addr::RandomWord) & 3);
    p.pick = pick_heading(h);
    if (p.pick) u16(kDashedCells) = 0;
    return p;
}

DasherTick Enemy::update_dasher() const {
    DasherTick tick{};
    tick.head = flame_and_tick();
    tick.warming = warming_up(&tick.warm_count);
    if (tick.warming) return tick;
    tick.resume = resume_after_hurt();
    if (tick.resume == Resume::Frozen) return tick;
    if (moving()) {
        tick.stepped = true;
        tick.step = dash_step();
        return tick;
    }
    read_neighbours();
    tick.pick = pick_dash_direction();
    if (tick.pick.pick) {
        start_move();
        u16(kDashedCells) = 0;
        tick.started = true;
    }
    return tick;
}

LurkPose Enemy::lurk_pose() const {
    LurkPose pose{has(Move::Hurt), u16(off_move), 0, false};
    if (pose.hurt) return pose;
    pose.wait = u16(off_wait);
    if (pose.wait != kLurkCrouchAt) return pose;
    start_pose(*this, kLurkCrouchAnim);
    pose.crouched = true;
    return pose;
}

MoveStep Enemy::lurk_step() const {
    MoveStep step = step_or_rest(kLurkRest);
    if (step.result == StepResult::Stopped) start_pose(*this, kLurkRestAnim);
    return step;
}

LurkerTick Enemy::update_lurker() const {
    LurkerTick tick{};
    tick.head = flame_and_tick();
    tick.pose = lurk_pose();
    tick.resume = resume_after_hurt();
    if (tick.resume != Resume::Frozen) tick.walk = walk_with(&Enemy::lurk_step);
    return tick;
}

BlockDrop Enemy::lay_block() const {
    BlockDrop drop{uint16_t(u16(kMovesCounted) + 1), false, 0, false};
    u16(kMovesCounted) = drop.count;
    drop.due = drop.count >= kMovesPerBlock;
    if (!drop.due) return drop;
    drop.tile = wram::tile(u16(Cell));
    if (drop.tile != tile::Empty) return drop;
    wram::tile(u16(Cell)) = tile::SoftBlock;
    wram::tile_gfx(note_gfx_cell()) = kLaidBlockGfx;
    u16(kMovesCounted) = 0;
    drop.laid = true;
    return drop;
}

BlockLayerTick Enemy::update_block_layer() const {
    BlockLayerTick tick{update_generic(), std::nullopt};
    if (tick.walker.walk.started) tick.drop = lay_block();
    return tick;
}

Continuation Enemy::try_pass_on() const {
    uint16_t cell = uint16_t(u16(Cell) + u16(off_step));
    wram::u16(kLastCellTested) = cell;
    uint16_t tile = wram::tile(cell);
    if (stops_passer(tile)) return {Blocker::Wall, cell, tile, 0};
    CellScan scan = scan_cells(cell);
    if (scan.taken) return {Blocker::Taken, cell, tile, scan.index};
    u16(off_target) = cell;
    return {Blocker::None, cell, tile, scan.index};
}

MoveStep Enemy::pass_step() const {
    keep_to_lane();
    MoveStep step{Reach::Blocked, std::nullopt, StepResult::Walking};
    if (!stops_passer_target(wram::tile(target_cell()))) {
        step.reach = u16(Cell) != target_cell() ? Reach::NotThere
                   : !near_cell_centre(rom::enemy_centre_tolerance(u16(off_speed))) ? Reach::NotCentred
                                                                                   : Reach::Centred;
        if (step.reach != Reach::Centred) return step;
        step.cont = try_pass_on();
        if (*step.cont) return step;
    }
    stop_for_a_while(kKeepAfterStop, kFrozenWait);
    step.result = StepResult::Stopped;
    return step;
}

PassPick Enemy::pick_pass_direction() const {
    PassPick p{};
    wram::u16(kSightRangeWord) = kDashSightRange;
    wram::u16(kSightFlagsWord) = 0;
    p.sighting = look_for_player(kDashSightRange, false);
    uint16_t h;
    if (p.sighting.in_sight()) {
        h = heading_index(*p.sighting.line.heading);
    } else {
        if (auto waiting = count_down_wait()) {
            p.pick = *waiting;
            return p;
        }
        release_own_entry();
        h = wram::u16(wram::addr::RandomWord) & 3;
    }
    uint16_t tile = u16(rom::heading_tile_field(h));
    if (stops_passer(tile)) {
        p.pick = {Pick::Wall, h, tile, {}};
        return p;
    }
    p.pick = take_heading(h, tile);
    if (p.pick) p.noted = note_cells();
    return p;
}

PasserTick Enemy::update_block_passer() const {
    PasserTick tick{};
    tick.head = flame_and_tick();
    tick.resume = resume_after_hurt();
    if (tick.resume == Resume::Frozen) return tick;
    if (moving()) {
        tick.stepped = true;
        tick.step = pass_step();
        return tick;
    }
    read_neighbours();
    tick.pick = pick_pass_direction();
    if (tick.pick.pick) {
        start_move();
        u16(kSetOffCount) = 0;
        tick.started = true;
    }
    return tick;
}

namespace {
// |a - b| and the overflow of the subtraction (`sec`, `sbc`, then the sign dropped).
uint16_t distance(uint16_t a, uint16_t b, bool *overflow) {
    uint16_t d = uint16_t(a - b);
    *overflow = ((a ^ b) & (a ^ d) & 0x8000) != 0;
    return d & 0x8000 ? uint16_t(-d) : d;
}
// A right pad: the whole Kind word is $E0 (the original compares the word).
bool throws_right(const Enemy &e) { return e.u16(Object::Kind) == uint16_t(EnemyType::JumpPadRight); }
// The player stops: its control word frozen, its animation over.
void freeze_player(Object &p) {
    p.u16(player::off::Ctrl) = uint16_t((p.u16(player::off::Ctrl) | kFrozenCtrl) & kCtrlKeep);
    p.u16(Object::Timer) = kAnimTimerOver;
}
}  // namespace

Catch Enemy::catch_player() const {
    Object p(kPlayer1);
    Catch c{u16(Cell), p.u16(Cell), 0, 0, false, false, Catch::How::OtherCell};
    if (c.cell != c.player_cell) return c;
    c.dx = distance(u16(X), p.u16(X), &c.dx_overflow);
    c.how = Catch::How::FarX;
    if (c.dx >= kCatchReach) return c;
    c.dy = distance(u16(Y), p.u16(Y), &c.dy_overflow);
    c.how = Catch::How::FarY;
    if (c.dy >= kCatchReach) return c;
    c.how = Catch::How::Caught;
    u16(off_move) = uint16_t(u16(off_move) | kRiding);
    p.u16(player::off::Mount) = uint16_t(p.u16(player::off::Mount) | kRidingFlag);
    p.u16(player::off::Louie) = ptr();
    p.u16(X) = u16(X);
    p.u16(Y) = u16(Y);
    p.u16(player::off::Anim) = kCaughtAnim;
    freeze_player(p);
    p.u16(player::off::Pad) = 0;
    p.u16(kPXSpeed) = 0;
    p.u16(kPXSpeedFrac) = 0;
    p.u16(kPYSpeed) = 0;
    p.u16(kPYSpeedFrac) = 0;
    return c;
}

bool Enemy::land_player(uint16_t *landing) const {
    Object p(kPlayer1);
    uint16_t cell = u16(kPadLanding);
    if (landing) *landing = cell;
    if (cell != p.u16(Cell)) return false;
    stage::CellCentre at = stage::Map::centre(cell);
    p.u16(X) = at.x;
    p.u16(Y) = at.y;
    u16(off_move) = 0;
    for (uint16_t f : {kPXSpeed, kPXSpeedFrac, kPXAccel, kPXAccelFrac, kPYSpeed, kPYSpeedFrac, kPYAccel, kPYAccelFrac})
        p.u16(f) = 0;
    p.u16(player::off::Status) = 0;
    p.u16(player::off::Anim) = 0;
    uint16_t facing = throws_right(*this) ? kFacingRight : kFacingLeft;
    p.u16(player::off::Sprite) = facing;
    p.u16(kPMountedOn) = facing;
    freeze_player(p);
    return true;
}

Throw Enemy::throw_player() const {
    Object p(kPlayer1);
    u16(off_move) = uint16_t(u16(off_move) | kPadFlying);
    p.u16(kPYSpeed) = rom::jump_pad_throw_y(0);
    p.u16(kPXSpeed) = rom::jump_pad_throw_x(0);
    p.u16(kPYSpeedFrac) = rom::jump_pad_throw_y(1);
    p.u16(kPXSpeedFrac) = rom::jump_pad_throw_x(1);
    p.u16(kPYAccel) = rom::jump_pad_throw_y(2);
    p.u16(kPXAccel) = rom::jump_pad_throw_x(2);
    p.u16(kPYAccelFrac) = rom::jump_pad_throw_y(3);
    p.u16(kPXAccelFrac) = rom::jump_pad_throw_x(3);
    p.u16(X) = u16(X);
    p.u16(Y) = u16(Y);
    p.u16(kPXFrac) = 0;
    p.u16(kPYFrac) = 0;
    bool right = throws_right(*this);
    Throw t{};
    t.side = right ? 0 : 2;
    p.u16(State) = uint16_t((p.u16(State) & ~kStateLowByte) | rom::jump_pad_throw_state(t.side / 2));
    u16(kPadLanding) = uint16_t(u16(Cell) + (right ? kThrowCells : kThrowCellsLeft));
    p.u16(player::off::Mode) = uint16_t(p.u16(player::off::Mode) & ~player::mode::Absent);
    p.u16(player::off::Facing) = right ? kFacingRight : kFacingLeft;
    p.u16(player::off::Anim) = kThrownAnim;
    p.u16(player::off::Sprite) = kThrownSprite;
    freeze_player(p);
    t.sound = sound::Command::effect(sound::Effect::JumpPadLaunch);
    t.sound_next = uint16_t(sound::Queue::tail() + 4);
    t.sound_head = sound::Queue::head();
    t.sound_stored = sound::Queue::push(t.sound);
    return t;
}

JumpPadTick Enemy::update_jump_pad() const {
    JumpPadTick tick{};
    tick.cell_before = u16(Cell);
    move();
    drift();
    update_tile();
    tick.moves = u16(off_move);
    if (tick.moves & kPadFlying) {
        tick.how = JumpPadTick::How::Flying;
        tick.landed = land_player(&tick.landing);
        return tick;
    }
    if (tick.moves & kPadHolding) {
        tick.how = JumpPadTick::How::Holding;
        uint16_t count = u16(kPadLanding);
        if (count && --count) {
            u16(kPadLanding) = count;
            tick.count = count;
            return tick;
        }
        tick.how = JumpPadTick::How::Thrown;
        tick.thrown = throw_player();
        return tick;
    }
    Object p(kPlayer1);
    tick.player_status = p.u16(player::off::Status);
    tick.how = JumpPadTick::How::Busy;
    if (tick.player_status & kPlayerBusy) return tick;
    tick.grab = catch_player();
    tick.how = JumpPadTick::How::Missed;
    if (!tick.grab) return tick;
    tick.how = JumpPadTick::How::Caught;
    p.u16(Y) = uint16_t(p.u16(Y) - 1);
    u16(off_move) = uint16_t(u16(off_move) | kPadHolding);
    p.u16(player::off::Mode) = uint16_t(p.u16(player::off::Mode) | player::mode::Absent);
    p.u16(player::off::Status) = uint16_t(p.u16(player::off::Status) | kPlayerThrown);
    p.u16(player::off::Mount) = uint16_t(p.u16(player::off::Mount) & ~kRidingFlag);
    u16(kPadLanding) = kPadHold;
    u16(AnimNumber) = kPadSpringAnim;
    u16(Timer) = 0;
    u16(AnimFlags) &= uint16_t(~kRestartAnim);
    return tick;
}

// ---------------------------------------------------------------------------------------------
// $B2: a Shooter's shot.
namespace {
constexpr uint16_t kShotWall = 0x0080;          // a tile with bit 7 stops a shot
constexpr uint16_t kShotStopTile = 0x43;
constexpr uint16_t kFirstEnemyPosition = 0x0A;  // the list position a shot's scan starts at
constexpr uint16_t kHiddenObject = 0x2000;      // Flags
constexpr uint16_t kSpendsShot = 0x0F00;        // Kind: bits 8-11
constexpr uint16_t kTypeIndexMask = 0x003F;
constexpr uint16_t kShotHitsBelow = 0x1A, kShotHitsFrom = 0x24, kShotHitsEnd = 0x29;
}  // namespace

ShotTick Enemy::update_shot() const {
    ShotTick tick{};
    tick.cell_before = u16(Cell);
    common_tick();
    uint16_t tile = wram::tile(u16(Cell));
    if ((tile & kShotWall) || tile == kShotStopTile) {
        tick.how = ShotTick::How::Stopped;
        tick.wall = tile & kShotWall;
        u16(State) = 0;
        return tick;
    }
    tick.last = ShotTick::Look::Cell;
    for (uint16_t pos = kFirstEnemyPosition;; pos += 2) {
        tick.position = pos;
        uint16_t entry = wram::u16(wram::addr::ObjectList + pos);
        if (entry == kListEnd) {
            tick.how = ShotTick::How::Missed;
            return tick;
        }
        if (entry == ptr()) continue;
        tick.target = entry;
        Enemy e(entry);
        tick.last = ShotTick::Look::Cell;
        if (e.u16(Cell) != u16(Cell)) continue;
        tick.last = ShotTick::Look::Flags;
        if (e.u16(Flags) & kHiddenObject) continue;
        tick.last = ShotTick::Look::Kind;
        uint16_t kind = e.u16(Kind);
        if (kind & kSpendsShot) {
            u16(State) = 0;
            tick.how = ShotTick::How::Spent;
            return tick;
        }
        if (kind & kIsGadget) continue;
        bool away = (kind == uint16_t(EnemyType::Shooter) || kind == uint16_t(EnemyType::Teleporter)) &&
                    (e.u16(kMountFlag) & kMountHidden);
        if (!away) u16(State) = 0;
        if (e.has(Move::Hurt)) {
            tick.how = ShotTick::How::AlreadyHurt;
            return tick;
        }
        uint16_t type = kind & kTypeIndexMask;
        if (type < kShotHitsBelow || (type >= kShotHitsFrom && type < kShotHitsEnd)) {
            tick.how = ShotTick::How::Struck;
            tick.blow = e.struck();
            return tick;
        }
    }
}

// ---------------------------------------------------------------------------------------------
// $80: the exit.
namespace {
constexpr uint16_t kExitOpen = 0x8000;          // move flags: it has opened
constexpr uint8_t kItemCodeMask = 0x7F;         // a cell item's code (bit 7: a mark)
constexpr uint8_t kExitTile = 0x01;             // the player's / the exit's tile code that matters here
constexpr uint16_t kAbove = 0xFFF8;             // 8 px up
constexpr uint32_t kOpenCount = 0x7E5DD8;       // frames counted since the exit started to open
constexpr uint32_t kOpenSounded = 0x7E5DDA;     // bit 15: the opening's first sound was queued
constexpr uint16_t kSounded = 0x8000;
constexpr uint16_t kOpenFrames = 0x40;
constexpr uint16_t kWorldMaskHigh = 0x00F0, kWorld1 = 0x10, kWorld3 = 0x30;
constexpr uint16_t kStageInWorld = 0x000F, kBossStage = 6;    // stages x-7 and x-8
constexpr uint16_t kGateObject = 0x8400;        // the gate's picture
constexpr uint16_t kGateNextAnim = 2;
constexpr uint8_t kGateFlash = 0xC0;
constexpr uint16_t kHiddenEnemy = 0xA000;       // Flags: asleep (bit 15) and hidden (bit 13)
constexpr uint16_t kWakeKeep = 0x1FFF;
constexpr uint8_t kReleaseFlash = 0x80;
constexpr uint16_t kTypeFieldsFirst = 0xBA, kTypeFieldsWords = 0x13;   // +$BA..+$DF
constexpr uint16_t kHomeCell = 0x38;            // where a hidden enemy comes out
constexpr uint16_t kHomeSpeed = 0x56, kHomeSpeedFrac = 0x58, kHomeHitPoints = 0x55;
constexpr uint16_t kEnemyHitPoints = 0x43;
constexpr uint16_t kListEndMark = 0x8000;       // rom::exit_keeps_kind: the end
}  // namespace

ExitTick Enemy::update_exit() const {
    ExitTick tick{};
    drift();
    flash();
    tick.cell_before = u16(Cell);
    update_tile();
    if (!(wram::u16(wram::addr::Exit_Blocked) & 0x8000)) {
        if (u16(off_move) & kExitOpen) {
            tick.how = ExitTick::How::Open;
            tick.finished = finish_opening();
        } else if (wram::u16(wram::addr::Exit_PanelState) & 0x8000) {
            tick.how = ExitTick::How::Opening;
            tick.opening = open();
        } else {
            tick.how = ExitTick::How::Shut;
            tick.push = hold_player();
        }
        return tick;
    }
    tick.how = ExitTick::How::Blocked;
    tick.push = hold_player();
    tick.release = release_hidden();
    return tick;
}

bool Enemy::finish_opening() const {
    if (u16(Timer) != kAnimOver) return false;
    uint16_t cell = u16(Cell);
    uint16_t code = uint16_t(wram::cell_item(cell) & kItemCodeMask);
    wram::tile(cell) = code;
    wram::cell_item(cell) = code;
    return true;
}

ExitPush Enemy::hold_player() const {
    Object p(kPlayer1);
    if (p.u8(Tile) != kExitTile) return {ExitHold::OffTile, 0, 0, 0};
    if (!(p.u16(player::off::Pad) & kPadUp)) return {ExitHold::NotPushing, 0, 0, 0};
    uint16_t x = p.u16(X), y = uint16_t(p.u16(Y) + kAbove);
    uint16_t looked = stage::Map::cell_at(x, y);
    if (looked != u16(Cell)) return {ExitHold::Elsewhere, looked, x, y};
    p.u16(Y) = stage::Map::centre(p.u16(Cell)).y;
    return {ExitHold::Held, looked, x, y};
}

ExitOpening Enemy::open() const {
    ExitOpening o{};
    auto queue = [&o](sound::Effect e) {
        sound::Command cmd = sound::Command::effect(e);
        o.sound_carry = uint16_t(sound::Queue::tail() + 4) >= sound::Queue::head();
        sound::Queue::push(cmd);
        o.sound = cmd;
    };
    if (!(wram::u16(kOpenSounded) & kSounded)) {
        wram::u16(kOpenSounded) = uint16_t(wram::u16(kOpenSounded) | kSounded);
        queue(sound::Effect::ExitUnlocked);
    }
    uint16_t world = wram::u16(wram::addr::CurrentStage) & kWorldMaskHigh;
    if (world != kWorld1 && world != kWorld3) {
        o.count = uint16_t(wram::u16(kOpenCount) + 1);
        wram::u16(kOpenCount) = o.count;
        if (o.count < kOpenFrames) return o;
        queue(sound::Effect::ExitOpened);
    }
    o.opened = true;
    u16(off_move) = uint16_t(u16(off_move) | kExitOpen);
    Object gate(kGateObject);
    gate.u16(Timer) = 0;
    gate.u16(AnimFlags) = 0;
    gate.u16(AnimNumber) = uint16_t(gate.u16(AnimNumber) + kGateNextAnim);
    return o;
}

ExitRelease Enemy::release_hidden() const {
    ExitRelease r{};
    wram::u16(kOpenCount) = 0;
    wram::u16(kOpenSounded) = 0;
    r.how = Release::BossStage;
    if ((wram::u16(wram::addr::CurrentStage) & kStageInWorld) >= kBossStage) return r;
    r.how = Release::NotBurning;
    if (u8(Tile) != kExitTile) return r;
    Object gate(kGateObject);
    gate.u16(Flags) = uint16_t(gate.u16(Flags) | kFlashing);
    gate.u8(kFlashTime) = kGateFlash;
    r.how = Release::NoneHidden;
    r.last = ExitRelease::Last::None;
    for (uint16_t pos = 0;; pos += 2) {
        r.position = pos;
        uint16_t entry = wram::u16(wram::addr::ObjectList + pos);
        if (entry == kListEnd) return r;
        r.entry = entry;
        Enemy e(entry);
        uint16_t flags = e.u16(Flags);
        r.last = ExitRelease::Last::Awake;
        if ((flags & kHiddenEnemy) != kHiddenEnemy) continue;
        uint16_t i = 0;
        uint16_t kept;
        while (!((kept = rom::exit_keeps_kind(i)) & kListEndMark) && kept != e.u16(Kind)) i += 2;
        r.last = ExitRelease::Last::Kept;
        if (!(kept & kListEndMark)) continue;
        e.u16(Flags) = uint16_t((flags & kWakeKeep) | kFlashing);
        e.u8(kFlashTime) = kReleaseFlash;
        for (uint16_t k = 0; k < kTypeFieldsWords; k++) e.u16(uint16_t(kTypeFieldsFirst + 2 * k)) = 0;
        e.u16(off_speed) = e.u16(kHomeSpeed);
        e.u16(off_speed_frac) = e.u16(kHomeSpeedFrac);
        e.u8(kEnemyHitPoints) = e.u8(kHomeHitPoints);
        uint16_t home = e.u16(kHomeCell);
        e.u16(Cell) = home;
        e.u16(off_target) = home;
        stage::CellCentre at = stage::Map::centre(home);
        e.u16(X) = at.x;
        e.u16(Y) = at.y;
        r.how = Release::Released;
        return r;
    }
}

namespace {
// $81: the charge.
constexpr Move kKeepAllButMoving = Move(0x7FFF);    // what stays of the move flags when a watch stops
constexpr uint16_t kChargeRange = 6;                // cells it looks along
constexpr uint16_t kChargeWait = 0xCA;              // frames it stands before the charge ...
constexpr uint16_t kChargeWaitFrames = 0x20;        // ... 32
constexpr uint16_t kChargeXSpeed = 0xCC, kChargeXSpeedFrac = 0xCE;   // the charge's speed, along x ...
constexpr uint16_t kChargeYSpeed = 0xDC, kChargeYSpeedFrac = 0xDE;   // ... and y
constexpr uint16_t kChargeSpeed = 1, kChargeSpeedFrac = 0x8000;      // 1.5 px a frame
constexpr uint16_t kChargeAction = 1;
uint16_t heading_anim(const HeadingAnims &anims, Heading h) {
    switch (h) {
    case Heading::Right: return anims.right;
    case Heading::Left: return anims.left;
    case Heading::Down: return anims.down;
    case Heading::Up: return anims.up;
    }
    return anims.up;
}
}  // namespace

void Enemy::set_off_charge(Axis axis, uint16_t step) const {
    stop_y();
    stop_x();
    u16(XFrac) = 0;
    u16(YFrac) = 0;
    bool row = axis == Axis::Row;
    u16(row ? kChargeXSpeed : kChargeYSpeed) = kChargeSpeed;
    u16(row ? kChargeXSpeedFrac : kChargeYSpeedFrac) = kChargeSpeedFrac;
    u16(row ? kChargeYSpeed : kChargeXSpeed) = 0;
    u16(row ? kChargeYSpeedFrac : kChargeXSpeedFrac) = 0;
    u16(kChargeWait) = kChargeWaitFrames;
    set_move_flags(move_flags() | Move::Charging);
    u16(AnimFlags) &= uint16_t(~kRestartAnim);
    u16(off_action) = kChargeAction;
    u16(off_step) = step;
    u16(State) &= uint16_t(~(RunsLeft | RunsUp));
    // Right / down, or (a step back) left / up with the sign of that axis in State.
    bool back = step & 0x8000;
    Heading h = row ? (back ? Heading::Left : Heading::Right) : (back ? Heading::Up : Heading::Down);
    if (back) u16(State) |= row ? RunsLeft : RunsUp;
    u16(AnimNumber) = heading_anim(kChaseAnims, h);
    u16(off_heading) = uint16_t(h);
}

Sighting Enemy::look_to_charge() const {
    Sighting seen = look_for_player(wram::u16(kSightRangeWord), wram::u16(kSightFlagsWord) & kSightThroughWalls,
                                    Note::Target);
    if (seen.in_sight()) set_off_charge(seen.aligned_row ? Axis::Row : Axis::Column, seen.line.step);
    return seen;
}

WatchStep Enemy::watch_step() const {
    WatchStep s{reach(), std::nullopt, std::nullopt, StepResult::Walking};
    if (s.reach == Reach::NotThere || s.reach == Reach::NotCentred) return s;
    if (s.reach == Reach::Centred) {
        s.sighting = look_to_charge();
        if (s.charged()) return s;
        s.cont = try_continue();
        if (*s.cont) return s;
    }
    stop_for_a_while(kKeepAllButMoving, kFrozenWait);
    s.result = StepResult::Stopped;
    return s;
}

ChargeStep Enemy::charge_step() const {
    ChargeStep s{ChargeStep::How::Rushing, 0, {}};
    if (!has(Move::Rushing)) {
        uint16_t wait = u16(kChargeWait);
        // (A wait that runs out is not written back: it stays 1.)
        if (wait && --wait) {
            u16(kChargeWait) = wait;
            return {ChargeStep::How::Waiting, wait, {}};
        }
        s.how = ChargeStep::How::SetOff;
        u16(XSpeed) = u16(kChargeXSpeed);
        u16(XSpeedFrac) = u16(kChargeXSpeedFrac);
        u16(YSpeed) = u16(kChargeYSpeed);
        u16(YSpeedFrac) = u16(kChargeYSpeedFrac);
        set_move_flags(move_flags() | Move::Rushing);
    }
    s.step = move_step();
    return s;
}

ChargerTick Enemy::update_charger() const {
    ChargerTick tick{};
    tick.head = flame_and_tick();
    tick.resume = resume_after_hurt();
    if (tick.resume == Resume::Frozen) return tick;
    if (moving() && has(Move::Charging)) {
        tick.how = ChargerTick::How::Charging;
        tick.charge = charge_step();
        return tick;
    }
    if (moving()) {
        tick.how = ChargerTick::How::Watching;
        wram::u16(kSightRangeWord) = kChargeRange;
        wram::u16(kSightFlagsWord) = 0;
        tick.watch = watch_step();
        return tick;
    }
    tick.how = ChargerTick::How::Walking;
    tick.walk = walk();
    return tick;
}

namespace {
// $92: the lunge.
constexpr uint16_t kLungeCount = 0xBC;            // counts the frames up to the next lunge ...
constexpr uint16_t kLungePeriod = 0xC0;           // ... 192
constexpr uint16_t kLungeStep = 0xBE;             // the cell offset of one cell ahead
constexpr uint16_t kLungeState = 0xD0;            // kLunging, kStruck
constexpr uint16_t kLunging = 0x0001;             // it lunges
constexpr uint16_t kStruck = 0x0002;              // ... and struck the player
constexpr uint16_t kLungeFrames = 0xDA;           // the frames of the lunge so far
constexpr uint16_t kStrikeFirst = 0x3E, kStrikeEnd = 0x55;   // the frames it strikes in
constexpr uint16_t kStrikeReach = 3;              // cells ahead
constexpr uint16_t kStruckCell = 0xDE;            // the cell it struck (0: none) ...
constexpr uint16_t kStruckTile = 0xDC;            // ... and the tile that was there
constexpr uint16_t kSavedHitPoints = 0xBB;        // byte: the hit points, kept while it lunges
constexpr uint8_t kLungeImmune = 0xFF;
constexpr uint16_t kLungeWalkAnim = 0x08;
// The lunge animation and the cell step of each heading.
struct LungeHeading { uint16_t anim, step; };
LungeHeading lunge_heading(uint16_t heading) {
    if (heading & uint16_t(Heading::Right)) return {0x14, 0x0002};
    if (heading & uint16_t(Heading::Left)) return {0x18, 0xFFFE};
    if (heading & uint16_t(Heading::Down)) return {0x16, 0x0080};
    return {0x12, 0xFF80};
}
}  // namespace

void Enemy::start_lunge() const {
    LungeHeading h = lunge_heading(u16(off_heading));
    u16(AnimNumber) = h.anim;
    u16(kLungeStep) = h.step;
    stop_on_cell_centre();
    u16(off_action) = 0;
    u16(Timer) = 0;
    u16(AnimFlags) = 0;
    u8(kSavedHitPoints) = u8(kHitPoints);
    u8(kHitPoints) = kLungeImmune;
    u16(kLungeCount) = 0;
    u16(kLungeFrames) = 0;
}

LungeStrike Enemy::strike() const {
    LungeStrike s{Strike::AlreadyStruck, u16(kLungeState), 0, Object(kPlayer1).u16(Cell)};
    if (s.tested & kStruck) return s;
    s.tested = u16(kLungeFrames);
    s.how = Strike::TooEarly;
    if (s.tested < kStrikeFirst) return s;
    s.how = Strike::TooLate;
    if (s.tested >= kStrikeEnd) return s;
    uint16_t step = u16(kLungeStep);
    s.cell = u16(Cell);
    for (uint16_t n = kStrikeReach; n; --n) {
        s.cell = uint16_t(s.cell + step);
        if (s.cell == s.player_cell) {
            u16(kStruckCell) = s.cell;
            u16(kStruckTile) = wram::tile(s.cell);
            wram::tile(s.cell) = tile::Flame;
            u16(kLungeState) = uint16_t(u16(kLungeState) | kStruck);
            s.how = Strike::Hit;
            return s;
        }
    }
    u16(kStruckCell) = 0;
    s.how = Strike::Missed;
    return s;
}

LungeFrame Enemy::lunge_frame() const {
    LungeFrame f{};
    if (u16(Timer) != kAnimTimerOver) {
        f.strike = strike();
        return f;
    }
    f.over = true;
    u16(off_move) = 0;
    u16(kLungeState) = 0;
    u16(kLungeCount) = 0;
    u16(off_target) = u16(Cell);
    u8(kHitPoints) = u8(kSavedHitPoints);
    u16(off_action) = 0;
    u16(Timer) = 0;
    u16(AnimFlags) = 0;
    u16(AnimNumber) = kLungeWalkAnim;
    f.struck = u16(kStruckCell);
    if (!f.struck) return f;
    // The cell gets back the tile it had, or (when that changed meanwhile) its floor.
    f.saved = u16(kStruckTile);
    f.floor = wram::cell_item(f.struck);
    wram::tile(f.struck) = f.saved == f.floor ? f.saved : f.floor;
    return f;
}

LungeTick Enemy::lunge_tick() const {
    LungeTick t{};
    t.moves = u16(off_move);
    t.how = Lunge::Hurt;
    if (has(Move::Hurt)) return t;
    t.state = u16(kLungeState);
    if (t.state & kLunging) {
        t.how = Lunge::Lunging;
        u16(kLungeFrames) = uint16_t(u16(kLungeFrames) + 1);
        t.frame = lunge_frame();
        return t;
    }
    t.count = u16(kLungeCount);
    if (t.count < kLungePeriod) {
        t.how = Lunge::Counting;
        u16(kLungeCount) = ++t.count;
        return t;
    }
    t.tolerance = rom::enemy_centre_tolerance(u16(off_speed));
    t.how = Lunge::OffCentre;
    if (!near_cell_centre(t.tolerance)) return t;
    t.how = Lunge::Started;
    start_lunge();
    u16(kLungeState) = uint16_t(u16(kLungeState) | kLunging);
    return t;
}

LungerTick Enemy::update_lunger() const {
    LungerTick tick{};
    tick.head = flame_and_tick();
    tick.lunge = lunge_tick();
    if (tick.lunge.busy()) return tick;
    tick.resume = resume_after_hurt();
    if (tick.resume != Resume::Frozen) tick.walk = walk();
    return tick;
}

void Enemy::reset_ai() const {
    for (uint16_t field = kTypeStateFirst; field < kTypeStateEnd; field += 2) u16(field) = 0;
    u16(kAttackCount) = 0;
    u16(AnimNumber) = kWalkAnim;
    u16(off_target) = u16(Cell);
}

bool Enemy::start_attack() const {
    if (has(Move::Crouching)) return false;
    set_move_flags(move_flags() | Move::Crouching);
    u16(AnimFlags) = u16(AnimFlags) & ~uint16_t(AnimFlag::Restart);
    u16(Timer) = 0;
    u16(off_action) = 0;
    u16(AnimNumber) = kCrouchAnim;
    u16(off_wait) = kFrozenWait;
    stop_at_cell_centre();
    return true;
}

uint16_t Enemy::note_gfx_cell() const {
    uint16_t gfx = stage::Map::gfx_index_at(u16(X), u16(Y));
    wram::u16(kLastCellTested) = gfx;
    u16(kGfxCell) = gfx;
    return gfx;
}

BlastSpawn Enemy::spawn_blast(BlastKind kind, uint16_t cell) const {
    BlastSpawn spawn{BlastSpawn::How::AlreadyBlasted, 0, 0, false, false};
    if (has(Move::Blasted)) return spawn;
    spawn.timer = u16(Timer);
    if (spawn.timer != kAnimOver) {
        spawn.how = BlastSpawn::How::Crouching;
        return spawn;
    }
    set_move_flags(move_flags() | Move::Blasted);
    uint16_t gfx = note_gfx_cell();
    auto bomb = bombs::Bomb::allocate();
    if (!bomb) {
        spawn.how = BlastSpawn::How::NoSlot;
        return spawn;
    }
    // A bomb that goes off at once on its cell, owned by player 1, its tile left alone.
    bool full = wram::u16(wram::addr::CurrentStage) >= kFullRangeWorld;
    uint32_t base = bomb->base();
    bomb->state() = uint16_t(bombs::state::Live | bombs::state::NoTile |
                             (kind == BlastKind::Piercing ? bombs::state::Pierce : 0));
    bomb->gfx() = gfx;
    wram::u16(base + bombs::off::Fuse) = kBlastFuse;            // (the byte after it cleared too)
    wram::u16(base + bombs::off::Owner) = uint16_t(kBlastOwner | (full ? kFullRange : kShortRange) << 8);
    bomb->cell() = cell;
    wram::u16(base + bombs::off::Attr) = kBlastAttr;
    for (bombs::Side side : {bombs::Side::Up, bombs::Side::Down, bombs::Side::Left, bombs::Side::Right})
        bomb->extend(side);
    spawn.how = BlastSpawn::How::Spawned;
    spawn.slot = bomb->ptr();
    return spawn;
}

BlastWait Enemy::wait_after_blast() const {
    if (!has(Move::Blasted)) return BlastWait::NotBlasted;
    uint16_t left = u16(kBlastCountdown);
    if (left && --left) {
        u16(kBlastCountdown) = left;
        return BlastWait::Counting;
    }
    if (has(Move::Resting)) {
        if (u16(Timer) != kAnimOver) return BlastWait::Resting;
        reset_ai();
        return BlastWait::Over;
    }
    set_move_flags(move_flags() | Move::Resting);
    u16(Timer) = 0;
    u16(AnimFlags) = u16(AnimFlags) & ~uint16_t(AnimFlag::Restart);
    u16(off_action) = 0;
    u16(AnimNumber) = kRestAnim;
    return BlastWait::StartedRest;
}

AttackTick Enemy::attack(BlastKind kind) const {
    AttackTick tick{false, false, {}, BlastWait::NotBlasted};
    drift();
    update_tile();
    flash();
    u16(kAttackCount) = 0;          // ($88 clears it only when it attacks: reset_ai clears it too)
    if (wram::tile(u16(Cell)) & kNoBlastTile) {
        reset_ai();                 // (the original then keeps the high byte of +$C0: it is clear)
        tick.reset = true;
        return tick;
    }
    tick.started = start_attack();
    tick.spawn = spawn_blast(kind, u16(Cell));
    tick.wait = wait_after_blast();
    return tick;
}

BlasterTick Enemy::update_blaster(BlastKind kind) const {
    BlasterTick tick{};
    if (!has(Move::Hurt)) {
        if (!has(Move::Attacking)) {
            tick.counted = true;
            tick.count = uint16_t(u16(kAttackCount) + 1);
            u16(kAttackCount) = tick.count;
            if (tick.count >= (kind == BlastKind::Piercing ? kPeriod : kQuickPeriod))
                set_move_flags(move_flags() | Move::Attacking);
        }
        if (has(Move::Attacking)) {
            tick.attacked = true;
            tick.attack = attack(kind);
            return tick;
        }
    }
    ChaserTick &rest = tick.rest;
    rest.head = flame_and_tick();
    rest.resume = resume_after_hurt();
    if (rest.resume == Resume::Frozen) return tick;
    if (chasing()) {
        rest.chasing = true;
        face_heading(kChaseAnims);
        rest.chase = chase_update();
        return tick;
    }
    u16(kChase) = u16(kChase) | kStepDoneAndChasing;
    rest.walk = walk();
    return tick;
}

bool update_objects() {
    object_list::update_exit_blocked();
    bool sleeping = false;
    for (uint16_t index = kFirstEnemyEntry;; index += 2) {
        wram::u16(kListPosition) = index;
        uint16_t p = wram::u16(wram::addr::ObjectList + index);
        if (p == kListEnd) return sleeping;
        bridge::set_current_object(p);
        Enemy e(p);
        sleeping = false;
        bool frozen = (wram::u16(wram::addr::CurrentStage) & kFrozenStageMask) == kFrozenStage &&
                      !(wram::u16(kStageProgress) & 0x8000);
        if (!frozen) {
            if (!(e.u16(Object::Kind) & kIsEnemy)) {
                object_kinds::update_in_stage(e);
                continue;
            }
            if (e.u16(Object::Flags) & kDormantFlag) {
                sleeping = true;
                continue;
            }
            (void)e.dispatch();
            e.note_cells();
        }
        e.restart_own_animation();
        e.wrap();
        e.animate_own();
    }
}
// ---------------------------------------------------------------------------------------------
// The mini-bosses ($A4-$A8): the walk out of the gate while the intro runs; a carrier's lift and
// throw.
namespace {
constexpr uint32_t kIntroRunning = 0x7E5E48;    // the stage's intro runs (the mini-bosses wait)
constexpr uint32_t kWalkInState = 0x7E5E4A;     // the walk's progress (the bits below)
constexpr uint32_t kWalkInQuarter = 0x7E5E4C;   // the quarter of the screen it started in
constexpr uint16_t kWalkInStarted = 0x0001;
constexpr uint16_t kAsideOver = 0x0002;
constexpr uint16_t kAcrossOver = 0x0004;
constexpr uint16_t kAcrossPosed = 0x0200;       // the animation of a leg was set
constexpr uint16_t kAsidePosed = 0x0400;
constexpr uint16_t kUpPosed = 0x0800;
constexpr uint16_t kRightQuarter = 1, kBottomQuarter = 2;
constexpr uint16_t kRightHalfX = 0x90, kBottomHalfY = 0x88;
constexpr uint16_t kMiddleX = 0x82;             // the column it walks across to
constexpr uint16_t kIntroGate = 0x8400;         // the gate object: its cell solid, the boss waits
constexpr uint16_t kFirstSpawned = 0x8500;      // the first spawned object (the intro ends it)
constexpr uint16_t kGateSideOpen = 0xC2;        // a cell beside the column of this tile is open
constexpr uint16_t kSolid = 0x0080;
constexpr uint16_t kTileCode = 0x003F, kArrivalCode = 0x09;
// A carrier: what it carries, the animations of the lift and the throw, the looks for the player.
constexpr uint16_t kCarries = 1;                // +$50: a bomb in its hands
constexpr uint16_t kLiftedAnim = 0xBA;          // the walking animation it lifted the bomb with
constexpr uint16_t kThrowKeep = 0xFFF0;         // the move flags a throw keeps (bit 0 set)
constexpr HeadingAnims kLiftAnims{0x12, 0x16, 0x14, 0x10};
constexpr HeadingAnims kThrowAnims{0x1A, 0x1E, 0x1C, 0x18};
constexpr uint16_t kThrowDistance = 0x56;      // (direct page) the cells to the player, as counted
constexpr uint16_t kBorderItem = 0xC6;          // CellItems: the stage's border stops a look
constexpr uint16_t kBlindThrow = 3;             // cells it throws when it does not see the player
constexpr Heading kThrowLooks[] = {Heading::Right, Heading::Left, Heading::Up, Heading::Down};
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

WalkIn Enemy::walk_in() const {
    WalkIn w{};
    if (!(wram::u16(kWalkInState) & kWalkInStarted)) {
        start_walk_in();
        w.started = true;
    }
    w.tile = wram::tile(Object(kIntroGate).u16(Cell));
    if (w.tile & kSolid) {
        w.gate_shut = true;
        return w;
    }
    // The quarters: 0 top left, 1 top right, 2 bottom left, any other bottom right.
    uint16_t quarter = wram::u16(kWalkInQuarter);
    bool right = quarter != 0 && quarter != kBottomQuarter;
    bool bottom = quarter >= kBottomQuarter;
    wram::Ref<uint16_t> state = wram::u16(kWalkInState);
    if (!(state & kAsideOver)) {
        w.leg = WalkInLeg::Aside;
        w.probe = uint16_t(u16(Cell) + (right ? 0xFFFE : 2));
        w.tile = wram::tile(w.probe);
        if (w.tile == kGateSideOpen || !(w.tile & kSolid)) {
            state = state | kAsideOver;
            stop_on_cell_centre();
            w.leg_over = true;
            return w;
        }
        if (!(state & kAsidePosed)) {
            state = state | kAsidePosed;
            u16(AnimFlags) = 0;
            u16(AnimNumber) = bottom ? kChaseAnims.up : kChaseAnims.down;
            w.posed = true;
        }
        u16(Y) = uint16_t(u16(Y) + (bottom ? 0xFFFF : 1));
        return w;
    }
    if (!(state & kAcrossOver)) {
        w.leg = WalkInLeg::Across;
        bool there = right ? u16(X) <= kMiddleX : u16(X) >= kMiddleX;
        if (there) {
            state = state | kAcrossOver;
            stop_on_cell_centre();
            w.leg_over = true;
            return w;
        }
        if (!(state & kAcrossPosed)) {
            state = state | kAcrossPosed;
            u16(AnimFlags) = 0;
            u16(AnimNumber) = right ? kChaseAnims.left : kChaseAnims.right;
            w.posed = true;
        }
        u16(X) = uint16_t(u16(X) + (right ? 0xFFFF : 1));
        return w;
    }
    w.leg = WalkInLeg::Up;
    if (!(state & kUpPosed)) {
        state = state | kUpPosed;
        u16(AnimFlags) = 0;
        u16(AnimNumber) = kChaseAnims.up;
        w.posed = true;
    }
    u16(Y) = uint16_t(u16(Y) - 1);
    w.tile = wram::tile(u16(Cell));
    if ((w.tile & kTileCode) == kArrivalCode) {
        Object(kFirstSpawned).u16(State) = 0;
        wram::u16(kIntroRunning) = 0;
        w.arrived = true;
    }
    return w;
}

void Enemy::start_walk_in() const {
    wram::u16(kWalkInState) = wram::u16(kWalkInState) | kWalkInStarted;
    for (const Object &o : {Object(ptr()), Object(kPlayer1)}) {
        o.u16(Flags) = uint16_t(o.u16(Flags) & ~kFlashing);
        o.u16(kPalette) = o.u16(kNormalPalette);
    }
    stop_on_cell_centre();
    uint16_t quarter = u16(X) >= kRightHalfX ? kRightQuarter : 0;
    if (u16(Y) >= kBottomHalfY) quarter |= kBottomQuarter;
    wram::u16(kWalkInQuarter) = quarter;
}

ThrowTick Enemy::throw_tick() const {
    ThrowTick t{};
    if (has(Move::Throwing)) {
        t.how = ThrowTick::How::Throwing;
        t.over = finish_throw();
        return t;
    }
    if (u16(Timer) != kAnimOver) {
        t.how = ThrowTick::How::Lifting;
        return t;
    }
    set_move_flags(Move(uint16_t(u16(off_move) & kThrowKeep)) | Move::Throwing);
    t.how = ThrowTick::How::Thrown;
    t.aim = aim_throw();
    return t;
}

bool Enemy::finish_throw() const {
    if (u16(Timer) != kAnimOver) return false;
    u16(AnimNumber) = u16(kSavedAnim);
    u16(Timer) = 0;
    u16(AnimFlags) &= uint16_t(~kRestartAnim);
    u16(off_action) = 0;
    u16(off_move) = 0;
    return true;
}

ThrowAim Enemy::aim_throw() const {
    ThrowAim aim{};
    const uint16_t player_cell = Object(kPlayer1).u16(Cell);
    for (Heading h : kThrowLooks) {
        uint16_t step = throw_step(h), at = u16(Cell);
        aim.distance = 0;
        bool seen = true;
        while (at != player_cell) {
            aim.distance++;
            at = uint16_t(at + step);
            aim.cell = at;
            aim.stepped_along = h;
            if (wram::cell_item(at) == kBorderItem) {
                seen = false;
                break;
            }
        }
        wram::u16(kThrowDistance) = aim.distance;
        if (!seen) continue;
        u16(Timer) = 0;
        u16(AnimFlags) &= uint16_t(~kRestartAnim);
        u16(AnimNumber) = heading_anim(kThrowAnims, h);
        aim.seen = h;
        aim.thrown = throw_carried(uint16_t(h), aim.distance);
        return aim;
    }
    u16(AnimNumber) = heads(Heading::Right) ? kThrowAnims.right
                    : heads(Heading::Left)  ? kThrowAnims.left
                    : heads(Heading::Down)  ? kThrowAnims.down
                                            : kThrowAnims.up;
    u16(Timer) = 0;
    u16(AnimFlags) &= uint16_t(~kRestartAnim);
    aim.distance = kBlindThrow;
    wram::u16(kThrowDistance) = kBlindThrow;
    aim.thrown = throw_carried(u16(off_heading), kBlindThrow);
    return aim;
}

bool Enemy::throw_carried(uint16_t heading, uint16_t distance) const {
    return release_carried(heading, rom::thrown_tile_table(distance));
}

void Enemy::pick_up(uint16_t bomb) const {
    stop_on_cell_centre();
    u16(off_action) = kCarries;
    u16(kLiftedAnim) = u16(AnimNumber);
    u16(kSavedAnim) = u16(AnimNumber);
    u16(AnimNumber) = heads(Heading::Up)    ? kLiftAnims.up
                    : heads(Heading::Right) ? kLiftAnims.right
                    : heads(Heading::Down)  ? kLiftAnims.down
                                            : kLiftAnims.left;
    u16(Timer) = 0;
    u16(AnimFlags) &= uint16_t(~kRestartAnim);
    for (uint16_t f : {XSpeed, XSpeedFrac, YSpeed, YSpeedFrac}) u16(f) = 0;
    bombs::Bomb b(bomb);
    b.state() = uint16_t(b.state() | bombs::state::Frozen);
    stage::Map::restore(b.cell(), b.gfx());
    u16(kCarriedWord) = bomb;
    bombs::Bomb(bomb).clear_blast_map();
}

// The bombs of the special thrower: by the world, a mini-boss kicks them at the player (world 1),
// makes them walk (world 3) or sets them off when the player is in their reach (world 4).
namespace {
constexpr uint16_t kNotPlayable = 0x5100;       // bomb state: going off, held, or bit 8
constexpr uint16_t kWorldOf = 0x00F0;           // CurrentStage: the world
constexpr uint16_t kKickWorld = 0x10, kWalkWorld = 0x30, kDetonateWorld = 0x40;
constexpr uint8_t kLatestFuse = 3;              // a bomb with fewer fuse ticks left is left alone
constexpr uint16_t kKickRange = 10;             // cells a kick looks along
constexpr uint16_t kSlidingBomb = 0xEF, kWalkingBomb = 0xB0;
constexpr uint16_t kBombObjectAnim = 0x14;
constexpr uint16_t kSlideSpeed = 2;             // px a frame
constexpr uint16_t kWalkSpeed = 1;
constexpr uint16_t kReachMask = 0x000F;         // the reach of a bomb: its range + 1, 4 bits
struct BombLine { Heading heading; uint16_t step; };
constexpr BombLine kBombLines[] = {
    {Heading::Right, 2}, {Heading::Left, 0xFFFE}, {Heading::Down, 0x80}, {Heading::Up, 0xFF80}};
bool sum_overflows(uint16_t a, uint16_t b) {
    uint16_t sum = uint16_t(a + b);
    return ((a ^ sum) & (b ^ sum) & 0x8000) != 0;
}
bool player_absent() { return Object(kPlayer1).u16(Object::State) & kPlayerAbsent; }
}  // namespace

BombsPlay Enemy::play_bombs() const {
    BombsPlay all{};
    wram::u8(0x99) = 0x7F;                      // [$97]: each bomb of the list in turn (bank $7F)
    for (uint16_t i = 0;; i += 2) {
        all.end = i;
        uint16_t bomb = wram::u16(wram::addr::BombList + i);
        if (bomb == kListEnd) return all;
        all.last = bomb;
        wram::u16(0x97) = bomb;
        uint16_t state = bombs::Bomb(bomb).state();
        if ((state & kNotPlayable) || !(state & bombs::state::AltAnim)) continue;
        BombPlay play = play_bomb(bomb);
        if (all.count < all.plays.size()) all.plays[all.count++] = play;
    }
}

BombPlay Enemy::play_bomb(uint16_t bomb) const {
    switch (wram::u16(wram::addr::CurrentStage) & kWorldOf) {
    case kKickWorld:
        return kick_bomb(bomb);
    case kWalkWorld: {
        BombPlay p{BombTrick::Walk, BombPlay::How::Walking, std::nullopt};
        if (auto o = bomb_object(bomb, p.how)) {
            o->u16(off_speed) = kWalkSpeed;
            finish_bomb_object(*o, bomb, kWalkingBomb);
        }
        return p;
    }
    case kDetonateWorld:
        return detonate_bomb(bomb);
    }
    return BombPlay{BombTrick::None, BombPlay::How::Ignored, std::nullopt};
}

BombPlay Enemy::kick_bomb(uint16_t bomb) const {
    BombPlay p{BombTrick::Kick, BombPlay::How::Unseen, std::nullopt};
    if (player_absent()) {
        p.how = BombPlay::How::PlayerAbsent;
        return p;
    }
    const uint16_t from = bombs::Bomb(bomb).cell(), player_cell = Object(kPlayer1).u16(Cell);
    for (const BombLine &line : kBombLines) {
        uint16_t at = from;
        for (uint16_t n = kKickRange; n; n--) {
            p.overflow = sum_overflows(at, line.step);
            at = uint16_t(at + line.step);
            if (at != player_cell) continue;
            // The player is in line: the bomb slides if the cell next to it is free.
            uint16_t next = uint16_t(from + line.step);
            p.overflow = sum_overflows(line.step, from);
            uint16_t tile = wram::tile(next);
            if ((tile & kSolid) || tile == kBombTile || next == player_cell) break;
            p.how = BombPlay::How::Kicked;
            if (auto o = bomb_object(bomb, p.how)) {
                slide(*o, line.heading);
                finish_bomb_object(*o, bomb, kSlidingBomb);
            }
            return p;
        }
    }
    return p;
}

BombPlay Enemy::detonate_bomb(uint16_t bomb) const {
    BombPlay p{BombTrick::Detonate, BombPlay::How::Unseen, std::nullopt};
    if (player_absent()) {
        p.how = BombPlay::How::PlayerAbsent;
        return p;
    }
    bombs::Bomb b(bomb);
    const uint16_t from = b.cell();
    if (from == u16(Cell)) {
        p.how = BombPlay::How::OnBoss;
        return p;
    }
    const uint16_t reach = uint8_t(b.range() + 1) & kReachMask;    // (0: 65536 cells)
    // The first spawned object in its reach spares it; then the player sets it off.
    for (bool player : {false, true}) {
        const uint16_t target = Object(player ? kPlayer1 : kFirstSpawned).u16(Cell);
        for (const BombLine &line : kBombLines) {
            uint16_t at = from, n = reach;
            do {
                p.overflow = sum_overflows(at, line.step);
                at = uint16_t(at + line.step);
                if (at != target) continue;
                if (!player) {
                    p.how = BombPlay::How::Spared;
                    return p;
                }
                b.fuse() = 1;
                p.how = BombPlay::How::Detonated;
                return p;
            } while (--n);
        }
    }
    return p;
}

std::optional<Object> Enemy::bomb_object(uint16_t bomb, BombPlay::How &how) const {
    bombs::Bomb b(bomb);
    if (b.fuse() < kLatestFuse) {
        how = BombPlay::How::FuseLow;
        return std::nullopt;
    }
    auto o = Object::allocate();
    if (!o) {
        how = BombPlay::How::NoSlot;
        return std::nullopt;
    }
    o->clear();
    b.state() = uint16_t(b.state() | bombs::state::Frozen);
    const uint16_t cell = b.cell();
    stage::Map::restore(cell, b.gfx());
    o->u16(State) = kLiveState;
    o->u16(Flags) = kDroppedFlags;
    o->u16(Cell) = cell;
    o->u16(off_target) = cell;
    stage::CellCentre at = stage::Map::centre(cell);
    o->u16(X) = at.x;
    o->u16(Y) = at.y;
    return o;
}

void Enemy::slide(const Object &o, Heading heading) {
    o.u16(off_step) = throw_step(heading);
    bool across = heading == Heading::Right || heading == Heading::Left;
    o.u16(across ? XSpeed : YSpeed) = kSlideSpeed;
    uint16_t state = uint16_t(o.u16(State) & ~(RunsLeft | RunsUp));
    if (heading == Heading::Left) state |= RunsLeft;
    if (heading == Heading::Up) state |= RunsUp;
    o.u16(State) = state;
}

void Enemy::finish_bomb_object(const Object &o, uint16_t bomb, uint16_t kind) const {
    o.u16(kNormalPalette) = u16(kNormalPalette);
    o.u16(kPalette) = u16(kNormalPalette);
    o.u16(Kind) = kind;
    o.u16(kFrameCount) = u16(kFrameCount);
    o.u16(AnimNumber) = kBombObjectAnim;
    for (uint16_t i = 0; i < 3; i++) o.u8(AiRoutine + i) = u8(AiRoutine + i);
    o.u16(kCarriedWord) = bomb;
    bombs::Bomb(bomb).clear_blast_map();
}

// The hunt of a mini-boss (C1:7755 and under it): from the centre of each cell it heads for the
// player along the axis it is further away on, flees along a corridor out of blasts, and lays its
// bombs on the way. The state of the hunt is the stage's (one mini-boss at a time).
namespace {
constexpr uint32_t kHuntCleared = 0x7E5D9E;     // a word every decision clears
constexpr uint32_t kHuntWay = 0x7E5DAA;         // the heading it decided on
constexpr uint32_t kHuntState = 0x7E5DAC;       // the bits below
constexpr uint16_t kCornered = 0x4000;          // no way on: it stands (or tries the player's other side)
constexpr uint16_t kFleeing = 0x8000;           // in a blast or on a bomb: it looks for a corridor out
constexpr uint16_t kInCorridor = 0x2000;        // ... it walks one
constexpr uint16_t kHuntKeep = 0x0FFF;          // what a corridor walk keeps when it ends
constexpr uint32_t kTowardsPlayer = 0x7E5DB0;   // the heading towards the player on the further axis
constexpr uint32_t kTowardsPlayerX = 0x7E5DB2;  // ... along x
constexpr uint32_t kTowardsPlayerY = 0x7E5DB4;  // ... along y
constexpr uint32_t kRunRight = 0x7E5DA0, kRunLeft = 0x7E5DA2, kRunUp = 0x7E5DA4, kRunDown = 0x7E5DA6;
// The corridors out (C1:7CA9-7EB5): a word of flags (bit 15: it leads out; bit 1: a side exit,
// bit 0: on the second side) and the cells to its end.
struct Corridor { Heading heading; uint32_t flags, length; uint16_t step, side1, side2; bool bounded; };
constexpr Corridor kRightCorridor{Heading::Right, 0x7E5DB8, 0x7E5DBA, 0x0002, 0xFF80, 0x0080, false};
constexpr Corridor kLeftCorridor{Heading::Left, 0x7E5DBC, 0x7E5DBE, 0xFFFE, 0xFF80, 0x0080, false};
constexpr Corridor kUpCorridor{Heading::Up, 0x7E5DC0, 0x7E5DC2, 0xFF80, 0xFFFE, 0x0002, true};
constexpr Corridor kDownCorridor{Heading::Down, 0x7E5DC4, 0x7E5DC6, 0x0080, 0xFFFE, 0x0002, false};
constexpr uint16_t kLeadsOut = 0x8000, kSideExit = 0x0002, kSecondSide = 0x0001;
constexpr uint32_t kCorridorWay = 0x7E5DC8;     // the corridor it walks
constexpr uint32_t kCorridorFlags = 0x7E5DCA;   // ... its flags
constexpr uint16_t kWallTile = 0x0E, kBarsBombs = 0x0040;
constexpr uint16_t kBombCountdown = 0xEC;       // frames of free way to its next bomb ($FFFF: reload)
constexpr uint16_t kBombInterval = 0xEA;
constexpr uint16_t kBombsLeft = 0xF1;           // byte
constexpr uint16_t kBombRange = 0xF2;           // byte
constexpr uint16_t kBombsOut = 0xF8;            // byte
constexpr HeadingAnims kStandAnims{0x02, 0x06, 0x04, 0x00};
constexpr uint16_t kOccupyingKind = 0x0100, kOccupyingType = 0x29;
constexpr uint16_t kFirstObject = 0x8400;       // objects from here on can occupy a cell
// A bomb a mini-boss lays (C1:81BB).
constexpr uint16_t kLaidState = 0x8800, kLaidFuse = 0x48, kLaidOwner = 1, kLaidTimer = 1, kLaidAttr = 0x10;
bool free_cell(uint16_t cell) {
    uint16_t tile = wram::tile(cell);
    return !(tile & kSolid) && tile != kBombTile && !wram::blast_map(cell);
}
// The side cells of a corridor: also tile 1 stops it.
bool side_open(uint16_t cell) {
    uint16_t tile = wram::tile(cell);
    return tile != kBombTile && tile != kFlameTile && !(tile & kSolid) && !wram::blast_map(cell);
}
}  // namespace

HuntStep Enemy::hunt_step() const {
    HuntStep step{};
    keep_to_lane();
    uint16_t tile = wram::tile(u16(off_target));
    if (tile == kBombTile || (tile & kSolid)) {
        stop_at_cell_centre();
        u16(off_target) = u16(Cell);
        step.how = HuntStep::How::Blocked;
    } else if (u16(Cell) != u16(off_target)) {
        step.how = HuntStep::How::Walking;
        return step;
    } else {
        step.tolerance = rom::enemy_centre_tolerance(u16(off_speed));
        if (!near_cell_centre(step.tolerance)) {
            step.how = HuntStep::How::OffCentre;
            return step;
        }
        step.how = HuntStep::How::Decided;
    }
    step.corner = decide_hunt();
    step.after = after_hunt_step();
    return step;
}

std::optional<BombLay> Enemy::decide_hunt() const {
    wram::u16(kHuntCleared) = 0;
    if (!(wram::u16(kHuntState) & (kCornered | kFleeing))) {
        aim_hunt();
        pick_hunt_way();
    }
    uint16_t state = wram::u16(kHuntState);
    if (state & kCornered) return escape();
    if (state & kFleeing) {
        flee();
        return std::nullopt;
    }
    if (u16(off_heading) == wram::u16(kHuntWay)) {
        u16(off_target) = uint16_t(u16(Cell) + u16(off_step));
        return std::nullopt;
    }
    stop_at_cell_centre();
    head(way_of(wram::u16(kHuntWay)));
    return std::nullopt;
}

void Enemy::aim_hunt() const {
    uint16_t dx = uint16_t(u16(X) - Object(kPlayer1).u16(X));
    uint16_t towards_x = uint16_t(Heading::Left);
    if (dx & 0x8000) {
        dx = uint16_t(-dx);
        towards_x = uint16_t(Heading::Right);
    }
    wram::u16(kTowardsPlayerX) = towards_x;
    uint16_t dy = uint16_t(u16(Y) - Object(kPlayer1).u16(Y));
    uint16_t towards_y = uint16_t(Heading::Up);
    if (dy & 0x8000) {
        dy = uint16_t(-dy);
        towards_y = uint16_t(Heading::Down);
    }
    wram::u16(kTowardsPlayerY) = towards_y;
    uint16_t way = dy >= dx ? towards_y : towards_x;
    wram::u16(kTowardsPlayer) = way;
    wram::u16(kHuntWay) = way;
}

void Enemy::pick_hunt_way() const {
    wram::u16(kHuntState) = 0;
    const uint16_t cell = u16(Cell);
    measure_runs(cell);
    if (free_cell(uint16_t(cell + step_of(wram::u16(kTowardsPlayer))))) return;
    uint16_t other = wram::u16(kTowardsPlayerX);
    if (other == wram::u16(kTowardsPlayer)) other = wram::u16(kTowardsPlayerY);
    if (free_cell(uint16_t(cell + step_of(other)))) {
        wram::u16(kHuntWay) = other;
        return;
    }
    if (!wram::blast_map(cell) && wram::tile(cell) != kBombTile) {
        stand_still();
        wram::u16(kHuntState) = kCornered;
        u16(kBombCountdown) = 0xFFFF;
        return;
    }
    wram::u16(kHuntState) = kFleeing;
}

uint16_t Enemy::step_of(uint16_t heading) {
    return (heading & uint16_t(Heading::Right)) ? 0x0002
         : (heading & uint16_t(Heading::Left))  ? 0xFFFE
         : (heading & uint16_t(Heading::Down))  ? 0x0080
                                                : 0xFF80;
}

void Enemy::measure_runs(uint16_t cell) {
    struct Run { uint32_t count; uint16_t step; };
    for (Run r : {Run{kRunUp, 0xFF80}, Run{kRunDown, 0x0080}, Run{kRunRight, 0x0002}, Run{kRunLeft, 0xFFFE}}) {
        wram::u16(r.count) = 0;
        for (uint16_t at = uint16_t(cell + r.step); !wram::blast_map(at) && !(wram::tile(at) & kSolid);
             at = uint16_t(at + r.step))
            wram::u16(r.count) = uint16_t(wram::u16(r.count) + 1);
    }
}

void Enemy::stand_still() const {
    stop_at_cell_centre();
    u16(AnimNumber) = heads(Heading::Right) ? kStandAnims.right
                    : heads(Heading::Left)  ? kStandAnims.left
                    : heads(Heading::Down)  ? kStandAnims.down
                                            : kStandAnims.up;
    u16(Timer) = 0;
    u16(AnimFlags) &= uint16_t(~kRestartAnim);
}

Heading Enemy::way_of(uint16_t bits) {
    return (bits & uint16_t(Heading::Right)) ? Heading::Right
         : (bits & uint16_t(Heading::Left))  ? Heading::Left
         : (bits & uint16_t(Heading::Down))  ? Heading::Down
                                             : Heading::Up;
}

void Enemy::head(Heading heading) const {
    u16(off_heading) = uint16_t(heading);
    u16(AnimNumber) = heading_anim(kChaseAnims, heading);
    uint16_t step = step_of(uint16_t(heading));
    u16(off_step) = step;
    u16(off_target) = uint16_t(u16(Cell) + step);
    stage::CellCentre at = stage::Map::centre(u16(Cell));
    u16(X) = at.x;
    u16(Y) = at.y;
    u16(AnimFlags) &= uint16_t(~kRestartAnim);
    set_velocity();
}

std::optional<BombLay> Enemy::corner_check() const {
    const uint16_t cell = u16(Cell);
    uint16_t walls = 0;
    for (uint16_t step : {uint16_t(0x0002), uint16_t(0xFFFE), uint16_t(0x0080), uint16_t(0xFF80)}) {
        uint16_t tile = wram::tile(uint16_t(cell + step));
        if ((tile & kSolid) || tile == kBombTile) walls++;
    }
    if (walls == 3) return lay_bomb();
    return std::nullopt;
}

std::optional<BombLay> Enemy::escape() const {
    std::optional<BombLay> corner = corner_check();
    const uint16_t cell = u16(Cell);
    if (wram::tile(cell) == kBombTile || wram::blast_map(cell)) {
        wram::u16(kHuntState) = kFleeing;
        flee();
        return corner;
    }
    uint16_t way = wram::u16(kTowardsPlayerX);
    if (!free_cell(uint16_t(cell + step_of(way)))) {
        way = wram::u16(kTowardsPlayerY);
        if (!free_cell(uint16_t(cell + step_of(way)))) return corner;
    }
    wram::u16(kHuntWay) = way;
    wram::u16(kHuntState) = wram::u16(kHuntState) & uint16_t(~kCornered);
    stop_at_cell_centre();
    u16(kBombCountdown) = 1;
    head(way_of(way));
    return corner;
}

void Enemy::flee() const {
    uint16_t state = wram::u16(kHuntState);
    if (!(state & kInCorridor)) {
        find_corridor();
        return;
    }
    if (wram::u16(kCorridorFlags) & kSideExit) take_side_exit();
    wram::u16(kHuntState) = wram::u16(kHuntState) & kHuntKeep;
}

void Enemy::find_corridor() const {
    const Corridor *order[] = {&kRightCorridor, &kLeftCorridor, &kUpCorridor, &kDownCorridor};
    for (const Corridor *c : order) scan_corridor(c->flags, c->length, c->step, c->side1, c->side2, c->bounded);
    const Corridor *ways[] = {&kRightCorridor, &kLeftCorridor, &kDownCorridor, &kUpCorridor};
    for (const Corridor *c : ways) {
        if (!(wram::u16(c->flags) & kLeadsOut)) continue;
        wram::u16(kHuntState) = wram::u16(kHuntState) | kInCorridor;
        walk_corridor(c->heading, c->flags, c->length, c->step);
        return;
    }
    stand_still();
    wram::u16(kHuntState) = kCornered;
}

void Enemy::scan_corridor(uint32_t flags, uint32_t length, uint16_t step, uint16_t side1, uint16_t side2,
                          bool bounded) const {
    wram::u16(flags) = 0;
    wram::u16(length) = 0;
    for (uint16_t at = u16(Cell);;) {
        at = uint16_t(at + step);
        if (bounded && at >= kMapSize) return;
        uint16_t tile = wram::tile(at);
        if (tile == kWallTile || tile == kBombTile || tile == kFlameTile || (tile & kSolid)) return;
        wram::u16(length) = uint16_t(wram::u16(length) + 1);
        if (!wram::blast_map(at)) {
            wram::u16(flags) = uint16_t(wram::u16(flags) | kLeadsOut);
            return;
        }
        if (side_open(uint16_t(at + side1))) {
            wram::u16(flags) = uint16_t((wram::u16(flags) | kLeadsOut | kSideExit) & ~kSecondSide);
            return;
        }
        if (side_open(uint16_t(at + side2))) {
            wram::u16(flags) = uint16_t(wram::u16(flags) | kLeadsOut | kSideExit | kSecondSide);
            return;
        }
    }
}

void Enemy::walk_corridor(Heading heading, uint32_t flags, uint32_t length, uint16_t step) const {
    if (u16(off_heading) != uint16_t(heading)) stop_at_cell_centre();
    head(heading);
    u16(off_target) = uint16_t(u16(Cell) + wram::u16(length) * step);    // (a length of 0: 65536 steps)
    wram::u16(kCorridorWay) = uint16_t(heading);
    wram::u16(kCorridorFlags) = wram::u16(flags);
}

void Enemy::take_side_exit() const {
    stop_at_cell_centre();
    bool second = wram::u16(kCorridorFlags) & kSecondSide;
    if (wram::u16(kCorridorWay) < uint16_t(Heading::Down))
        head(second ? Heading::Down : Heading::Up);
    else
        head(second ? Heading::Right : Heading::Left);
}

WayAhead Enemy::way_ahead() const {
    WayAhead way{};
    uint16_t at = u16(Cell);
    for (int n = 0; n < 2; n++) {
        way.overflow = sum_overflows(u16(off_step), at);
        at = uint16_t(at + u16(off_step));
        way.cell = at;
        way.tile = wram::tile(at);
        way.blocked = true;
        if (way.tile == kBombTile) way.by = WayAhead::By::Bomb;
        else if (way.tile == kFlameTile) way.by = WayAhead::By::Flame;
        else if (way.tile & kSolid) way.by = WayAhead::By::Solid;
        else if ((way.blast = wram::blast_map(at))) way.by = WayAhead::By::Blast;
        else way.blocked = false;
        if (way.blocked) return way;
    }
    return way;
}

HuntAfter Enemy::after_hunt_step() const {
    HuntAfter after{};
    after.way = way_ahead();
    if (after.way.blocked) {
        after.how = HuntAfter::How::Blocked;
        return after;
    }
    uint16_t count = u16(kBombCountdown);
    if (count) {
        if (count & 0x8000) {
            count = u16(kBombInterval);
            u16(kBombCountdown) = count;
        }
        count--;
        if (count) {
            u16(kBombCountdown) = count;
            after.how = HuntAfter::How::Counting;
            after.count = count;
            return after;
        }
    }
    after.how = HuntAfter::How::Laying;
    after.lay = lay_bomb();
    return after;
}

BombLay Enemy::lay_bomb() const {
    BombLay lay{};
    if (u16(off_action)) {
        lay.how = Lay::Busy;
        return lay;
    }
    if (!u8(kBombsLeft)) {
        lay.how = Lay::NoBombs;
        return lay;
    }
    const uint16_t cell = u16(Cell);
    lay.tile = wram::tile(cell);
    if (lay.tile & kBarsBombs) {
        lay.how = Lay::Barred;
        return lay;
    }
    for (lay.position = 0;; lay.position += 2) {
        uint16_t o = wram::u16(wram::addr::ObjectList + lay.position);
        if (o == kListEnd) break;
        if (o < kFirstObject) continue;
        lay.looked_at = o;
        uint16_t kind = Object(o).u16(Kind);
        if (!(kind & kOccupyingKind) && (kind & 0x3F) != kOccupyingType) continue;
        lay.matched = true;
        if (Object(o).u16(Cell) == cell) {
            lay.how = Lay::Occupied;
            lay.found_cell = cell;
            return lay;
        }
    }
    u16(kBombCountdown) = u16(kBombInterval);
    u8(kBombsLeft) = uint8_t(u8(kBombsLeft) - 1);
    u8(kBombsOut) = uint8_t(u8(kBombsOut) + 1);
    uint16_t gfx = note_gfx_cell();
    auto bomb = bombs::Bomb::allocate();
    if (!bomb) {
        lay.how = Lay::NoSlot;
        return lay;
    }
    uint32_t base = bomb->base();
    bomb->state() = kLaidState;
    bomb->gfx() = gfx;
    bomb->cell() = cell;
    wram::u16(base + bombs::off::Fuse) = kLaidFuse;
    wram::u16(base + bombs::off::Timer) = kLaidTimer;
    bomb->range() = u8(kBombRange);
    bomb->owner() = kLaidOwner;
    wram::u16(base + bombs::off::Attr) = kLaidAttr;
    for (bombs::Side side : {bombs::Side::Up, bombs::Side::Down, bombs::Side::Left, bombs::Side::Right})
        bomb->extend(side);
    wram::tile(cell) = kBombTile;
    lay.how = Lay::Laid;
    return lay;
}

// The frame of the mini-bosses around their hunt (C1:6B4D, 6BF4, 6CDE, 6D96).
namespace {
constexpr uint32_t kLingerCount = 0x7E5E22;     // frames on one cell
constexpr uint32_t kLingerCell = 0x7E5E24;      // ... that cell
constexpr uint32_t kLingerMark = 0x7E5E26;      // the cell it marked (0: none)
constexpr uint16_t kLingerLimit = 0xC0;
constexpr uint16_t kMarked = 0xFFFF;            // BlastMap: a blast reaches it
constexpr int16_t kBorderReach = 6;             // px the border looks reach
constexpr uint16_t kBorderTile = 0xC6;
constexpr uint16_t kHuntFields[] = {0x4A, 0x4C, 0x4E, 0x6C, 0x6E, 0xAC, 0xAE, 0xBA, 0xBC, 0xBE};
constexpr uint16_t kMoveBlock = 0xC0, kMoveBlockEnd = 0xE0;     // +$C0..$DF
constexpr uint16_t kNotLiftable = 0x5100;       // bomb state: exploding, frozen, ...
constexpr uint16_t kLiftable = 0x0800;          // bomb state: it may be lifted
constexpr uint8_t kLiftFuse = 2;                // a bomb with fewer fuse ticks is left alone
constexpr uint16_t kTouchCleared[] = {0xD0, 0xC0, 0x68, 0xDA};
constexpr uint16_t kHeldFields = 0xBA, kHeldWords = 0x13;      // [$97]+$BA.. (19 words)
}  // namespace

void Enemy::reset_hunt() const {
    for (uint16_t f : kHuntFields) u16(f) = 0;
    for (uint16_t f = kMoveBlock; f < kMoveBlockEnd; f += 2) u16(f) = 0;
}

Linger Enemy::linger() const {
    Linger l{};
    if (has(Move::Hurt)) {
        l.how = Linger::How::Hurt;
        return l;
    }
    const uint16_t cell = u16(Cell);
    if (cell != wram::u16(kLingerCell)) {
        l.left = wram::u16(kLingerCell);
        wram::u16(kLingerCell) = cell;
        wram::u16(kLingerCount) = 0;
        l.how = Linger::How::Moved;
        l.mark = wram::u16(kLingerMark);
        if (l.mark) wram::blast_map(l.mark) = 0;
        return l;
    }
    l.count = uint16_t(wram::u16(kLingerCount) + 1);
    wram::u16(kLingerCount) = l.count;
    if (l.count < kLingerLimit) {
        wram::u16(kLingerMark) = 0;
        l.how = Linger::How::Counting;
        return l;
    }
    l.mark = wram::u16(kLingerMark);
    if (l.mark) {
        l.how = Linger::How::Marked;
        return l;
    }
    wram::u16(kLingerMark) = cell;
    wram::blast_map(cell) = kMarked;
    l.how = Linger::How::Marking;
    return l;
}

BorderLook Enemy::look_for_border() const {
    struct Look { int16_t dx, dy; };
    BorderLook look{};
    for (Look l : {Look{kBorderReach, 0}, Look{int16_t(-kBorderReach), 0}, Look{0, int16_t(-kBorderReach)},
                   Look{0, kBorderReach}}) {
        look.x = uint16_t(u16(X) + l.dx);
        look.y = uint16_t(u16(Y) + l.dy);
        stage::TileUnder under = stage::Map::tile_under(look.x, look.y);
        look.tile = under.tile;
        look.index = under.index;
        look.looks++;
        if (look.tile == kBorderTile) {
            look.touched = true;
            break;
        }
    }
    if (!look.touched) return look;
    stop_on_cell_centre();
    for (uint16_t f : kTouchCleared) u16(f) = 0;
    u16(off_target) = u16(Cell);
    const uint32_t held = wram::u16(0x97) | uint32_t(wram::u8(0x99)) << 16;    // (what [$97] points at)
    for (uint16_t i = 0; i < kHeldWords; i++) wram::u16(held + kHeldFields + 2 * i) = 0;
    return look;
}

BombContact Enemy::lift_contact() const {
    BombContact c{};
    uint16_t action = u16(off_action);
    if (action) {
        if (action == kCarries) {
            c.how = BombContact::How::Carrying;
            c.throwing = throw_tick();
        } else {
            c.how = BombContact::How::Busy;
        }
        return c;
    }
    if (has(Move::Hurt)) {
        c.how = BombContact::How::Hurt;
        return c;
    }
    const uint16_t cell = u16(Cell);
    c.tile = wram::tile(cell);
    if (c.tile != kBombTile) {
        c.how = BombContact::How::NoBomb;
        return c;
    }
    wram::u8(0x99) = 0x7F;
    c.miss = BombContact::Miss::None;
    for (c.position = 0;; c.position += 2) {
        wram::u16(0x50) = c.position;
        uint16_t bomb = wram::u16(wram::addr::BombList + c.position);
        if (bomb == kListEnd) break;
        wram::u16(0x97) = bomb;
        bombs::Bomb b(bomb);
        if (b.fuse() < kLiftFuse) c.miss = BombContact::Miss::Fuse;
        else if (b.state() & kNotLiftable) c.miss = BombContact::Miss::Busy;
        else if (!(b.state() & kLiftable)) c.miss = BombContact::Miss::NotLive;
        else if (b.cell() != cell) c.miss = BombContact::Miss::Elsewhere;
        else {
            pick_up(bomb);
            c.how = BombContact::How::Lifted;
            return c;
        }
    }
    c.how = BombContact::How::NotFound;
    return c;
}

IntroTick Enemy::intro_tick() const {
    IntroTick t{};
    if (!wram::u16(kIntroRunning)) return t;
    t.running = true;
    update_tile();
    flash();
    t.walk = walk_in();
    return t;
}

MiniBossTick Enemy::update_mini_boss(MiniBoss kind) const {
    MiniBossTick t{};
    t.kind = kind;
    t.intro = intro_tick();
    if (t.intro.running) {
        t.how = MiniBossTick::How::Intro;
        return t;
    }
    t.head = flame_and_tick();
    if (kind == MiniBoss::Lifter) t.contact = lift_contact();
    else t.plays = play_bombs();
    t.linger = linger();
    t.border = look_for_border();
    if (kind == MiniBoss::Lifter && u16(off_action)) {
        t.how = MiniBossTick::How::Busy;
        return t;
    }
    if (has(Move::Hurt)) {
        if (!has(Move::Recovered)) {
            t.how = MiniBossTick::How::Hurt;
            return t;
        }
        set_move_flags(Move::None);         // (the original keeps bits 14-15 first, then clears all)
        stop_on_cell_centre();
        reset_hunt();
        t.recovered = true;
    }
    if (has(Move::Moving)) {
        t.how = MiniBossTick::How::Hunting;
        t.hunt = hunt_step();
        return t;
    }
    t.how = MiniBossTick::How::Wandering;
    t.walk = wander();
    return t;
}

}  // namespace enemy
