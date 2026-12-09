#include "enemies.hpp"

#include "bombs.hpp"
#include "bridge.hpp"
#include "dead_scratch.h"
#include "rom.hpp"
#include "sound.hpp"
#include "stage.hpp"
#include "tiles.hpp"

extern "C" {
#include "hook.h"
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

bool Enemy::drop_carried() const {
    auto dropped = Object::allocate();
    if (!dropped) return false;
    dropped->clear();
    set_move_flags(move_flags() | Move::Dropped);
    dropped->u16(State) = kLiveState;
    dropped->u16(Flags) = kDroppedFlags;
    dropped->u16(X) = u16(X);
    dropped->u16(Y) = uint16_t(uint16_t(u16(Y) - kRowHeight) & wram::u16(kCoordinateMask));
    copy_carried_tiles(*dropped);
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
    uint16_t heading = u16(off_heading);
    dropped.u16(off_heading) = heading;
    dropped.u16(kCarriedWord) = u16(kCarriedWord);
    uint32_t table = rom::carried_tile_table();
    uint16_t row = uint16_t(heading << 2);
    for (uint16_t i = 0; i < 3; i++) {
        uint8_t b = wram::rom8(table + row + i);
        wram::u8(kDropTiles + 2 * i) = b;
        dropped.u8(kCarriedTiles + i) = b;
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
        if (kind == uint16_t(EnemyType::Type96)) {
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
    bridge::object_move(ptr());
    bridge::object_drift(ptr());
    bridge::object_flash_tick(ptr());
    update_tile();
}

}  // namespace enemy

// ---------------------------------------------------------------------------------------------
// The hook adapters: the enemy is in [$6A]. Only the carry flag is the original's where the asm
// callers branch on it; their other registers are not read.
namespace {
inline enemy::Enemy current() { return enemy::Enemy(wram::u16(0x6A)); }
// The enemy direct-page words an original routine writes as temporaries, and so leaves dead: the
// centre tolerance $52 (DEAD_ENEMIES) and the cell word $5E (DEAD_ENEMY_CELL). Only those the
// routine writes are dead after it: an asm caller can keep its own value there across the call
// (C1:9A2E keeps $52 and $5E across C1:9BFB).
enum class Scratch : unsigned { None = 0, Tolerance = 1, Cell = 2, Both = 3 };
inline void poison(Scratch s) {
    if (unsigned(s) & unsigned(Scratch::Tolerance)) dead_scratch_poison(DEAD_ENEMIES);
    if (unsigned(s) & unsigned(Scratch::Cell)) dead_scratch_poison(DEAD_ENEMY_CELL);
}
inline void done(bool carry = false, Scratch written = Scratch::None) {
    poison(written);
    SetFlag(FC, carry);
    Ret_RTL();
}
// The asm callers of the cell-centre routines go on with the centre of the enemy's cell that the
// original left in the direct page: $40 = the cell, $42 / $44 = its pixel centre (C0:EE1C).
// TODO(enemies): goes when the types that read it are converted.
inline void leave_cell_centre_of(uint16_t cell) {
    stage::CellCentre at = stage::Map::centre(cell);
    wram::u16(0x40) = cell;
    wram::u16(0x42) = at.x;
    wram::u16(0x44) = at.y;
}
inline void leave_cell_centre(const enemy::Enemy &e) {
    uint16_t cell = e.u16(Object::Cell);
    stage::CellCentre at = stage::Map::centre(cell);
    wram::u16(0x40) = cell;
    wram::u16(0x42) = at.x;
    wram::u16(0x44) = at.y;
}
}  // namespace

// ---------------------------------------------------------------------------------------------
// Damage and death. The callers in asm may read the registers these leave (A, X, Y and the flags
// as the last instruction of the original left them); each routine below leaves them so.
namespace {
using enemy::AnimFlag;
using enemy::Enemy;
using enemy::Blow;
using enemy::EnemyType;

constexpr uint16_t kMove = 0xC0;              // Enemy::off_move
constexpr uint16_t kMountFlag = 0xBE;         // the words C1:1E6F reads (enemy::Enemy::stun)
constexpr uint16_t kStunGuard = 0xD0;
constexpr uint16_t kStunGuardCount = 0x000F;
constexpr uint16_t kHitPoints = 0x43;         // byte (enemy::Enemy::take_hit)
constexpr uint8_t kHitPointsMask = 0x7F;
constexpr uint16_t kAction = 0x50;            // Enemy::off_action
constexpr uint16_t kKind = 0x44;              // Enemy::off_kind
constexpr uint16_t kBurstWord = 0x41;         // the byte the burst sound is looked up by

inline bool is_kind(const Enemy &e, EnemyType t) { return e.u16(Object::Kind) == uint16_t(t); }
inline bool is_shooter_or_teleporter(const Enemy &e) {
    return is_kind(e, EnemyType::Shooter) || is_kind(e, EnemyType::Teleporter);
}

// A = the move flags, Y = their offset, N/Z from them (the last instruction of the recovery and
// of the hurt routine).
void regs_move_flags(const Enemy &e) {
    Cpu *c = g_cpu;
    uint16_t v = e.u16(kMove);
    c->a = v;
    c->y = kMove;
    SetNZ16(v);
}

// What dropping a carried object leaves in the direct page: the allocation scratch ($20, $7F-$81,
// $85-$87) and, when it found a slot, the tile-table scratch ($40-$42, $58). Both are dead
// afterwards (game_dead.inc); the watch notes before the call whether a drop is possible.
struct DropWatch {
    bool slot;
    uint16_t y;
    explicit DropWatch(const Enemy &e) : slot(Object::allocate().has_value()), y(e.u16(Object::Y)) {}
    // `attempted`: the call went as far as dropping. A drop that found a slot leaves the overflow
    // flag of the subtraction that put the object one row up.
    void finish(bool attempted = true) const {
        if (!attempted) return;
        dead_scratch_poison(DEAD_ALLOC);
        if (!slot) return;
        dead_scratch_poison(DEAD_DROP);
        uint16_t up = uint16_t(y - 0x10);
        SetFlag(FV, ((y ^ 0x10) & (y ^ up) & 0x8000) != 0);
    }
};

// C1:5177
void regs_let_go(const Enemy &e, bool had_something) {
    Cpu *c = g_cpu;
    if (!had_something) {
        c->y = kAction;
        c->a = 0;
        SetNZ16(0);
        return;
    }
    uint16_t anim = e.u16(Object::AnimNumber);
    c->a = anim;
    c->x = anim;
    c->y = Object::AnimNumber;
    SetNZ16(anim);
    SetFlag(FC, true);
}

// C1:5028
void regs_die(const Enemy &e, bool shooter, uint16_t score_before) {
    Cpu *c = g_cpu;
    if (shooter) {
        uint16_t cell = e.u16(Object::Cell);
        uint16_t item = wram::cell_item(cell);
        c->y = Object::Cell;
        c->x = cell;
        c->a = item;
        SetFlag(FC, true);
        SetNZ16(item);
        return;
    }
    uint16_t kind = e.u16(kKind);
    uint16_t add = rom::enemy_score(kind);
    uint32_t sum = uint32_t(add) + score_before;
    uint16_t result = uint16_t(sum);
    c->y = kKind;
    c->x = kind;
    c->a = result;
    SetFlag(FC, sum > 0xFFFF);
    SetFlag(FV, (~(add ^ score_before) & (add ^ sum) & 0x8000) != 0);
    SetNZ16(result);
}

// C1:4FFB
void regs_death_animation(const Enemy &e) {
    Cpu *c = g_cpu;
    uint16_t anim = e.u16(Object::AnimNumber);
    c->a = anim;
    c->x = e.u16(kKind);
    c->y = Object::AnimNumber;
    SetNZ16(anim);
}

// C1:4F6A: `queued` is the sound the burst queued, `carry` what the sound queue left in the carry.
// `x` is the index of the sound (the accumulator was loaded with 7 just before it was moved).
void regs_end_dying(const std::optional<sound::Command> &queued, bool carry, uint16_t x) {
    Cpu *c = g_cpu;
    if (!queued) {
        c->y = Object::Flags;
        SetFlag(FC, false);
        // A is the first player's flags if it is absent, 0 once the signal has been given.
        uint16_t player = wram::u16(wram::addr::Player1);
        c->a = (player & 0x0800) ? player : 0;
        if (player & 0x0800) {                    // lda, then `bit #$0800` (Z only): N is the player's bit 15
            SetFlag(FN, player & 0x8000);
            SetFlag(FZ, 0);
        } else {
            SetNZ16(0);                           // the last load was `lda #0`
        }
        return;
    }
    // The burst sound goes through the queue, which leaves the command in $40/$42.
    wram::u8(0x40) = queued->port0;
    wram::u8(0x41) = queued->port1;
    SetFlag(FC, carry);
    c->x = x;
    c->a = 6;
    c->y = 6;
    SetNZ16(6);                                   // (the last load was the palette, 6)
}

// C1:50EE
void regs_dying(const Enemy &e) {
    Cpu *c = g_cpu;
    uint16_t flags = e.u16(Object::Flags);
    c->a = uint16_t((flags & 0xFF00) | 0xFF);
    c->y = 0xB9;
    SetNZ8(0xFF);
    SetM8(0);
}

inline void leave(Scratch written = Scratch::None) {
    poison(written);
    Ret_RTL();
}
}  // namespace

extern "C" void Enemy_HurtDone(void) {
    Enemy e = current();
    e.recover();
    regs_move_flags(e);
    leave();
}

extern "C" void Enemy_HurtStop(void) {
    Enemy e = current();
    bool had = e.u16(kAction) != 0;
    DropWatch drop(e);
    bool dropping = e.drops_carried();
    e.let_go();
    regs_let_go(e, had);
    drop.finish(dropping);
    leave();
}

extern "C" void Enemy_Hurt(void) {
    Enemy e = current();
    uint16_t kind = e.u16(Object::Kind);
    bool let_go = (kind == uint16_t(EnemyType::CarrierA) || kind == uint16_t(EnemyType::CarrierB)) &&
                  e.u16(kAction) != 0;
    uint16_t facing = uint16_t(8 + (e.u16(Object::AnimNumber) & 6));
    DropWatch drop(e);
    bool dropping = let_go && e.drops_carried();
    e.hurt();
    drop.finish(dropping);
    regs_move_flags(e);
    if (let_go) g_cpu->x = facing;
    SetFlag(FC, kind >= uint16_t(EnemyType::CarrierA));
    leave();
}

// C1:1E54 with the enemy in [$82]: the registers of the exit of C1:1E6F or 1EE2 it went through,
// then `clc`. X and V stay.
namespace {
void struck_regs(const Enemy &e, Blow blow) {
    Cpu *c = g_cpu;
    switch (blow) {
    case Blow::Mounted:
    case Blow::AlreadyStunned:                  // lda +$BE (bmi / bit #1: Z clear either way)
        c->a = e.u16(kMountFlag);
        c->y = kMountFlag;
        SetNZ16(c->a);
        break;
    case Blow::Busy:
        c->a = uint16_t(e.u16(kStunGuard) & kStunGuardCount);
        c->y = kStunGuard;
        SetNZ16(c->a);
        break;
    case Blow::Stunned:
    case Blow::Dying:                           // ora #$20 on the flags, then sep / lda #$FF
        regs_dying(e);
        break;
    case Blow::Immune:                          // and #$7F / cmp #$7F
        c->a = kHitPointsMask;
        c->y = kHitPoints;
        SetNZ16(0);
        break;
    case Blow::Shielded:
        c->a = e.u16(kAction);
        c->y = kAction;
        SetNZ16(c->a);
        break;
    case Blow::Wounded: {                       // C1:1F41 left the move flags in A; sep / lda / dec
        uint8_t left = e.u8(kHitPoints);
        c->a = uint16_t((e.u16(kMove) & 0xFF00) | left);
        c->y = kHitPoints;
        SetNZ8(left);
        break;
    }
    }
    SetM8(0);
    SetFlag(FC, false);
}
}  // namespace

extern "C" void Enemy_Struck(void) {
    Enemy e(wram::u16(0x82));
    struck_regs(e, e.struck());
    leave();
}


extern "C" void Enemy_Dying(void) {
    Enemy e = current();
    e.start_dying();
    regs_dying(e);
    leave();
}

extern "C" void Enemy_Die(void) {
    Enemy e = current();
    bool shooter = is_shooter_or_teleporter(e);
    uint16_t score_before = wram::u16(wram::addr::ScoreHundreds);
    e.die();
    regs_die(e, shooter, score_before);
    leave();
}

extern "C" void Enemy_DeathAnimation(void) {
    Enemy e = current();
    e.start_death_animation();
    regs_death_animation(e);
    leave();
}

extern "C" void Enemy_DyingOver(void) {
    Enemy e = current();
    uint16_t index = uint16_t((e.u8(kBurstWord) << 1) & 0xFF);
    uint16_t next = uint16_t(sound::Queue::tail() + 4), head = sound::Queue::head();
    auto queued = e.end_dying();
    regs_end_dying(queued, next >= head, index);
    leave();
}

extern "C" void Enemy_FlameCheck(void) {
    Enemy e = current();
    Cpu *c = g_cpu;
    uint16_t anim_flags = e.u16(Object::AnimFlags), flags = e.u16(Object::Flags);
    uint8_t hit_points = e.u8(0x43), flame = e.u8(Object::Tile);
    uint16_t kind = e.u16(Object::Kind);
    bool let_go = (kind == uint16_t(EnemyType::CarrierA) || kind == uint16_t(EnemyType::CarrierB)) &&
                  e.u16(kAction) != 0;
    uint16_t facing = uint16_t(8 + (e.u16(Object::AnimNumber) & 6));
    DropWatch drop(e);
    bool dropping = let_go && e.drops_carried();
    auto result = e.flame_check();
    drop.finish(dropping && (result == enemy::FlameResult::Wounded || result == enemy::FlameResult::Dying));
    switch (result) {
    case enemy::FlameResult::AlreadyHurt:
        c->y = Object::AnimFlags;
        c->a = anim_flags;
        SetNZ16(anim_flags);
        break;
    case enemy::FlameResult::Flashing:
        c->y = Object::Flags;
        c->a = flags;
        SetNZ16(flags);
        break;
    case enemy::FlameResult::Immune:
        c->y = 0x43;
        c->a = hit_points & 0x7F;
        SetNZ16(uint16_t((hit_points & 0x7F) - 0x7F));
        SetFlag(FC, (hit_points & 0x7F) >= 0x7F);
        break;
    case enemy::FlameResult::NoFlame:
        c->y = Object::Tile;
        c->a = flame;
        SetNZ16(uint16_t(flame - 1));
        SetFlag(FC, flame >= 1);
        break;
    case enemy::FlameResult::Wounded:
    case enemy::FlameResult::Dying: {
        regs_move_flags(e);                       // what the hurt routine left
        if (let_go) c->x = facing;
        SetFlag(FC, kind >= uint16_t(EnemyType::CarrierA));
        if (hit_points <= 1) {
            regs_dying(e);
        } else {
            uint8_t left = uint8_t(hit_points - 1);
            c->y = 0x43;
            c->a = uint16_t((c->a & 0xFF00) | left);
            SetNZ8(left);
            SetM8(0);
        }
        break; }
    }
    leave();
}

extern "C" void Enemy_TimerDone(void) {
    Enemy e = current();
    Cpu *c = g_cpu;
    uint16_t timer = e.u16(Object::Timer), f = e.u16(Object::AnimFlags), kind = e.u16(Object::Kind);
    uint16_t be = e.u16(0xBE);
    uint16_t score_before = wram::u16(wram::addr::ScoreHundreds);
    bool shooter = is_shooter_or_teleporter(e);
    uint16_t index = uint16_t((e.u8(kBurstWord) << 1) & 0xFF);
    uint16_t next = uint16_t(sound::Queue::tail() + 4), head = sound::Queue::head();
    // What the last instruction before the branch left (the flags of the animation word).
    SetFlag(FN, f & 0x8000);
    std::optional<sound::Command> burst;
    switch (e.timer_done(&burst)) {
    case enemy::TimerResult::Running:
        c->y = Object::Timer;
        c->a = timer;
        SetNZ16(uint16_t(timer - 0x0FFF));
        SetFlag(FC, timer >= 0x0FFF);
        break;
    case enemy::TimerResult::Died:
        regs_die(e, shooter, score_before);
        break;
    case enemy::TimerResult::DeathAnimation:
        if (kind == uint16_t(EnemyType::Shooter) || kind == uint16_t(EnemyType::Teleporter)) {
            SetFlag(FC, true);
            SetNZ16(be);
        } else {
            SetNZ16(uint16_t(kind - uint16_t(EnemyType::Teleporter)));
            SetFlag(FC, kind >= uint16_t(EnemyType::Teleporter));
        }
        regs_death_animation(e);
        break;
    case enemy::TimerResult::DyingOver: {
        SetFlag(FZ, false);
        regs_end_dying(burst, next >= head, index);
        break; }
    case enemy::TimerResult::Recovered:
        regs_move_flags(e);
        break;
    }
    leave();
}

extern "C" void Enemy_CommonTick(void) {
    Enemy e = current();
    uint16_t before = e.u16(Object::Cell);
    e.common_tick();
    leave_tile_update_registers(before, e.u16(Object::Cell));
    leave(Scratch::Cell);
}

// ---------------------------------------------------------------------------------------------
// Step 3: the dispatch, the cell notes, the contact with the players and the update loop.

// SBM2_POISON: the scratch a native type routine did not write; the exit's scratch (defined with
// the adapters).
static void poison_type_scratch(const enemy::TypeRun &run);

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
        bridge::dismount_player(p.ptr());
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
    uint16_t offset;
    uint32_t routine = ai_routine(&offset);
    switch (Routine(routine)) {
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
    }
    bridge::run_enemy_ai(ptr(), routine, offset, uint8_t(routine >> 16));
    return std::nullopt;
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
    bridge::object_move(ptr());
    bridge::object_drift(ptr());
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
    bridge::object_drift(ptr());
    bridge::object_flash_tick(ptr());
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
    BlastSpawn spawn{BlastSpawn::How::AlreadyBlasted, 0, 0, std::nullopt, false, false};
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
    // The flame sides; the first takes the carry of the range test (no overflow can be left).
    bombs::AsmFlags flags{full, false};
    for (bombs::Side side : {bombs::Side::Up, bombs::Side::Down, bombs::Side::Left, bombs::Side::Right})
        if (auto last = bomb->extend(side, &flags)) spawn.last_cell = last;
    spawn.how = BlastSpawn::How::Spawned;
    spawn.slot = bomb->ptr();
    spawn.flame_c = flags.c;
    spawn.flame_v = flags.v;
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
    bridge::object_drift(ptr());
    update_tile();
    bridge::object_flash_tick(ptr());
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
    bridge::update_exit_blocked();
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
                bridge::update_other_object(p, index);
                continue;
            }
            if (e.u16(Object::Flags) & kDormantFlag) {
                sleeping = true;
                continue;
            }
            if (auto run = e.dispatch()) poison_type_scratch(*run);
            e.note_cells();
        }
        bridge::animate_object(p);
    }
}
}  // namespace enemy

// ---------------------------------------------------------------------------------------------
// Step 3 adapters: the original's registers on every path (the callers are asm).

namespace {
using enemy::Skip;

// The field the original's test read last, by why the object was passed over.
uint16_t skip_offset(Skip s) {
    switch (s) {
    case Skip::Hidden: case Skip::Sleeping: return Object::Flags;
    case Skip::NeverHurts: case Skip::NotAnEnemy: return Object::Kind;
    case Skip::NotArmed: return 0xD0;
    case Skip::Turned: return 0xBE;
    case Skip::Harmless: return 0x41;
    case Skip::OtherCell: return Object::Cell;
    case Skip::Dying: return Object::AnimFlags;
    }
    return 0;
}
}  // namespace

// C1:64FE: X = where the list scan ended; a hidden enemy ends on `lda #0` of its cleared words.
void note_regs(const Enemy &e, const enemy::Noting &noted) {
    Cpu *c = g_cpu;
    uint16_t kind = e.u16(Object::Kind);
    c->x = noted.index;
    switch (noted.how) {
    case Enemy::Noted::NotListed:
        c->a = 0xFFFF;
        SetNZ16(0);
        SetFlag(FC, 1);
        break;
    case Enemy::Noted::Hidden:
        c->y = Object::Flags;
        c->a = 0;
        SetNZ16(0);
        SetFlag(FC, 1);
        break;
    case Enemy::Noted::HiddenMount:
        c->y = 0xBE;
        c->a = 0;
        SetNZ16(0);
        SetFlag(FC, 1);
        break;
    case Enemy::Noted::Visible:
        c->y = Object::Cell;
        c->a = e.u16(Object::Cell);
        SetNZ16(c->a);
        SetFlag(FC, kind >= uint16_t(EnemyType::Shooter));
        break;
    }
}

extern "C" void Enemy_NoteCells(void) {
    Enemy e = current();
    note_regs(e, e.note_cells());
    leave();
}

extern "C" void Enemy_HarmlessType(void) {
    Cpu *c = g_cpu;
    auto scan = Enemy(wram::u16(0x97)).scan_harmless_types();
    c->y = Object::Kind;
    c->x = scan.end;
    c->a = scan.entry;
    SetNZ16(scan.harmless ? 0 : scan.entry);
    SetFlag(FC, scan.harmless);
    leave(Scratch::Cell);
}

extern "C" void Enemy_OnPlayerCell(void) {
    Cpu *c = g_cpu;
    Enemy who = current();
    auto on = Enemy::on_cell(who.u16(Object::Cell));
    c->x = on.index;
    if (!on.enemy) {
        c->a = 0xFFFF;
        c->y = on.last_skip ? skip_offset(*on.last_skip) : Object::Cell;
        SetNZ16(0);
        SetFlag(FC, 0);
    } else {
        uint16_t f = on.enemy->u16(Object::AnimFlags);
        c->x = on.enemy->scan_harmless_types().end;
        c->y = Object::AnimFlags;
        c->a = f;
        SetFlag(FN, f & 0x8000);
        SetFlag(FZ, 1);
        SetFlag(FC, 1);
    }
    wram::u16(0x40) = who.u16(Object::Cell);         // the cell it looked for (asm callers read it)
    dead_scratch_poison(DEAD_CONTACT);
    leave(Scratch::Cell);
}

extern "C" void Enemy_PlayerContact(void) {
    Cpu *c = g_cpu;
    player::Player p(wram::u16(0x6A));
    uint16_t mode = p.u16(player::off::Mode), state = p.u16(player::off::State);
    uint16_t flags = p.u16(player::off::Flags);
    uint8_t hearts = p.u8(player::off::Hearts);
    auto on = Enemy::on_cell(p.u16(player::off::Cell));
    uint16_t mount = p.u16(player::off::Mount);
    switch (Enemy::touch_player(p)) {
    case enemy::Touch::Ignored:
        if (mode & player::mode::Absent) {
            c->y = player::off::Mode;
            c->a = mode;
            SetNZ16(mode);
        } else if (state & player::state::Offstage) {
            c->y = player::off::Mode;
            c->a = state;
            SetNZ16(state);
        } else if (mode & player::mode::Untouchable) {
            c->y = player::off::Mode;
            c->a = mode;
            SetNZ16(mode);
        } else {
            c->y = player::off::Flags;
            c->a = flags;
            SetNZ16(flags);
        }
        break;
    case enemy::Touch::Clear:
        c->x = on.index;
        c->a = 0xFFFF;
        c->y = on.last_skip ? skip_offset(*on.last_skip) : Object::Cell;
        SetNZ16(0);
        SetFlag(FC, 0);
        break;
    case enemy::Touch::Dismounted:
        break;      // the registers are those of the asm that ran last
    case enemy::Touch::Killed:
        player::die_registers(p);
        dead_scratch_poison(DEAD_THROWN);
        break;
    case enemy::Touch::Hurt: {
        (void)mount;
        c->y = player::off::FlashTimer;
        c->a = uint16_t(uint16_t(flags | player::flag::Flashing) & 0xFF00) | 0xC0;
        SetNZ8(0xC0);
        SetFlag(FC, hearts >= 0x80);
        break;
    }
    }
    leave(Scratch::Cell);
}

extern "C" void Enemy_ObjectsUpdate(void) {
    Cpu *c = g_cpu;
    bool sleeping = enemy::update_objects();
    if (sleeping) c->y = Object::Flags;
    c->x = wram::u16(0x1C);
    c->a = 0xFFFF;
    SetNZ16(0);
    SetFlag(FC, 1);
    Ret_RTL();
}

// C1:51BE and C1:525E as entered from asm (the hook rows keep the addresses). The scratch they
// leave is dead (game_dead.inc); the registers are the original's.
extern "C" void Enemy_CarriedTiles(void) {
    Cpu *c = g_cpu;
    Enemy e = current();
    Object dropped(wram::u16(0x85));
    uint16_t heading = e.u16(0x6C);
    uint32_t table = rom::carried_tile_table();
    uint16_t row = uint16_t(heading << 2);
    e.copy_carried_tiles(dropped);
    wram::u16(0x58) = heading;
    wram::u8(0x40) = uint8_t(table);
    wram::u8(0x41) = uint8_t(table >> 8);
    wram::u8(0x42) = uint8_t(table >> 16);
    c->a = uint16_t((row & 0xFF00) | wram::rom8(table + row + 2));
    c->x = 6;
    c->y = 0xAE;
    SetNZ16(0xAE);
    SetFlag(FC, (heading >> 14) & 1);
    Ret_RTL();
}

extern "C" void Enemy_DropCarried(void) {
    Cpu *c = g_cpu;
    Enemy e = current();
    uint16_t y_before = e.u16(Object::Y), heading = e.u16(0x6C);
    bool dropped = e.drop_carried();
    dead_scratch_poison(DEAD_ALLOC);
    if (!dropped) {                         // no free slot: C1:2EC4 ran its 27 slots out
        c->a = 0xA000;
        SetFlag(FC, 1);
        SetFlag(FZ, 1);
        SetFlag(FN, 0);
        Ret_RTL();
        return;
    }
    dead_scratch_poison(DEAD_DROP);
    uint16_t word = e.u16(0xBC), result = uint16_t(y_before - 0x10);
    c->a = word;
    c->x = 6;
    c->y = 0xBC;
    SetNZ16(word);
    SetFlag(FC, (heading >> 14) & 1);
    SetFlag(FV, ((y_before ^ 0x10) & (y_before ^ result) & 0x8000) != 0);
    Ret_RTL();
}

// ---------------------------------------------------------------------------------------------
// The line-of-sight adapters. The asm callers read the direction in $50, the step in $40 and the
// carry; the registers are those the original's last instruction left.

namespace {
using enemy::Axis;
using enemy::Note;
constexpr uint32_t kSightRange = 0x7E5D96;        // steps a scan may take (set by the caller)
constexpr uint32_t kSightFlags = 0x7E5D98;        // bit 15: the scan ignores walls and bombs

bool add_overflows(uint16_t a, uint16_t b) {
    uint16_t sum = uint16_t(a + b);
    return ((a ^ sum) & (b ^ sum) & 0x8000) != 0;
}

// What the original leaves after a scan: `a8` was the enemy's cell, `target` whether it noted the
// target cell, `through_walls` the scan's wall flag.
void leave_scan(const enemy::LineOfSight &line, uint16_t a8, bool target, bool through_walls) {
    Cpu *c = g_cpu;
    wram::u16(0x40) = line.step;
    wram::u16(0x42) = line.cell;
    wram::u16(0x44) = line.left;
    if (line.heading) wram::u16(0x50) = uint16_t(*line.heading);
    c->x = line.cell;
    c->y = Object::Cell;
    SetFlag(FV, add_overflows(uint16_t(line.cell - line.step), line.step));
    switch (line.end) {
    case enemy::LineEnd::Reached:
        c->a = line.cell;
        SetNZ16(0);
        if (target) {
            c->a = uint16_t(a8 + line.step);
            c->y = 0x4C;
            SetNZ16(0x4C);
            SetFlag(FV, add_overflows(a8, line.step));
        }
        SetFlag(FC, 1);
        break;
    case enemy::LineEnd::Wall:
        c->a = line.tile;
        SetNZ16(line.tile);
        SetFlag(FZ, 0);
        SetFlag(FC, 0);
        break;
    case enemy::LineEnd::Bomb:
        c->a = line.tile;
        SetNZ16(0);
        SetFlag(FC, 0);
        break;
    case enemy::LineEnd::OutOfRange:
        c->a = through_walls ? wram::u16(kSightFlags) : line.tile;
        SetNZ16(0);
        SetFlag(FC, 0);
        break;
    }
}

// The scans notice the tile of the cell they stopped on only when they look at tiles.
void scan_adapter(Axis axis, Note note) {
    Enemy e = current();
    uint16_t a8 = e.u16(Object::Cell);
    bool through = wram::u16(kSightFlags) & 0x8000;
    auto line = e.look_along(axis, note, wram::u16(kSightRange), through);
    if (!through && line.end == enemy::LineEnd::OutOfRange) line.tile = wram::tile(line.cell);
    leave_scan(line, a8, note == Note::Target, through);
    leave();
}

// What C1:8AF9 leaves: the band compare when neither band matched, else the scan's.
void sees_regs(const Enemy &e, const enemy::Sighting &seen, bool through) {
    Cpu *c = g_cpu;
    if (!seen.aligned_row && !seen.aligned_column) {       // neither band matches
        wram::u16(0x40) = seen.band;
        c->a = seen.own_band;
        c->y = Object::X;
        SetFlag(FN, uint16_t(seen.own_band - seen.band) & 0x8000);
        SetFlag(FZ, 0);
        SetFlag(FC, 0);
        return;
    }
    auto line = seen.line;
    if (!through && line.end == enemy::LineEnd::OutOfRange) line.tile = wram::tile(line.cell);
    leave_scan(line, e.u16(Object::Cell), false, through);
}

void sees_adapter() {
    Enemy e = current();
    bool through = wram::u16(kSightFlags) & 0x8000;
    sees_regs(e, e.look_for_player(wram::u16(kSightRange), through), through);
    leave();
}
}  // namespace

extern "C" void Enemy_SightRow(void) { scan_adapter(Axis::Row, Note::Heading); }
extern "C" void Enemy_SightColumn(void) { scan_adapter(Axis::Column, Note::Heading); }
extern "C" void Enemy_SightRowTarget(void) { scan_adapter(Axis::Row, Note::Target); }
extern "C" void Enemy_SightColumnTarget(void) { scan_adapter(Axis::Column, Note::Target); }
extern "C" void Enemy_SeesPlayer(void) { sees_adapter(); }
extern "C" void Enemy_SeesPlayerXRay(void) {
    Enemy e = current();
    sees_regs(e, e.look_through_walls(), true);
    leave();
}

// ---------------------------------------------------------------------------------------------
// The chase legs. The leg routines leave the target arithmetic's carry and overflow (cell + step),
// X = the step, Y = the heading's offset, A = the heading and N/Z from that `ldy`.

namespace {
void leave_leg(const Enemy &e) {
    Cpu *c = g_cpu;
    uint16_t step = e.u16(0x4A), cell = e.u16(Object::Cell), heading = e.u16(0x6C);
    c->x = step;
    c->y = 0x6C;
    c->a = heading;
    SetNZ16(0x6C);                                     // (the last instruction is `ldy #$6C`)
    SetFlag(FC, uint32_t(step) + cell > 0xFFFF);
    SetFlag(FV, add_overflows(step, cell));
}
}  // namespace

namespace {
// What C1:906D leaves in A, Y and the flags (the last thing it looks at is the y band).
void aim_registers(const Enemy &e) {
    Cpu *c = g_cpu;
    Object player(0x8000);
    uint16_t mine = e.u16(Object::Y) & 0x01F8, theirs = player.u16(Object::Y) & 0x01F8;
    c->a = theirs;
    c->y = Object::Y;
    SetNZ16(uint16_t(theirs - mine));
    SetFlag(FC, theirs >= mine);
    if (theirs != mine) {
        c->a = e.u16(0xD0);
        c->y = 0xD0;
        SetNZ16(c->a);
    }
}
}  // namespace

extern "C" void Enemy_AimAtPlayer(void) {
    Enemy e = current();
    wram::u16(0x40) = e.u16(Object::Y) & 0x01F8;
    e.aim_at_player();
    aim_registers(e);
    leave();
}

extern "C" void Enemy_StartLegHorizontal(void) { Enemy e = current(); e.start_leg_horizontal(); leave_leg(e); leave(); }
extern "C" void Enemy_StartLegVertical(void) { Enemy e = current(); e.start_leg_vertical(); leave_leg(e); leave(); }

extern "C" void Enemy_StartLeg(void) {
    Enemy e = current();
    auto start = e.start_leg();
    if (start.vertical_distance) wram::u16(0x42) = *start.vertical_distance;
    leave_leg(e);
    leave();
}

// ---------------------------------------------------------------------------------------------
// The chase step, detour and tick. The asm callers may read what the original leaves in A, X, Y
// and the flags; the routines below leave them as the last routine it ran did (the step ends on
// one of a few paths, and each is replayed from the state it left).
namespace {
using enemy::Blocker;
using enemy::ChaseLeg;
using enemy::ChaseTick;
using enemy::Continuation;
using enemy::DetourStep;
using enemy::Reach;

constexpr uint16_t kTargetField = 0x4C;
constexpr uint16_t kStepField = 0x4A;
constexpr uint16_t kSpeedField = 0x46;
constexpr uint16_t kSpeedFracField = 0x48;
constexpr uint16_t kHeadingField = 0x6C;
constexpr uint16_t kChaseField = 0xD0;
constexpr uint16_t kAimCopyField = 0xCE;
constexpr uint16_t kStoppedY = 0x1A;              // the last field C1:8074 clears
constexpr uint16_t kVerticalHeadings = 4;         // headings from here are Down and Up
constexpr uint16_t kChaseAimMask = 0x000F;

inline void load_a(uint16_t v) { g_cpu->a = v; SetNZ16(v); }
inline void load_y(uint16_t v) { g_cpu->y = v; SetNZ16(v); }
inline void compare(uint16_t a, uint16_t b) { SetNZ16(uint16_t(a - b)); SetFlag(FC, a >= b); }

// C0:EE1C: A = the y centre of the enemy's cell, C and V from its last add (Map::centre). (The cell
// and centre it leaves in $40-$44 are dead: DEAD_CHASE.)
inline void centre_regs(const Enemy &e) {
    stage::CellCentre at = stage::Map::centre(e.u16(Object::Cell));
    load_a(at.y);
    SetFlag(FC, at.carry);
    SetFlag(FV, at.overflow);
}

// C1:8074 (stop on the cell centre): A = 0, Y = the last field it cleared, C and V from the cell
// centre; X stays.
inline void stop_regs(const Enemy &e) {
    centre_regs(e);
    g_cpu->a = 0;
    load_y(kStoppedY);
}

// C1:640A: A = the speed fraction, X = the heading, Y = the last field it set.
inline void velocity_regs(const Enemy &e) {
    uint16_t heading = e.u16(kHeadingField);
    bool vertical = heading >= kVerticalHeadings;
    g_cpu->x = heading;
    load_y(vertical ? 0x1E : 0x16);
    g_cpu->a = e.u16(kSpeedFracField);
    SetFlag(FC, vertical);
}

// A step that is not over: the target cell is not reached (`clear_carry`: the carry is cleared
// after the comparison), or it is but the enemy is not near its centre yet.
void walking_regs(const Enemy &e, Reach reach, bool clear_carry) {
    if (reach == Reach::NotThere) {
        centre_regs(e);
        uint16_t cell = e.u16(Object::Cell), target = e.u16(kTargetField);
        g_cpu->x = target;
        g_cpu->a = cell;
        g_cpu->y = kTargetField;
        compare(cell, target);
        if (clear_carry) SetFlag(FC, 0);
        return;
    }
    uint16_t speed = e.u16(kSpeedField);
    g_cpu->x = uint16_t(speed << 1);
    leave_near_centre_registers(e, rom::enemy_centre_tolerance(speed));
}

// C1:63BB: what it leaves after trying the cell on.
void continuation_regs(const Enemy &e, const Continuation &k) {
    Cpu *c = g_cpu;
    SetFlag(FV, add_overflows(e.u16(Object::Cell), e.u16(kStepField)));
    c->x = k.cell;
    c->y = kStepField;
    switch (k.blocked) {
    case Blocker::Wall:
        c->a = k.tile;
        SetNZ16(k.tile);
        SetFlag(FZ, 0);
        SetFlag(FC, 1);
        break;
    case Blocker::Bomb:
        c->a = k.tile;
        SetNZ16(0);
        SetFlag(FC, 1);
        break;
    case Blocker::Taken:
        c->a = k.cell;
        c->x = k.index;
        SetNZ16(0);
        SetFlag(FC, 1);
        break;
    case Blocker::None:
        c->x = k.index;
        load_y(kTargetField);
        load_a(k.cell);
        SetFlag(FC, 0);
        break;
    }
}

// The stop that ends a step: X is what the step left.
void stopped_regs(const Enemy &e, uint16_t x) {
    g_cpu->x = x;
    stop_regs(e);
}
// ... and the detour reports it with the carry set.
void detour_stopped_regs(const Enemy &e, uint16_t x) {
    stopped_regs(e, x);
    SetFlag(FC, 1);
}

// What C1:8BC1 leaves.
void detour_step_regs(const Enemy &e, const DetourStep &step) {
    switch (step.reach) {
    case Reach::Blocked:
        detour_stopped_regs(e, e.u16(kTargetField));
        return;
    case Reach::NotThere:
    case Reach::NotCentred:
        walking_regs(e, step.reach, true);
        return;
    case Reach::Centred:
        break;
    }
    if (step.turn->blocked) {
        detour_stopped_regs(e, step.turn->probe);
        return;
    }
    uint16_t x = step.turn->turned ? e.u16(kHeadingField) : step.turn->probe;
    if (step.out_of_legs) {
        detour_stopped_regs(e, x);
        return;
    }
    continuation_regs(e, *step.cont);
    if (!*step.cont) detour_stopped_regs(e, g_cpu->x);
}

// What C1:8BA2 leaves.
void detour_regs(const Enemy &e, const DetourStep &step) {
    detour_step_regs(e, step);
    if (step.over) {
        g_cpu->y = kChaseField;
        load_a(e.u16(kChaseField));
    }
}

// What C1:8EA9 leaves.
void leg_regs(const Enemy &e, const ChaseLeg &leg) {
    Cpu *c = g_cpu;
    switch (leg.reach) {
    case Reach::Blocked:
        c->x = e.u16(kTargetField);
        break;
    case Reach::NotThere:
    case Reach::NotCentred:
        walking_regs(e, leg.reach, false);
        return;
    case Reach::Centred:
        continuation_regs(e, *leg.cont);
        if (*leg.cont) {
            aim_registers(e);
            if (!leg.aim_changed) {
                c->a = e.u16(kChaseField) & kChaseAimMask;
                c->y = kAimCopyField;
                compare(c->a, e.u16(kAimCopyField));
                return;
            }
        }
        break;
    }
    stopped_regs(e, c->x);
    load_a(e.u16(kChaseField));
    c->y = kChaseField;
}

inline void leave_chase() {
    poison(Scratch::Tolerance);
    dead_scratch_poison(DEAD_CHASE);
    Ret_RTL();
}

// What C1:8843 leaves.
void chase_tick_regs(const Enemy &e, const ChaseTick &tick) {
    switch (tick.last) {
    case ChaseTick::Last::Velocity:
        walking_regs(e, tick.finished, true);
        velocity_regs(e);
        break;
    case ChaseTick::Last::Detour:
        detour_regs(e, tick.detour);
        break;
    case ChaseTick::Last::Leg:
        leg_regs(e, tick.leg);
        break;
    }
}
}  // namespace

extern "C" void Enemy_ChaseDetour(void) {
    Enemy e = current();
    DetourStep step = e.detour();
    detour_regs(e, step);
    leave_chase();
}

extern "C" void Enemy_ChaseLeg(void) {
    Enemy e = current();
    ChaseLeg leg = e.chase_leg();
    leg_regs(e, leg);
    leave_chase();
}

extern "C" void Enemy_ChaseUpdate(void) {
    Enemy e = current();
    chase_tick_regs(e, e.chase_update());
    leave_chase();
}

// ---------------------------------------------------------------------------------------------
// The walker core (step 1). Every adapter leaves what the original's last instruction left; the
// composite routines (the step, the generic walker) replay the registers of each routine they
// went through, in order, so what one leaves alone stays as the one before it left it.
namespace {
using enemy::DirectionPick;
using enemy::GenericTick;
using enemy::Head;
using enemy::MoveStep;
using enemy::Pick;
using enemy::Resume;
using enemy::Walk;

constexpr uint16_t kMoveField = 0xC0;
constexpr uint16_t kWaitField = 0x4E;
constexpr uint16_t kRightTileField = 0xD8;       // the last neighbour C1:6571 reads: to the right
constexpr uint16_t kTopRowEnd = 0x80;
constexpr uint16_t kMapSize = 0x2000;
constexpr uint16_t kRowUp = 0xFF80;              // the cell offset of one row up
constexpr uint16_t kColumnRight = 0x0002;

bool add_carries(uint16_t a, uint16_t b) { return uint32_t(a) + b > 0xFFFF; }

// C1:77AD: the coordinate across the move it set (the centre of the cell); C = it moves
// vertically, V from the centre's last add.
void lane_regs(const Enemy &e) {
    centre_regs(e);
    stage::CellCentre at = stage::Map::centre(e.u16(Object::Cell));
    bool vertical = e.u16(kHeadingField) >= kVerticalHeadings;
    g_cpu->y = vertical ? Object::X : Object::Y;
    load_a(vertical ? at.x : at.y);
    SetFlag(FC, vertical);
}

// The end of a stopped step: the move flags as it left them (`and`), X what the step left.
void step_stop_regs(const Enemy &e, uint16_t x) {
    stopped_regs(e, x);
    g_cpu->y = kMoveField;
    load_a(e.u16(kMoveField));
}

// C1:6366.
void move_step_regs(const Enemy &e, const MoveStep &step) {
    switch (step.reach) {
    case Reach::Blocked:
        step_stop_regs(e, e.u16(kTargetField));
        return;
    case Reach::NotThere:
    case Reach::NotCentred:
        walking_regs(e, step.reach, false);
        return;
    case Reach::Centred:
        continuation_regs(e, *step.cont);
        if (!*step.cont) step_stop_regs(e, g_cpu->x);
        return;
    }
}

// C1:6315: it reports a finished move with the carry set.
void finish_step_regs(const Enemy &e, Reach reach) {
    if (reach == Reach::NotThere || reach == Reach::NotCentred) {
        walking_regs(e, reach, true);
        return;
    }
    uint16_t x = reach == Reach::Blocked ? e.u16(kTargetField) : uint16_t(e.u16(kSpeedField) << 1);
    step_stop_regs(e, x);
    SetFlag(FC, 1);
}

// C1:6554: A = the list word it stopped on, X = where.
void cell_taken_regs(const enemy::CellScan &scan) {
    g_cpu->a = scan.entry;
    g_cpu->x = scan.index;
    if (scan.taken) {
        SetNZ16(0);
    } else {                                      // (the end marker: bit 15)
        SetFlag(FN, 1);
        SetFlag(FZ, 0);
    }
    SetFlag(FC, scan.taken);
}

// C1:6571: the last add was the cell to the right (in the top row: the cell above, then the
// compare that turned it down).
void neighbours_regs(const Enemy &e) {
    uint16_t cell = e.u16(Object::Cell);
    if (uint16_t(cell - kTopRowEnd) >= kMapSize) {
        uint16_t up = uint16_t(cell + kRowUp);
        g_cpu->a = up;
        g_cpu->y = Object::Cell;
        compare(up, kMapSize);
        SetFlag(FV, add_overflows(kRowUp, cell));
        return;
    }
    uint16_t right = uint16_t(cell + kColumnRight);
    g_cpu->x = right;
    g_cpu->a = e.u16(kRightTileField);
    load_y(kRightTileField);
    SetFlag(FC, add_carries(kColumnRight, cell));
    SetFlag(FV, add_overflows(kColumnRight, cell));
}

// C1:6466 (V and, while it waits, X stay).
void pick_regs(const DirectionPick &pick) {
    Cpu *c = g_cpu;
    uint16_t slot = uint16_t(pick.index * 4);     // the direction's entry in the tables C5:D910-D930
    switch (pick.how) {
    case Pick::Waiting:
        c->y = kWaitField;
        load_a(pick.value);
        break;
    case Pick::Wall:
        c->x = slot;
        c->y = rom::heading_tile_field(pick.index);
        c->a = pick.value;
        SetFlag(FN, pick.value & 0x8000);         // (`bit #$0080` sets Z only)
        SetFlag(FZ, 0);
        break;
    case Pick::Bomb:
        c->x = slot;
        c->y = rom::heading_tile_field(pick.index);
        c->a = pick.value;
        SetNZ16(0);
        break;
    case Pick::Taken:
        c->y = rom::heading_cell_field(pick.index);
        cell_taken_regs(pick.scan);
        break;
    case Pick::Picked:
        c->x = uint16_t(slot + 2);
        c->a = rom::heading_bits(pick.index);
        load_y(kHeadingField);
        break;
    }
    SetFlag(FC, !pick);
}

// The flame check and the tick: the tick's tile update leaves the registers. The flame check of a
// carrier may drop what it carries (its scratch is dead).
struct HeadWatch {
    DropWatch drop;
    bool dropping;
    explicit HeadWatch(const Enemy &e)
        : drop(e), dropping((is_kind(e, EnemyType::CarrierA) || is_kind(e, EnemyType::CarrierB)) &&
                            e.u16(kAction) != 0 && e.drops_carried()) {}
    void finish(const Enemy &e, const Head &head) const {
        bool hurt = head.flame == enemy::FlameResult::Wounded || head.flame == enemy::FlameResult::Dying;
        drop.finish(dropping && hurt);
        leave_tile_update_registers(head.cell_before, e.u16(Object::Cell));
    }
};

// The hurt check: `lda` of the move flags and the bit test that let it go on (or kept it
// frozen); a resumed move leaves C1:63F6's.
void resume_regs(const Enemy &e, Resume resume) {
    switch (resume) {
    case Resume::NotHurt:
    case Resume::Frozen: {
        uint16_t flags = e.u16(kMoveField);
        g_cpu->a = flags;
        g_cpu->y = kMoveField;
        SetFlag(FN, flags & 0x8000);
        SetFlag(FZ, 1);                           // the bit it tested last is clear
        break; }
    case Resume::Resumed:
        velocity_regs(e);
        break;
    }
}

// The walk: the step, or the look around and the pick (and the start of the move).
void walk_regs(const Enemy &e, const Walk &w) {
    if (w.stepped) {
        move_step_regs(e, w.step);
        return;
    }
    neighbours_regs(e);
    pick_regs(w.pick);
    if (w.started) velocity_regs(e);
}

// What the cell-centre routines leave in $40-$45 (the step) or C1:6571 in $40 (the look around).
void walk_scratch_words(const Enemy &e, const Walk &w) {
    if (w.stepped) leave_cell_centre(e);
    else wram::u16(0x40) = e.u16(Object::Cell);
}

Scratch operator|(Scratch a, Scratch b) { return Scratch(unsigned(a) | unsigned(b)); }
// What a step wrote of the enemy scratch: the tolerance once it got to the target cell.
Scratch step_scratch(Reach reach) {
    return reach == Reach::NotCentred || reach == Reach::Centred ? Scratch::Tolerance : Scratch::None;
}
// ... and a walk: the step's, or the random direction ($5E) once the pause was over.
Scratch walk_scratch(const Walk &w) {
    if (w.stepped) return step_scratch(w.step.reach);
    return w.pick.how == Pick::Waiting ? Scratch::None : Scratch::Cell;
}
}  // namespace

extern "C" void Enemy_CellTaken(void) {
    cell_taken_regs(Enemy::scan_cells(wram::u16(wram::addr::LastCellTested)));
    Ret_RTL();
}

extern "C" void Enemy_ReadNeighbours(void) {
    Enemy e = current();
    wram::u16(0x40) = e.u16(Object::Cell);            // (it keeps the cell there)
    e.read_neighbours();
    neighbours_regs(e);
    Ret_RTL();
}

extern "C" void Enemy_PickRandomMove(void) {
    DirectionPick pick = current().try_pick_direction();
    pick_regs(pick);
    leave(pick.how == Pick::Waiting ? Scratch::None : Scratch::Cell);
}

extern "C" void Enemy_StartMove(void) { Enemy e = current(); e.start_move(); velocity_regs(e); leave(); }
extern "C" void Enemy_SetVelocity(void) { Enemy e = current(); e.set_velocity(); velocity_regs(e); leave(); }

extern "C" void Enemy_ContinueMove(void) {
    Enemy e = current();
    continuation_regs(e, e.try_continue());
    leave();
}

extern "C" void Enemy_MoveStep(void) {
    Enemy e = current();
    MoveStep step = e.move_step();
    move_step_regs(e, step);
    leave_cell_centre(e);
    leave(step_scratch(step.reach));
}

extern "C" void Enemy_FinishStep(void) {
    Enemy e = current();
    Reach reach;
    e.finish_step(&reach);
    finish_step_regs(e, reach);
    leave_cell_centre(e);
    leave(step_scratch(reach));
}

extern "C" void Enemy_KeepToLane(void) {
    Enemy e = current();
    e.keep_to_lane();
    lane_regs(e);
    leave_cell_centre(e);
    leave();
}

extern "C" void Enemy_StopAtCentre(void) {
    Enemy e = current();
    e.stop_at_cell_centre();
    stop_regs(e);
    leave_cell_centre(e);
    leave();
}

// ---------------------------------------------------------------------------------------------
// The native type routines (C1:62D7, 8A8F, 8B35, 86EB, 87BB) as entered from asm, and through
// the dispatch.
namespace {
using enemy::AttackTick;
using enemy::BlasterTick;
using enemy::BlastKind;
using enemy::BlastSpawn;
using enemy::BlastWait;
using enemy::ChaserTick;
using enemy::Routine;
using enemy::TypeRun;

constexpr uint16_t kFacingField = 0xDA;
constexpr uint16_t kWarmCountField = 0xBC, kWarmFrames = 0x40;      // $86
constexpr uint16_t kDashedCellsField = 0xBE, kDashCells = 4;
constexpr uint16_t kDashRest = 0x80, kDashRestAnim = 0x12;
constexpr uint16_t kLurkCrouchAt = 0x20, kLurkCrouchAnim = 0x16, kLurkRestAnim = 0x12;   // $8B
constexpr uint16_t kMovesCountedField = 0xBE, kMovesPerBlock = 3;                        // $87
constexpr uint16_t kTimerField = 0x0C;
constexpr uint16_t kAnimOver = 0x0FFF;
constexpr uint16_t kAttackCountField = 0xBE;
constexpr uint16_t kCountdownField = 0xBC;
constexpr uint16_t kGfxCellField = 0xAA;
constexpr uint16_t kQuickPeriod = 0x0140, kPeriod = 0x01C0;
constexpr uint16_t kLastSlotEnd = 0x4800;        // the slot pointer after the 40 bomb slots
constexpr uint16_t kEndSegment = 4;              // what the last flame side (right) leaves in A
constexpr uint16_t kShortRangeWord = 0x0301, kFullRangeWord = 0x0901;

// C1:8A48 / 8F11: A = X = the animation it shows now, or (no change) the heading compared.
void face_regs(const Enemy &e, bool turned, uint16_t heading, uint16_t seen) {
    if (turned) {
        uint16_t anim = e.u16(Object::AnimNumber);
        g_cpu->a = anim;
        g_cpu->x = anim;
        load_y(Object::AnimNumber);
    } else {
        g_cpu->a = heading;
        g_cpu->y = kFacingField;
        SetNZ16(0);
    }
    SetFlag(FC, heading >= seen);
}

void face_adapter(const enemy::HeadingAnims &anims, Enemy::Action action = Enemy::Action::Restart) {
    Enemy e = current();
    uint16_t heading = e.u16(kHeadingField), seen = e.u16(kFacingField);
    face_regs(e, e.face_heading(anims, action), heading, seen);
    Ret_RTL();
}

// `lda` of a word of the record and `bit` with a mask that is set / clear.
void tested(uint16_t field, uint16_t value, bool set) {
    g_cpu->a = value;
    g_cpu->y = field;
    SetFlag(FN, value & 0x8000);
    SetFlag(FZ, !set);
}

// C1:892D: X ran down to 0; A = the cell, the last `ldy` set N/Z.
void reset_regs(const Enemy &e) {
    g_cpu->x = 0;
    g_cpu->a = e.u16(Object::Cell);
    load_y(kTargetField);
}

// C1:8A09.
void start_attack_regs(const Enemy &e, bool started) {
    if (started) stop_regs(e);
    else tested(kMoveField, e.u16(kMoveField), true);
}

// C1:6631: the graphics index; the index arithmetic leaves neither carry nor overflow.
void gfx_cell_regs(const Enemy &e) {
    g_cpu->a = e.u16(kGfxCellField);
    load_y(kGfxCellField);
    SetFlag(FC, 0);
    SetFlag(FV, 0);
}

// C1:8962. `flags_before` is the move flags it was entered with.
void spawn_regs(const BlastSpawn &spawn, uint16_t flags_before) {
    Cpu *c = g_cpu;
    switch (spawn.how) {
    case BlastSpawn::How::AlreadyBlasted:
        tested(kMoveField, flags_before, true);
        break;
    case BlastSpawn::How::Crouching:
        c->a = spawn.timer;
        c->y = kTimerField;
        compare(spawn.timer, kAnimOver);
        break;
    case BlastSpawn::How::NoSlot:                  // C1:278C ran its 40 slots out
        c->a = kLastSlotEnd;
        c->x = 0;
        c->y = kGfxCellField;
        SetNZ16(0);
        SetFlag(FC, 1);
        SetFlag(FV, 0);
        break;
    case BlastSpawn::How::Spawned: {
        bool full = wram::u16(wram::addr::CurrentStage) >= 0x40;
        c->x = spawn.last_cell ? *spawn.last_cell : (full ? kFullRangeWord : kShortRangeWord);
        c->a = kEndSegment;
        c->y = 4;
        SetNZ16(kEndSegment);
        SetFlag(FC, spawn.flame_c);
        SetFlag(FV, spawn.flame_v);
        break; }
    }
    SetM8(0);
}

// The direct page C1:8962 leaves (the asm callers' view): the kind in $50, the graphics index in
// $5C, the bomb slot pointer in [$7C]; the extensions' scratch is dead.
void spawn_scratch(const Enemy &e, const BlastSpawn &spawn, uint16_t kind) {
    wram::u16(0x50) = kind;
    if (spawn.how != BlastSpawn::How::NoSlot && spawn.how != BlastSpawn::How::Spawned) return;
    wram::u16(0x5C) = e.u16(kGfxCellField);
    wram::u16(0x7C) = spawn.how == BlastSpawn::How::Spawned ? spawn.slot : kLastSlotEnd;
    wram::u8(0x7E) = 0x7F;
    if (spawn.how == BlastSpawn::How::Spawned) dead_scratch_poison(DEAD_EXTEND);
}

// C1:88D4.
void wait_regs(const Enemy &e, BlastWait wait, uint16_t flags_before) {
    switch (wait) {
    case BlastWait::NotBlasted:
        tested(kMoveField, flags_before, false);
        break;
    case BlastWait::Counting:
        g_cpu->y = kCountdownField;
        load_a(e.u16(kCountdownField));
        break;
    case BlastWait::Resting: {
        uint16_t timer = e.u16(kTimerField);
        g_cpu->a = timer;
        g_cpu->y = kTimerField;
        compare(timer, kAnimOver);
        break; }
    case BlastWait::Over:
        reset_regs(e);
        SetFlag(FC, 1);                           // (the timer compared equal)
        break;
    case BlastWait::StartedRest:
        g_cpu->a = e.u16(Object::AnimNumber);
        load_y(Object::AnimNumber);
        break;
    }
}

// What the attack needs of the enemy as it was: the flash tick (an interpreted bridge between the
// tile update and the rest) leaves the carry the attack keeps on some paths.
struct AttackEntry {
    uint16_t cell, flags, palette, moves;
    uint8_t flash_time;
    bool odd_frame;
    explicit AttackEntry(const Enemy &e)
        : cell(e.u16(Object::Cell)), flags(e.u16(Object::Flags)), palette(e.u16(0x06)), moves(e.u16(kMoveField)),
          flash_time(e.u8(0xB9)), odd_frame(wram::u16(wram::addr::NmiFrames) & 1) {}
    // C0:A570 after C0:BEA6: the tile update's carry, unless it flashes.
    bool flash_carry(const Enemy &e) const {
        constexpr uint16_t kFlashing = 0x0020;
        if (!(flags & kFlashing)) return e.u16(Object::Cell) >= cell;
        if (flash_time != 0xFF && uint8_t(flash_time - 1) == 0) return false;   // the flash is over
        if (odd_frame) return flash_time == 0xFF;
        return palette >= 7;
    }
};

// C1:8777 / 8890 (with the move flags as the spawn and the wait saw them).
void attack_regs(const Enemy &e, const AttackTick &tick, const AttackEntry &entry, uint16_t moves) {
    g_cpu->x = e.u16(Object::Cell);
    SetFlag(FC, entry.flash_carry(e));
    SetFlag(FV, 0);
    if (tick.reset) {
        reset_regs(e);
        g_cpu->y = kMoveField;
        load_a(e.u16(kMoveField));
        return;
    }
    moves |= uint16_t(enemy::Move::Crouching);
    start_attack_regs(e, tick.started);
    spawn_regs(tick.spawn, moves);
    if (tick.spawn.how == BlastSpawn::How::NoSlot || tick.spawn.how == BlastSpawn::How::Spawned)
        moves |= uint16_t(enemy::Move::Blasted);
    wait_regs(e, tick.wait, moves);
}

void attack_scratch(const Enemy &e, const AttackTick &tick, BlastKind kind) {
    if (tick.reset) return;
    if (tick.started) leave_cell_centre(e);
    spawn_scratch(e, tick.spawn, uint16_t(kind));
}

// C1:62D7: the head, the hurt check, the walk.
void generic_regs(const Enemy &e, const GenericTick &tick) {
    resume_regs(e, tick.resume);
    if (tick.resume != Resume::Frozen) walk_regs(e, tick.walk);
}

// C1:8A8F / 8B35 (and the blasters' frame without an attack): the head, the hurt check, then the
// chase or the look and the walk.
void chaser_regs(const Enemy &e, const ChaserTick &tick) {
    resume_regs(e, tick.resume);
    if (tick.resume == Resume::Frozen) return;
    if (tick.chasing) {
        chase_tick_regs(e, tick.chase);
        return;
    }
    if (tick.sighting) {
        sees_regs(e, *tick.sighting, true);
        if (tick.spotted) {                       // it marks itself a chaser (`ora`)
            g_cpu->y = kChaseField;
            load_a(e.u16(kChaseField));
        }
    }
    walk_regs(e, tick.walk);
}

using enemy::Pull;
using enemy::PullTick;
using enemy::PullerTick;

// The puller's routines (C1:84B0 - 86A6). C1:867B ends on the move flags it masked (Y = their
// field); C1:86A6 on `ldy` of the animation field after `lda` of the walking animation.
void let_go_regs(const Enemy &e) {
    g_cpu->y = kMoveField;
    load_a(e.u16(kMoveField));
}
void stop_pulling_regs() {
    g_cpu->a = enemy::kWalkAnim;
    load_y(Object::AnimNumber);
}
// C1:861F: X = the pad direction; a horizontal pull ends on `cmp #4` of the heading, a vertical
// one on `lda #0`.
void pull_player_regs(uint16_t towards) {
    g_cpu->x = enemy::pull_pad(towards);
    if (towards < uint16_t(enemy::Heading::Down)) {
        g_cpu->a = towards;
        compare(towards, uint16_t(enemy::Heading::Down));
    } else {
        load_a(0);
        SetFlag(FC, 1);
    }
}
// C1:85D5: the overflow of the cell centre (C1:C6CE), the pull's X and carry, the animation.
void start_pulling_regs(const Enemy &e, uint16_t towards) {
    centre_regs(e);
    pull_player_regs(towards);
    g_cpu->a = enemy::kPullAnim;
    load_y(Object::AnimNumber);
}
void claim_regs(const Enemy &e, const PullTick &tick) {
    if (tick.how == Pull::Started) {
        start_pulling_regs(e, tick.towards);
        SetFlag(FC, 1);
    } else {
        stop_pulling_regs();
        SetFlag(FC, 0);
    }
}
// C1:8520. `leave` writes the tolerance where the original left it ($52).
void look_to_pull_regs(const Enemy &e, const PullTick &tick) {
    Cpu *c = g_cpu;
    if (tick.how == Pull::PlayerDying) {        // `lda` of the state, `bit #$0800`
        c->a = tick.player_state;
        SetFlag(FN, tick.player_state & 0x8000);
        SetFlag(FZ, 0);
        SetFlag(FC, 0);
        return;
    }
    wram::u16(0x52) = tick.tolerance;
    c->x = uint16_t(e.u16(kSpeedField) << 1);
    c->y = kSpeedField;
    load_a(tick.tolerance);
    leave_near_centre_registers(e, tick.tolerance);
    if (tick.how == Pull::OffCentre) return;
    load_a(0);
    sees_regs(e, *tick.sighting, false);
    if (tick.how == Pull::Unseen) return;
    claim_regs(e, tick);
}
// C1:84F7.
void keep_pulling_regs(const Enemy &e, const PullTick &tick) {
    load_a(0);
    sees_regs(e, *tick.sighting, false);
    if (tick.how != Pull::Escaped) {
        g_cpu->y = enemy::kPullFrames;
        g_cpu->a = tick.count;
        compare(tick.count, enemy::kPullLimit);
        if (tick.how == Pull::Holding) {
            SetFlag(FC, 1);
            return;
        }
    }
    stop_pulling_regs();
    SetFlag(FC, 0);
}
// C1:84B0.
void pull_tick_regs(const Enemy &e, const PullTick &tick) {
    Cpu *c = g_cpu;
    switch (tick.how) {
    case Pull::Resting:
        c->y = enemy::kPullCount;
        c->a = tick.count;
        compare(tick.count, enemy::kPullRest);
        return;
    case Pull::Hurt:                            // `bit #1` (clear), or `bit #8` (set)
        c->a = tick.moves;
        c->y = kMoveField;
        SetFlag(FN, tick.moves & 0x8000);
        SetFlag(FZ, !(tick.moves & 1));
        SetFlag(FC, 0);
        return;
    case Pull::LetGo:
        c->y = kMoveField;
        load_a(uint16_t((tick.moves & 0xFFF0) | uint16_t(enemy::Move::LetGo)));
        SetFlag(FC, 0);
        return;
    default:
        break;
    }
    c->a = tick.moves;                          // `lda` of the move flags, `bit #1`
    c->y = kMoveField;
    SetFlag(FN, tick.moves & 0x8000);
    SetFlag(FZ, !(tick.moves & 1));
    if (tick.how == Pull::Holding || tick.how == Pull::Escaped || tick.how == Pull::Tired)
        keep_pulling_regs(e, tick);
    else
        look_to_pull_regs(e, tick);
}
// C1:844F: the pull; then the hurt check, and the chase (with C1:8573's look at the heading) or
// the mark that it chases from now on (`ora #$C0`) and the walk.
void puller_regs(const Enemy &e, const PullerTick &tick) {
    pull_tick_regs(e, tick.pull);
    if (tick.pull.busy()) return;
    resume_regs(e, tick.resume);
    if (tick.resume == Resume::Frozen) return;
    if (tick.chasing) {
        face_regs(e, tick.heading != tick.facing_before, tick.heading, tick.facing_before);
        chase_tick_regs(e, tick.chase);
        return;
    }
    g_cpu->y = kChaseField;
    load_a(e.u16(kChaseField));
    walk_regs(e, tick.walk);
}

using enemy::SwitchChaserTick;
using enemy::SwitchParity;

// C1:B937 / B9D1: the copy of the palette bytes ends on `ldy #$92` in 8-bit A (B keeps the
// speed fraction's high byte); the carry of `cmp #$FFFF` on the noted state, the overflow of
// the cell centre (C1:C6CE); X stays.
void switch_ways_regs(const Enemy &e) {
    uint16_t noted = e.u16(0xBE);
    bool odd = noted != 0xFFFF && (noted & 1);
    centre_regs(e);
    g_cpu->a = uint16_t((e.u16(0x48) & 0xFF00) | e.u8(uint16_t(odd ? 0x95 : 0x98)));
    load_y(0x92);
    SetFlag(FC, noted == 0xFFFF);
}
// C1:B85A / B81B before the frame: the look at the panel, then the test of the noted state.
void switch_check_regs(const Enemy &e, const SwitchChaserTick &tick, uint16_t moves) {
    Cpu *c = g_cpu;
    if (!tick.checked) {                        // `bit #$1000` (set)
        c->a = moves;
        c->y = kMoveField;
        SetFlag(FN, moves & 0x8000);
        SetFlag(FZ, 0);
    } else {
        c->x = uint16_t(e.u16(kSpeedField) << 1);
        c->y = kSpeedField;
        load_a(tick.tolerance);
        leave_near_centre_registers(e, tick.tolerance);
        if (tick.centred) {
            c->a = tick.state;
            c->y = 0xBE;
            compare(tick.state, tick.noted);
            if (tick.switched) switch_ways_regs(e);
        }
    }
    uint16_t noted = e.u16(0xBE);             // `lda`, `cmp #$FFFF`, `bit #1`
    c->a = noted;
    c->y = 0xBE;
    compare(noted, 0xFFFF);
    if (noted != 0xFFFF) SetFlag(FZ, !(noted & 1));
}
void switch_chaser_regs(const Enemy &e, const SwitchChaserTick &tick) {
    if (!tick.chases) {
        generic_regs(e, tick.walker);
        return;
    }
    const ChaserTick &c = tick.chaser;
    resume_regs(e, c.resume);
    if (c.resume == Resume::Frozen) return;
    if (c.chasing) {
        face_regs(e, tick.heading != tick.facing_before, tick.heading, tick.facing_before);
        chase_tick_regs(e, c.chase);
        return;
    }
    sees_regs(e, *c.sighting, true);
    if (c.spotted) {
        g_cpu->y = kChaseField;
        load_a(e.u16(kChaseField));
    }
    walk_regs(e, c.walk);
}

using enemy::Dash;
using enemy::DasherTick;
using enemy::DashPick;
using enemy::DashStep;

// C1:6698: counting, it ends on `lda #0` (Y = the wait's field) and `clc`; else on the compare of
// the count with 64.
void warm_regs(bool warming, uint16_t count) {
    if (warming) {
        g_cpu->y = kWaitField;
        load_a(0);
        SetFlag(FC, 0);
        return;
    }
    g_cpu->a = count;
    g_cpu->y = kWarmCountField;
    compare(count, kWarmFrames);
}

// C1:66B1, in the order it went: the lane, the tile on (`adc` of the step, `cmp #$43`, `bit
// #$80`), the target's tile, the cell compare, the centre, the count of cells, the try to go on;
// a stop ends on `lda #$12` of the rest animation.
void dash_step_regs(const Enemy &e, const DashStep &step) {
    Cpu *c = g_cpu;
    lane_regs(e);
    uint16_t cell = e.u16(Object::Cell);
    c->y = kStepField;
    c->x = step.ahead;
    SetFlag(FV, add_overflows(cell, e.u16(kStepField)));
    auto tile_test = [&](uint16_t tile) {
        c->a = tile;
        compare(tile, tile::BombTicking);
        if (tile != tile::BombTicking) SetFlag(FZ, !(tile & tile::Solid));
    };
    bool stop = true;
    if (step.how == Dash::AheadBlocked) {
        tile_test(step.tile);
    } else {
        tile_test(wram::tile(step.ahead));
        c->y = kTargetField;
        c->x = step.target;
        if (step.how == Dash::TargetBlocked) {
            tile_test(step.tile);
        } else {
            tile_test(wram::tile(step.target));
            c->a = cell;
            compare(cell, step.target);
            if (step.how == Dash::NotThere) return;
            uint16_t speed = e.u16(kSpeedField);
            c->x = uint16_t(speed << 1);
            leave_near_centre_registers(e, step.tolerance);
            if (step.how == Dash::NotCentred) return;
            c->a = step.cells;
            c->y = kDashedCellsField;
            compare(step.cells, kDashCells);
            if (step.cont) {
                continuation_regs(e, *step.cont);
                stop = !*step.cont;
            }
        }
    }
    if (!stop) return;
    c->y = kWaitField;
    load_a(kDashRest);
    stop_regs(e);
    c->y = Object::AnimNumber;
    load_a(kDashRestAnim);
}

// C1:6751: the wait, or the look (it leaves V) and the pick, which ends on `lda #0` of the count
// of cells and `clc` when it picked.
void dash_pick_regs(const Enemy &e, const DashPick &p) {
    if (p.sighting) sees_regs(e, *p.sighting, false);
    if (p.pick.how != Pick::Picked) {
        pick_regs(p.pick);
        return;
    }
    g_cpu->x = uint16_t(p.pick.index * 4 + 2);
    g_cpu->y = kDashedCellsField;
    load_a(0);
    SetFlag(FC, 0);
}

// C1:664B: the head, the warm-up, the hurt check, then the step or the look around and the pick
// (a started dash ends on `lda #0` of the count of cells).
void dasher_regs(const Enemy &e, const DasherTick &tick) {
    warm_regs(tick.warming, tick.warm_count);
    if (tick.warming) return;
    resume_regs(e, tick.resume);
    if (tick.resume == Resume::Frozen) return;
    if (tick.stepped) {
        dash_step_regs(e, tick.step);
        return;
    }
    neighbours_regs(e);
    dash_pick_regs(e, tick.pick);
    if (!tick.started) return;
    velocity_regs(e);
    g_cpu->y = kDashedCellsField;
    load_a(0);
}

using enemy::LurkerTick;
using enemy::LurkPose;

// C1:83B0: hurt, it ends on the `bit` of the move flags; else on the compare of the rest with
// $20, or on `lda #$16` of the crouch.
void lurk_pose_regs(const LurkPose &pose) {
    if (pose.hurt) {
        tested(kMoveField, pose.moves, true);
        return;
    }
    g_cpu->a = pose.wait;
    g_cpu->y = kWaitField;
    compare(pose.wait, kLurkCrouchAt);
    if (!pose.crouched) return;
    g_cpu->y = Object::AnimNumber;
    load_a(kLurkCrouchAnim);
}
// C1:83E0: C1:6366's, and a stop ends on `lda #$12` of the rest animation.
void lurk_step_regs(const Enemy &e, const MoveStep &step) {
    move_step_regs(e, step);
    if (step.result != enemy::StepResult::Stopped) return;
    g_cpu->y = Object::AnimNumber;
    load_a(kLurkRestAnim);
}
// C1:836E: the head, the pose, the hurt check, the walk.
void lurker_regs(const Enemy &e, const LurkerTick &tick) {
    lurk_pose_regs(tick.pose);
    resume_regs(e, tick.resume);
    if (tick.resume == Resume::Frozen) return;
    if (tick.walk.stepped) lurk_step_regs(e, tick.walk.step);
    else walk_regs(e, tick.walk);
}

using enemy::BlockDrop;
using enemy::BlockLayerTick;

// C1:CDB2: the compare of the count with 3, of the cell's tile with 0; a laid block ends on `lda
// #0` of the count (X = the graphics index, C and V as C1:6631 left them).
void lay_block_regs(const Enemy &e, const BlockDrop &drop) {
    Cpu *c = g_cpu;
    c->a = drop.count;
    c->y = kMovesCountedField;
    compare(drop.count, kMovesPerBlock);
    if (!drop.due) return;
    c->x = e.u16(Object::Cell);
    c->y = Object::Cell;
    c->a = drop.tile;
    compare(drop.tile, 0);
    if (!drop.laid) return;
    gfx_cell_regs(e);
    c->x = e.u16(kGfxCellField);
    c->y = kMovesCountedField;
    load_a(0);
}
void block_layer_regs(const Enemy &e, const BlockLayerTick &tick) {
    generic_regs(e, tick.walker);
    if (tick.drop) lay_block_regs(e, *tick.drop);
}

using enemy::PassPick;
using enemy::PasserTick;

// The compares of a tile with the blockers of a block passer, in the order of the original: it
// stops at the first that matches (`beq`), the last one compared sets the flags.
void blocker_compare(uint16_t tile, std::initializer_list<uint16_t> blockers) {
    uint16_t last = 0;
    for (uint16_t b : blockers) {
        last = b;
        if (tile == b) break;
    }
    compare(tile, last);
}
constexpr std::initializer_list<uint16_t> kPassOnBlockers = {0xC6, 0xC5, 0x43, 0x01};

// C1:CD39: the `adc` of the step, the tile's compares; then C1:6554, and a free cell ends on
// `lda $46` (Y = the target's field).
void pass_on_regs(const Enemy &e, const enemy::Continuation &k) {
    Cpu *c = g_cpu;
    SetFlag(FV, add_overflows(e.u16(Object::Cell), e.u16(kStepField)));
    c->x = k.cell;
    c->y = kStepField;
    c->a = k.tile;
    blocker_compare(k.tile, kPassOnBlockers);
    if (k.blocked == Blocker::Wall) return;
    cell_taken_regs({k.blocked == Blocker::Taken, k.index, k.blocked == Blocker::Taken ? k.cell : uint16_t(0xFFFF)});
    if (k.blocked == Blocker::Taken) return;
    c->y = kTargetField;
    load_a(k.cell);
    SetFlag(FC, 0);
}

// C1:CC2D: the lane, the target's tile, the cell compare, the centre, the try to go on; a stop
// ends on the move flags it masked.
void pass_step_regs(const Enemy &e, const MoveStep &step) {
    Cpu *c = g_cpu;
    lane_regs(e);
    uint16_t cell = e.u16(Object::Cell);
    bool there = step.reach == Reach::NotCentred || step.reach == Reach::Centred;
    uint16_t target = there ? cell : e.u16(kTargetField);
    uint16_t tile = wram::tile(target);
    c->y = kTargetField;
    c->x = target;
    c->a = tile;
    blocker_compare(tile, {0x43, 0xC6, 0xC5});
    if (step.reach != Reach::Blocked) {
        c->a = cell;
        compare(cell, target);
        if (step.reach == Reach::NotThere) return;
        uint16_t speed = e.u16(kSpeedField);
        c->x = uint16_t(speed << 1);
        leave_near_centre_registers(e, rom::enemy_centre_tolerance(speed));
        if (step.reach == Reach::NotCentred) return;
        pass_on_regs(e, *step.cont);
        if (*step.cont) return;
    }
    c->y = kWaitField;
    load_a(0x20);
    stop_regs(e);
    c->y = kMoveField;
    load_a(e.u16(kMoveField));
}

// C1:CC87: the look; the wait (not in sight); the neighbour's tile, C1:6554 on its cell; a
// picked direction ends on C1:64FE and `clc`.
void pass_pick_regs(const Enemy &e, const PassPick &p) {
    Cpu *c = g_cpu;
    sees_regs(e, p.sighting, false);
    const enemy::DirectionPick &pick = p.pick;
    if (pick.how == Pick::Waiting) {
        pick_regs(pick);
        return;
    }
    uint16_t slot = uint16_t(pick.index * 4);
    c->x = slot;
    c->y = rom::heading_tile_field(pick.index);
    c->a = pick.value;
    blocker_compare(pick.value, kPassOnBlockers);
    if (pick.how == Pick::Wall) {
        SetFlag(FC, 1);
        return;
    }
    c->y = rom::heading_cell_field(pick.index);
    cell_taken_regs(pick.scan);
    if (pick.how == Pick::Taken) return;
    c->x = uint16_t(slot + 2);
    c->y = kHeadingField;
    note_regs(e, p.noted);
    SetFlag(FC, 0);
}

// C1:CBE7: the head, the hurt check, then the step or the look around and the pick (a started
// move ends on `lda #0` of +$BE).
void passer_regs(const Enemy &e, const PasserTick &tick) {
    resume_regs(e, tick.resume);
    if (tick.resume == Resume::Frozen) return;
    if (tick.stepped) {
        pass_step_regs(e, tick.step);
        return;
    }
    neighbours_regs(e);
    pass_pick_regs(e, tick.pick);
    if (!tick.started) return;
    velocity_regs(e);
    g_cpu->y = kDashedCellsField;
    load_a(0);
}

using enemy::Catch;
using enemy::JumpPadTick;
using enemy::ExitTick;
using enemy::ShotTick;
using enemy::Throw;
constexpr uint16_t kPadLandingField = 0xC2;

// C1:9661: the compare of the cells, of the x and the y distance (V from their `sbc`); a catch
// ends on `lda #0` (Y = the y field) and `sec`.
void catch_regs(const Catch &k) {
    Cpu *c = g_cpu;
    c->y = Object::Cell;
    c->a = k.cell;
    compare(k.cell, k.player_cell);
    if (k.how == Catch::How::OtherCell) {
        SetFlag(FC, 0);
        return;
    }
    c->y = Object::X;
    c->a = k.dx;
    SetFlag(FV, k.dx_overflow);
    compare(k.dx, 8);
    if (k.how == Catch::How::FarX) {
        SetFlag(FC, 0);
        return;
    }
    c->y = Object::Y;
    c->a = k.dy;
    SetFlag(FV, k.dy_overflow);
    compare(k.dy, 8);
    if (k.how == Catch::How::FarY) {
        SetFlag(FC, 0);
        return;
    }
    load_a(0);
    SetFlag(FC, 1);
}

// C1:A585: the compare of the landing cell with the player's; a landing ends on `lda #$0FFF`
// (X = the side it faces, Y = the Kind field, C from `cmp #$E0`, V from the cell centre).
void land_regs(const Enemy &e, bool landed, uint16_t landing) {
    Cpu *c = g_cpu;
    uint16_t player_cell = Object(0x8000).u16(Object::Cell);
    c->y = kPadLandingField;
    c->a = landing;
    compare(landing, player_cell);
    if (!landed) return;
    SetFlag(FV, stage::Map::centre(landing).overflow);
    uint16_t kind = e.u16(Object::Kind);
    c->x = kind == 0xE0 ? 2 : 4;
    c->y = Object::Kind;
    compare(kind, 0xE0);
    load_a(0x0FFF);
}

// C1:A603: V from the `adc` of the landing cell; the sound push (C3:A4B5) ends it, X = the side.
void throw_regs(const Enemy &e, const Throw &t) {
    Cpu *c = g_cpu;
    uint16_t cell = e.u16(Object::Cell);
    SetFlag(FV, add_overflows(cell, t.side ? 0xFFF0 : 0x0010));
    c->x = t.side;
    c->y = kPadLandingField;
    SetM8(0);
    c->a = t.sound_stored ? uint16_t(t.sound_next & 0x3F) : t.sound_next;
    SetNZ16(c->x);
    SetFlag(FC, t.sound_next >= t.sound_head);
}
// ... and the command it leaves in [$40..$43].
void leave_throw_command(const Throw &t) {
    wram::u8(0x40) = t.sound.port0;
    wram::u8(0x41) = t.sound.port1;
    wram::u16(0x42) = 0;
}

// C1:BFD5: the tick's registers, then those of the exit of C1:BFDE / BFFD it went through.
void shot_regs(const Enemy &e, const enemy::ShotTick &t) {
    using How = enemy::ShotTick::How;
    Cpu *c = g_cpu;
    leave_tile_update_registers(t.cell_before, e.u16(Object::Cell));
    if (t.how == How::Stopped) {                    // lda #0, sta [$6A]
        c->y = Object::Cell;
        load_a(0);
        if (!t.wall) SetFlag(FC, 1);
        return;
    }
    c->x = t.position;
    switch (t.how) {
    case How::Stopped:
        return;
    case How::Missed:                               // cmp #$FFFF, then sec
        c->y = t.last == enemy::ShotTick::Look::Cell ? Object::Cell
             : t.last == enemy::ShotTick::Look::Flags ? Object::Flags : Object::Kind;
        load_a(0xFFFF);
        compare(c->a, 0xFFFF);
        return;
    case How::Spent:
        c->y = Object::Kind;
        load_a(0);
        SetFlag(FC, 1);
        return;
    case How::AlreadyHurt:                          // bit #$1000, then sec
        c->y = kMoveField;
        load_a(Object(t.target).u16(kMoveField));
        SetFlag(FZ, 0);
        SetFlag(FC, 1);
        return;
    case How::Struck:
        struck_regs(Enemy(t.target), t.blow);
        return;
    }
}
// ... and its scratch: the scan's position ($5C) and pointer ($82-$84).
void leave_shot_scratch(const enemy::ShotTick &t) {
    if (t.how == enemy::ShotTick::How::Stopped) return;
    wram::u8(0x84) = 0x7E;
    wram::u16(0x5C) = t.position;
    if (t.target) wram::u16(0x82) = t.target;
}

// C1:947F: the tile update's registers, then those of the exit of the work it went through (C1:94F6
// and its callees: 9490, 94B1, 9601, the release at 9518).
constexpr uint16_t kExitGate = 0x8400;   // the gate object C1:9601 starts the next animation of
constexpr uint16_t kFirstPlayer = 0x8000;
void exit_push_regs(const Enemy &e, const enemy::ExitPush &push) {
    Cpu *c = g_cpu;
    Object p(kFirstPlayer);
    switch (push.how) {
    case enemy::ExitHold::OffTile:                  // and #$FF / cmp #1
        load_a(p.u8(Object::Tile));
        compare(c->a, 1);
        return;
    case enemy::ExitHold::NotPushing:               // lda the pad, bit #$0800 (Z only)
        load_a(p.u16(player::off::Pad));
        SetFlag(FZ, 1);
        SetFlag(FC, 1);
        return;
    case enemy::ExitHold::Elsewhere:                // C0:BFE2, txa, ldy #$A8, cmp
        c->x = push.looked;
        c->y = Object::Cell;
        c->a = push.looked;
        compare(push.looked, e.u16(Object::Cell));
        SetFlag(FV, 0);
        return;
    case enemy::ExitHold::Held: {                   // C0:EE1C, lda $44
        stage::CellCentre at = stage::Map::centre(p.u16(Object::Cell));
        c->x = push.looked;
        c->y = Object::Cell;
        load_a(at.y);
        SetFlag(FC, at.carry);
        SetFlag(FV, at.overflow);
        return;
    }
    }
}
void exit_regs(const Enemy &e, const enemy::ExitTick &t) {
    using How = enemy::ExitTick::How;
    Cpu *c = g_cpu;
    leave_tile_update_registers(t.cell_before, e.u16(Object::Cell));
    switch (t.how) {
    case How::Open:
        if (!t.finished) {
            c->y = Object::Timer;
            load_a(e.u16(Object::Timer));
            compare(c->a, 0x0FFF);
            return;
        }
        c->x = e.u16(Object::Cell);
        c->y = Object::Cell;
        load_a(wram::tile(e.u16(Object::Cell)));
        SetFlag(FC, 1);
        return;
    case How::Shut:
        c->y = kMoveField;
        exit_push_regs(e, t.push);
        return;
    case How::Opening:
        c->y = kMoveField;
        if (!t.opening.opened) {
            load_a(t.opening.count);
            compare(c->a, 0x40);
            return;
        }
        load_a(Object(kExitGate).u16(Object::AnimNumber));
        SetFlag(FC, t.opening.count ? t.opening.sound_carry : true);
        return;
    case How::Blocked:
        break;
    }
    exit_push_regs(e, t.push);
    const enemy::ExitRelease &r = t.release;
    switch (r.how) {
    case enemy::Release::BossStage:
        load_a(wram::u16(wram::addr::CurrentStage) & 0x000F);
        compare(c->a, 6);
        return;
    case enemy::Release::NotBurning:
        c->y = Object::Tile;
        load_a(e.u8(Object::Tile));
        compare(c->a, 1);
        return;
    case enemy::Release::NoneHidden:
        c->x = r.position;
        c->y = r.last == enemy::ExitRelease::Last::None ? Object::Tile
             : r.last == enemy::ExitRelease::Last::Awake ? Object::Flags : Object::Kind;
        load_a(0xFFFF);
        compare(c->a, 0xFFFF);
        return;
    case enemy::Release::Released: {
        Object out(r.entry);
        stage::CellCentre at = stage::Map::centre(out.u16(Object::Cell));
        c->x = 0;
        c->y = Object::Y;
        load_a(at.y);
        SetFlag(FC, at.carry);
        SetFlag(FV, at.overflow);
        return;
    }
    }
}
// ... and the scratch it leaves: C0:BFE2's look ($4A/$4C, $4E), C0:EE1C's cell and centre
// ($40-$45), the sound command ($40-$43), the list scan's position and pointer ($22, $97-$99).
void leave_exit_scratch(const enemy::ExitTick &t) {
    if (t.how == enemy::ExitTick::How::Open) return;
    if (t.how == enemy::ExitTick::How::Opening) {
        if (t.opening.sound) {
            wram::u8(0x40) = t.opening.sound->port0;
            wram::u8(0x41) = t.opening.sound->port1;
            wram::u16(0x42) = 0;
        }
        return;
    }
    if (t.push.how == enemy::ExitHold::Elsewhere || t.push.how == enemy::ExitHold::Held) {
        wram::u16(0x4A) = t.push.x;
        wram::u16(0x4C) = t.push.y;
        wram::u16(0x4E) = stage::Map::tile_under(t.push.x, t.push.y).index;
        if (t.push.how == enemy::ExitHold::Held) leave_cell_centre_of(Object(kFirstPlayer).u16(Object::Cell));
    }
    if (t.how != enemy::ExitTick::How::Blocked) return;
    const enemy::ExitRelease &r = t.release;
    if (r.how == enemy::Release::BossStage || r.how == enemy::Release::NotBurning) return;
    wram::u8(0x99) = 0x7E;
    wram::u16(0x22) = r.position;
    if (r.last != enemy::ExitRelease::Last::None) wram::u16(0x97) = r.entry;
    if (r.how == enemy::Release::Released) leave_cell_centre_of(Object(r.entry).u16(Object::Cell));
}

// C1:A4FE: the tile update; the test of the move flags; then the landing, the count, the throw,
// or the look at the player's status and the catch (which ends on C1:9C53's `lda`).
void jump_pad_regs(const Enemy &e, const JumpPadTick &tick) {
    Cpu *c = g_cpu;
    leave_tile_update_registers(tick.cell_before, e.u16(Object::Cell));
    c->y = kMoveField;
    load_a(tick.moves);
    switch (tick.how) {
    case JumpPadTick::How::Flying:
        land_regs(e, tick.landed, tick.landing);
        return;
    case JumpPadTick::How::Holding:
        SetFlag(FZ, 0);
        c->y = kPadLandingField;
        load_a(tick.count);
        return;
    case JumpPadTick::How::Thrown:
        throw_regs(e, tick.thrown);
        return;
    default:
        break;
    }
    c->a = tick.player_status;
    SetFlag(FN, tick.player_status & 0x8000);
    SetFlag(FZ, !(tick.player_status & 0x0803));
    if (tick.how == JumpPadTick::How::Busy) return;
    catch_regs(tick.grab);
    if (tick.how == JumpPadTick::How::Missed) return;
    c->y = Object::AnimFlags;
    load_a(e.u16(Object::AnimFlags));
}

using enemy::ChargerTick;
using enemy::ChargeStep;
using enemy::WatchStep;
constexpr uint16_t kChargeWaitField = 0xCA;

// C1:929E / 9217: X, C and V stay (the look's); it ends on `lda $40` of a step on (Y = the
// heading's field), or the `lda #` of the heading back.
void set_off_regs(const Enemy &e, uint16_t step) {
    g_cpu->y = kHeadingField;
    load_a(step & 0x8000 ? e.u16(kHeadingField) : step);
}

// C1:91D3: the band compare when neither band matched, else the scan's (noting the target); in
// sight, the set-off and `sec`.
void charge_look_regs(const Enemy &e, const enemy::Sighting &seen) {
    Cpu *c = g_cpu;
    if (!seen.aligned_row && !seen.aligned_column) {
        wram::u16(0x40) = seen.band;
        c->a = seen.own_band;
        c->y = Object::X;
        compare(seen.own_band, seen.band);
        SetFlag(FC, 0);
        return;
    }
    auto line = seen.line;
    if (line.end == enemy::LineEnd::OutOfRange && !(wram::u16(kSightFlags) & 0x8000))
        line.tile = wram::tile(line.cell);
    leave_scan(line, e.u16(Object::Cell), true, wram::u16(kSightFlags) & 0x8000);
    if (!seen.in_sight()) return;
    set_off_regs(e, seen.line.step);
    SetFlag(FC, 1);
}

// C1:9178: C1:6366's, with the near-centre test and the look before the try to go on.
void watch_step_regs(const Enemy &e, const WatchStep &s) {
    if (s.reach != Reach::Centred) {
        move_step_regs(e, enemy::MoveStep{s.reach, s.cont, s.result});
        return;
    }
    uint16_t speed = e.u16(kSpeedField);
    g_cpu->x = uint16_t(speed << 1);
    leave_near_centre_registers(e, rom::enemy_centre_tolerance(speed));
    charge_look_regs(e, *s.sighting);
    if (s.charged()) return;
    continuation_regs(e, *s.cont);
    if (!*s.cont) step_stop_regs(e, g_cpu->x);
}

// C1:9128: the wait's `dec`, or C1:6366's.
void charge_step_regs(const Enemy &e, const ChargeStep &s) {
    if (s.how == ChargeStep::How::Waiting) {
        g_cpu->y = kChargeWaitField;
        load_a(s.wait);
        return;
    }
    move_step_regs(e, s.step);
}

// C1:90D2: the head, the hurt check, then the charge, the watch or the look around and the pick.
void charger_regs(const Enemy &e, const ChargerTick &tick) {
    resume_regs(e, tick.resume);
    if (tick.resume == Resume::Frozen) return;
    switch (tick.how) {
    case ChargerTick::How::Charging: charge_step_regs(e, tick.charge); return;
    case ChargerTick::How::Watching: watch_step_regs(e, tick.watch); return;
    case ChargerTick::How::Walking: walk_regs(e, tick.walk); return;
    }
}

using enemy::Lunge;
using enemy::LungeFrame;
using enemy::LungerTick;
using enemy::LungeStrike;
using enemy::LungeTick;
using enemy::Strike;
constexpr uint16_t kLungeStateField = 0xD0, kLungeFramesField = 0xDA, kLungeCountField = 0xBC;
constexpr uint16_t kStruckCellField = 0xDE, kStruckTileField = 0xDC, kLungeStepField = 0xBE;

// C1:BF59: C and V from the cell centre (C1:C6CE); it ends on `ldy #$DA` (A = 0, X = the animation).
void start_lunge_regs(const Enemy &e) {
    centre_regs(e);
    g_cpu->x = e.u16(Object::AnimNumber);
    g_cpu->a = 0;
    load_y(kLungeFramesField);
}

// C1:BE71: the `bit` of the state, or the compares of the frame count; the look ahead ends on the
// compare with the player's cell (V from the step's `adc`), then the `ora` of the state (a hit)
// or `lda #0` of the struck cell (a miss).
void strike_regs(const Enemy &e, const LungeStrike &s) {
    Cpu *c = g_cpu;
    if (s.how == Strike::AlreadyStruck) {
        c->y = kLungeStateField;
        load_a(s.tested);
        SetFlag(FZ, 0);
        return;
    }
    c->y = kLungeFramesField;
    c->a = s.tested;
    compare(s.tested, enemy::kStrikeFirst);
    if (s.how == Strike::TooEarly) return;
    compare(s.tested, enemy::kStrikeEnd);
    if (s.how == Strike::TooLate) return;
    uint16_t step = e.u16(kLungeStepField);
    SetFlag(FV, add_overflows(uint16_t(s.cell - step), step));
    compare(s.cell, s.player_cell);
    if (s.how == Strike::Hit) {
        c->x = s.cell;
        c->y = kLungeStateField;
        load_a(e.u16(kLungeStateField));
    } else {
        c->y = kStruckCellField;
        load_a(0);
    }
}

// C1:BEDF: the strike and `sec`; the end of the lunge ends on the struck cell's `lda` (or the
// compare of the tile it kept with the floor, and the floor's `lda`) and `clc`.
void lunge_frame_regs(const Enemy &e, const LungeFrame &f) {
    Cpu *c = g_cpu;
    if (!f.over) {
        strike_regs(e, f.strike);
        SetFlag(FC, 1);
        return;
    }
    if (!f.struck) {
        c->y = kStruckCellField;
        load_a(0);
    } else {
        c->x = f.struck;
        c->y = kStruckTileField;
        c->a = f.saved;
        compare(f.saved, f.floor);
        if (f.saved != f.floor) load_a(f.floor);
    }
    SetFlag(FC, 0);
}

// C1:BE1E: the `bit` of the move flags (hurt), the lunge's frame, the count's `inc`, or the near
// centre test and the start (which ends on the `ora` of the state and `sec`).
void lunge_tick_regs(const Enemy &e, const LungeTick &t) {
    Cpu *c = g_cpu;
    switch (t.how) {
    case Lunge::Hurt:
        c->y = kMoveField;
        load_a(t.moves);
        SetFlag(FZ, 0);
        SetFlag(FC, 0);
        return;
    case Lunge::Lunging:
        lunge_frame_regs(e, t.frame);
        return;
    case Lunge::Counting:
        c->y = kLungeCountField;
        load_a(t.count);
        SetFlag(FC, 0);
        return;
    case Lunge::OffCentre:
    case Lunge::Started:
        break;
    }
    c->x = uint16_t(e.u16(kSpeedField) << 1);
    leave_near_centre_registers(e, t.tolerance);
    if (t.how == Lunge::OffCentre) return;
    start_lunge_regs(e);
    c->y = kLungeStateField;
    load_a(e.u16(kLungeStateField));
    SetFlag(FC, 1);
}

// C1:BDD9: the head, the lunge; not busy with it, the generic walker's hurt check and walk.
void lunger_regs(const Enemy &e, const LungerTick &tick) {
    lunge_tick_regs(e, tick.lunge);
    if (tick.lunge.busy()) return;
    resume_regs(e, tick.resume);
    if (tick.resume != Resume::Frozen) walk_regs(e, tick.walk);
}

// What the type routines wrote of the scratch: the tick's tile ($5E), then the walk's (or the
// chase's: its tolerance and cells).
struct Written {
    Scratch words = Scratch::Cell;
    bool walked = false;            // $40-$45: the cell centre, the neighbour scan's cell
    bool looked = false;            // $40-$45 and $50: the look for the player
    bool chased = false;            // $40-$45 (DEAD_CHASE)
    bool crouched = false;          // $40-$45: the attack's stop on the cell centre
    bool blasted = false;           // $50: the blast kind (and the extensions' scratch)
    bool extended = false;
};
Written written_by(const GenericTick &tick) {
    Written w;
    if (tick.resume == Resume::Frozen) return w;
    w.walked = true;
    w.words = w.words | walk_scratch(tick.walk);
    return w;
}
Written written_by(const ChaserTick &tick) {
    Written w;
    if (tick.resume == Resume::Frozen) return w;
    if (tick.chasing) {
        w.chased = true;
        w.words = w.words | Scratch::Tolerance;
        return w;
    }
    w.looked = tick.sighting.has_value();
    w.walked = true;
    w.words = w.words | walk_scratch(tick.walk);
    return w;
}
Written written_by(const PullerTick &tick) {
    Written w;
    const PullTick &pull = tick.pull;
    if (pull.how == Pull::OffCentre || pull.how == Pull::Unseen || pull.how == Pull::Started ||
        pull.how == Pull::Taken) {                    // the tolerance ($52), the centre ($40-$44)
        w.words = w.words | Scratch::Tolerance;
        w.crouched = true;
    }
    if (pull.sighting) w.looked = true;
    if (pull.busy() || tick.resume == Resume::Frozen) return w;
    if (tick.chasing) {
        w.chased = true;
        w.words = w.words | Scratch::Tolerance;
        return w;
    }
    w.walked = true;
    w.words = w.words | walk_scratch(tick.walk);
    return w;
}
Written written_by(const SwitchChaserTick &tick) {
    Written w = tick.chases ? written_by(tick.chaser) : written_by(tick.walker);
    if (tick.checked) {                         // the tolerance ($52), the centre ($40-$44)
        w.words = w.words | Scratch::Tolerance;
        w.crouched = true;
    }
    return w;
}
Written written_by(const LurkerTick &tick) {
    return written_by(GenericTick{tick.head, tick.resume, tick.walk});
}
// A block passer's step writes the tolerance once it is in its target cell; its pick looks for
// the player and (unless it waits) writes $5E.
Written written_by(const PasserTick &tick) {
    Written w;
    if (tick.resume == Resume::Frozen) return w;
    w.walked = true;
    if (tick.stepped) {
        w.words = w.words | step_scratch(tick.step.reach);
        return w;
    }
    w.looked = true;
    return w;
}
// A jump pad writes the cell centre ($40-$44) of a landing, the sound command ($40-$43) of a throw.
// The exit leaves its scratch as the original does (leave_exit_scratch): nothing to poison.
// A shot: the tick's cell word.
Written written_by(const enemy::ShotTick &) { return Written{}; }
Written written_by(const ExitTick &) {
    Written w;
    w.words = Scratch::None;
    return w;
}
Written written_by(const JumpPadTick &tick) {
    Written w;
    w.walked = (tick.how == JumpPadTick::How::Flying && tick.landed) || tick.how == JumpPadTick::How::Thrown;
    return w;
}
// A dash step writes the tolerance once it is in its target cell; the pick, $5E.
Written written_by(const DasherTick &tick) {
    Written w;
    if (tick.warming || tick.resume == Resume::Frozen) return w;
    w.walked = true;
    if (tick.stepped) {
        Dash how = tick.step.how;
        if (how != Dash::AheadBlocked && how != Dash::TargetBlocked && how != Dash::NotThere)
            w.words = w.words | Scratch::Tolerance;
        return w;
    }
    w.looked = tick.pick.sighting.has_value();
    return w;
}
// A charger's steps write the tolerance once in the target cell; its watch looks for the player.
Written written_by(const ChargerTick &tick) {
    Written w;
    if (tick.resume == Resume::Frozen) return w;
    w.walked = true;
    switch (tick.how) {
    case ChargerTick::How::Charging:
        if (tick.charge.how != ChargeStep::How::Waiting) w.words = w.words | step_scratch(tick.charge.step.reach);
        break;
    case ChargerTick::How::Watching:
        w.words = w.words | step_scratch(tick.watch.reach);
        w.looked = tick.watch.sighting.has_value();
        break;
    case ChargerTick::How::Walking:
        w.words = w.words | walk_scratch(tick.walk);
        break;
    }
    return w;
}
// A lunger's look for its lunge writes the tolerance and the centre; its strike, $40-$45.
Written written_by(const LungerTick &tick) {
    Written w;
    const LungeTick &l = tick.lunge;
    if (l.how == Lunge::OffCentre || l.how == Lunge::Started) {
        w.words = w.words | Scratch::Tolerance;
        w.crouched = true;
    }
    if (l.how == Lunge::Lunging && !l.frame.over &&
        (l.frame.strike.how == Strike::Hit || l.frame.strike.how == Strike::Missed))
        w.crouched = true;
    if (l.busy()) return w;
    Written walk = written_by(GenericTick{tick.head, tick.resume, tick.walk});
    w.walked = walk.walked;
    w.words = w.words | walk.words;
    return w;
}
Written written_by(const BlasterTick &tick) {
    if (!tick.attacked) return written_by(tick.rest);
    Written w;                      // ($5E: the cell it stands on)
    if (tick.attack.reset) return w;
    w.crouched = tick.attack.started;
    w.blasted = true;
    w.extended = tick.attack.spawn.how == BlastSpawn::How::Spawned;
    return w;
}

// The head's registers and dropped scratch need the enemy as it was before the routine ran.
struct TypeEntry {
    HeadWatch watch;
    AttackEntry attack;
    uint16_t moves;                 // the move flags it was entered with
    explicit TypeEntry(const Enemy &e) : watch(e), attack(e), moves(e.u16(kMoveField)) {}
    void finish(const Enemy &e, const TypeRun &run) const {
        if (auto *tick = std::get_if<GenericTick>(&run.tick)) {
            watch.finish(e, tick->head);
            generic_regs(e, *tick);
            leave_scratch(e, written_by(*tick), &tick->walk);
        } else if (auto *chaser = std::get_if<ChaserTick>(&run.tick)) {
            watch.finish(e, chaser->head);
            chaser_regs(e, *chaser);
            leave_scratch(e, written_by(*chaser), &chaser->walk);
        } else if (auto *sw = std::get_if<SwitchChaserTick>(&run.tick)) {
            switch_check_regs(e, *sw, moves);
            const Head &head = sw->chases ? sw->chaser.head : sw->walker.head;
            watch.finish(e, head);
            switch_chaser_regs(e, *sw);
            leave_scratch(e, written_by(*sw), sw->chases ? &sw->chaser.walk : &sw->walker.walk);
        } else if (auto *layer = std::get_if<BlockLayerTick>(&run.tick)) {
            watch.finish(e, layer->walker.head);
            block_layer_regs(e, *layer);
            leave_scratch(e, written_by(layer->walker), &layer->walker.walk);
        } else if (auto *passer = std::get_if<PasserTick>(&run.tick)) {
            watch.finish(e, passer->head);
            passer_regs(e, *passer);
            if (passer->resume != Resume::Frozen && passer->stepped) leave_cell_centre(e);
            leave_scratch(e, written_by(*passer), nullptr);
        } else if (auto *shot = std::get_if<ShotTick>(&run.tick)) {
            shot_regs(e, *shot);
            leave_shot_scratch(*shot);
            leave_scratch(e, written_by(*shot), nullptr);
        } else if (auto *exit = std::get_if<ExitTick>(&run.tick)) {
            exit_regs(e, *exit);
            leave_exit_scratch(*exit);
            leave_scratch(e, written_by(*exit), nullptr);
        } else if (auto *pad = std::get_if<JumpPadTick>(&run.tick)) {
            jump_pad_regs(e, *pad);
            if (pad->how == JumpPadTick::How::Thrown) leave_throw_command(pad->thrown);
            else if (pad->how == JumpPadTick::How::Flying && pad->landed) leave_cell_centre_of(pad->landing);
            leave_scratch(e, written_by(*pad), nullptr);
        } else if (auto *lurker = std::get_if<LurkerTick>(&run.tick)) {
            watch.finish(e, lurker->head);
            lurker_regs(e, *lurker);
            leave_scratch(e, written_by(*lurker), &lurker->walk);
        } else if (auto *dasher = std::get_if<DasherTick>(&run.tick)) {
            watch.finish(e, dasher->head);
            dasher_regs(e, *dasher);
            if (!dasher->warming && dasher->resume != Resume::Frozen) {
                if (dasher->stepped) leave_cell_centre(e);
                else if (!dasher->pick.sighting) wram::u16(0x40) = e.u16(Object::Cell);
            }
            leave_scratch(e, written_by(*dasher), nullptr);
        } else if (auto *charger = std::get_if<ChargerTick>(&run.tick)) {
            watch.finish(e, charger->head);
            charger_regs(e, *charger);
            bool walking = charger->how == ChargerTick::How::Walking;
            if (charger->resume != Resume::Frozen && !walking &&
                !(charger->how == ChargerTick::How::Charging && charger->charge.how == ChargeStep::How::Waiting))
                leave_cell_centre(e);
            leave_scratch(e, written_by(*charger), walking ? &charger->walk : nullptr);
        } else if (auto *lunger = std::get_if<LungerTick>(&run.tick)) {
            watch.finish(e, lunger->head);
            lunger_regs(e, *lunger);
            leave_scratch(e, written_by(*lunger), &lunger->walk);
        } else if (auto *puller = std::get_if<PullerTick>(&run.tick)) {
            watch.finish(e, puller->head);
            puller_regs(e, *puller);
            leave_scratch(e, written_by(*puller), &puller->walk);
        } else if (auto *blaster = std::get_if<BlasterTick>(&run.tick)) {
            if (blaster->attacked) {
                BlastKind kind = run.routine == Routine::Blaster ? BlastKind::Piercing : BlastKind::Plain;
                attack_regs(e, blaster->attack, attack, attack.moves | uint16_t(enemy::Move::Attacking));
                attack_scratch(e, blaster->attack, kind);
                leave_scratch(e, written_by(*blaster), nullptr);
            } else {
                watch.finish(e, blaster->rest.head);
                chaser_regs(e, blaster->rest);
                leave_scratch(e, written_by(*blaster), &blaster->rest.walk);
            }
        }
    }
    // The cell words the asm callers may read, as the original left them, and the poison of the
    // scratch it wrote.
    static void leave_scratch(const Enemy &e, const Written &w, const Walk *walk) {
        if (w.walked && walk) walk_scratch_words(e, *walk);
        if (w.chased) dead_scratch_poison(DEAD_CHASE);
        poison(w.words);
    }
};

void run_type(Routine routine) {
    Enemy e = current();
    TypeEntry entry(e);
    TypeRun run{routine, GenericTick{}};
    switch (routine) {
    case Routine::Generic: run.tick = e.update_generic(); break;
    case Routine::XRayChaser: run.tick = e.update_xray_chaser(); break;
    case Routine::HurtChaser: run.tick = e.update_hurt_chaser(); break;
    case Routine::QuickBlaster: run.tick = e.update_blaster(BlastKind::Plain); break;
    case Routine::Blaster: run.tick = e.update_blaster(BlastKind::Piercing); break;
    case Routine::QuickeningChaser: run.tick = e.update_quickening_chaser(); break;
    case Routine::Puller: run.tick = e.update_puller(); break;
    case Routine::EvenSwitchChaser: run.tick = e.update_switch_chaser(enemy::SwitchParity::Even); break;
    case Routine::OddSwitchChaser: run.tick = e.update_switch_chaser(enemy::SwitchParity::Odd); break;
    case Routine::Dasher: run.tick = e.update_dasher(); break;
    case Routine::Lurker: run.tick = e.update_lurker(); break;
    case Routine::JumpPad: run.tick = e.update_jump_pad(); break;
    case Routine::BlockPasser: run.tick = e.update_block_passer(); break;
    case Routine::BlockLayer: run.tick = e.update_block_layer(); break;
    case Routine::Lunger: run.tick = e.update_lunger(); break;
    case Routine::Charger: run.tick = e.update_charger(); break;
    case Routine::Exit: run.tick = e.update_exit(); break;
    case Routine::Shot: run.tick = e.update_shot(); break;
    }
    entry.finish(e, run);
    Ret_RTL();
}

void attack_adapter(BlastKind kind) {
    Enemy e = current();
    AttackEntry entry(e);
    AttackTick tick = e.attack(kind);
    attack_regs(e, tick, entry, entry.moves);
    attack_scratch(e, tick, kind);
    leave(Scratch::Cell);
}
}  // namespace

// The native routines of the update loop leave nothing for asm: only the scratch they did not
// write is poisoned (SBM2_POISON), the cell words and the look's direction included. (The exit
// leaves its scratch as the original: it is not all dead.)
static void poison_type_scratch(const enemy::TypeRun &run) {
    Written w;
    if (auto *tick = std::get_if<GenericTick>(&run.tick)) w = written_by(*tick);
    else if (auto *chaser = std::get_if<ChaserTick>(&run.tick)) w = written_by(*chaser);
    else if (auto *blaster = std::get_if<BlasterTick>(&run.tick)) w = written_by(*blaster);
    else if (auto *puller = std::get_if<PullerTick>(&run.tick)) w = written_by(*puller);
    else if (auto *sw = std::get_if<SwitchChaserTick>(&run.tick)) w = written_by(*sw);
    else if (auto *dasher = std::get_if<DasherTick>(&run.tick)) w = written_by(*dasher);
    else if (auto *lurker = std::get_if<LurkerTick>(&run.tick)) w = written_by(*lurker);
    else if (auto *pad = std::get_if<JumpPadTick>(&run.tick)) w = written_by(*pad);
    else if (auto *passer = std::get_if<PasserTick>(&run.tick)) w = written_by(*passer);
    else if (auto *layer = std::get_if<BlockLayerTick>(&run.tick)) w = written_by(layer->walker);
    else if (auto *lunger = std::get_if<LungerTick>(&run.tick)) w = written_by(*lunger);
    else if (auto *charger = std::get_if<ChargerTick>(&run.tick)) w = written_by(*charger);
    else if (auto *exit = std::get_if<ExitTick>(&run.tick)) w = written_by(*exit);
    else if (auto *shot = std::get_if<ShotTick>(&run.tick)) w = written_by(*shot);
    if (w.walked || w.looked || w.crouched) dead_scratch_poison(DEAD_WALK);
    if (w.looked || w.blasted) dead_scratch_poison(DEAD_SIGHT);
    if (w.chased) dead_scratch_poison(DEAD_CHASE);
    if (w.extended) dead_scratch_poison(DEAD_EXTEND);
    poison(w.words);
    if (auto *exit = std::get_if<ExitTick>(&run.tick)) leave_exit_scratch(*exit);
    if (auto *shot = std::get_if<ShotTick>(&run.tick)) leave_shot_scratch(*shot);
}

extern "C" void Enemy_UpdateGeneric(void) { run_type(Routine::Generic); }
extern "C" void Enemy_UpdateXRayChaser(void) { run_type(Routine::XRayChaser); }
extern "C" void Enemy_UpdateHurtChaser(void) { run_type(Routine::HurtChaser); }
extern "C" void Enemy_UpdateBlaster(void) { run_type(Routine::Blaster); }
extern "C" void Enemy_UpdateQuickBlaster(void) { run_type(Routine::QuickBlaster); }
extern "C" void Enemy_UpdateQuickeningChaser(void) { run_type(Routine::QuickeningChaser); }
extern "C" void Enemy_UpdatePuller(void) { run_type(Routine::Puller); }
extern "C" void Enemy_UpdateEvenSwitchChaser(void) { run_type(Routine::EvenSwitchChaser); }
extern "C" void Enemy_UpdateOddSwitchChaser(void) { run_type(Routine::OddSwitchChaser); }
extern "C" void Enemy_UpdateDasher(void) { run_type(Routine::Dasher); }
extern "C" void Enemy_UpdateLurker(void) { run_type(Routine::Lurker); }
extern "C" void Enemy_UpdateJumpPad(void) { run_type(Routine::JumpPad); }
extern "C" void Enemy_UpdateLunger(void) { run_type(Routine::Lunger); }
extern "C" void Enemy_UpdateCharger(void) { run_type(Routine::Charger); }
extern "C" void Enemy_UpdateExit(void) { run_type(Routine::Exit); }
extern "C" void Enemy_UpdateShot(void) { run_type(Routine::Shot); }
namespace {
void set_off_adapter(Axis axis) {
    Enemy e = current();
    uint16_t step = wram::u16(0x40);
    e.set_off_charge(axis, step);
    set_off_regs(e, step);
    Ret_RTL();
}
}  // namespace
extern "C" void Enemy_SetOffRow(void) { set_off_adapter(Axis::Row); }
extern "C" void Enemy_SetOffColumn(void) { set_off_adapter(Axis::Column); }
extern "C" void Enemy_LookToCharge(void) {
    Enemy e = current();
    charge_look_regs(e, e.look_to_charge());
    leave();
}
extern "C" void Enemy_WatchStep(void) {
    Enemy e = current();
    WatchStep s = e.watch_step();
    watch_step_regs(e, s);
    leave_cell_centre(e);
    leave(step_scratch(s.reach));
}
extern "C" void Enemy_ChargeStep(void) {
    Enemy e = current();
    ChargeStep s = e.charge_step();
    charge_step_regs(e, s);
    if (s.how == ChargeStep::How::Waiting) {
        leave();
        return;
    }
    leave_cell_centre(e);
    leave(step_scratch(s.step.reach));
}
extern "C" void Enemy_StartLunge(void) {
    Enemy e = current();
    e.start_lunge();
    start_lunge_regs(e);
    dead_scratch_poison(DEAD_WALK);
    Ret_RTL();
}
extern "C" void Enemy_Strike(void) {
    Enemy e = current();
    LungeStrike s = e.strike();
    strike_regs(e, s);
    if (s.how == Strike::Hit || s.how == Strike::Missed) dead_scratch_poison(DEAD_WALK);
    Ret_RTL();
}
extern "C" void Enemy_LungeFrame(void) {
    Enemy e = current();
    LungeFrame f = e.lunge_frame();
    lunge_frame_regs(e, f);
    if (!f.over && (f.strike.how == Strike::Hit || f.strike.how == Strike::Missed)) dead_scratch_poison(DEAD_WALK);
    Ret_RTL();
}
extern "C" void Enemy_LungeTick(void) {
    Enemy e = current();
    LungeTick t = e.lunge_tick();
    lunge_tick_regs(e, t);
    bool looked = t.how == Lunge::OffCentre || t.how == Lunge::Started;
    bool struck = t.how == Lunge::Lunging && !t.frame.over &&
                  (t.frame.strike.how == Strike::Hit || t.frame.strike.how == Strike::Missed);
    if (looked || struck) dead_scratch_poison(DEAD_WALK);
    leave(looked ? Scratch::Tolerance : Scratch::None);
}
extern "C" void Enemy_CatchPlayer(void) {
    catch_regs(current().catch_player());
    Ret_RTL();
}
extern "C" void Enemy_LandPlayer(void) {
    Enemy e = current();
    uint16_t landing;
    bool landed = e.land_player(&landing);
    land_regs(e, landed, landing);
    if (landed) leave_cell_centre_of(landing);
    Ret_RTL();
}
extern "C" void Enemy_ThrowPlayer(void) {
    Enemy e = current();
    Throw t = e.throw_player();
    throw_regs(e, t);
    leave_throw_command(t);
    Ret_RTL();
}
extern "C" void Enemy_UpdateBlockPasser(void) { run_type(Routine::BlockPasser); }
extern "C" void Enemy_TryPassOn(void) {
    Enemy e = current();
    pass_on_regs(e, e.try_pass_on());
    Ret_RTL();
}
extern "C" void Enemy_PassStep(void) {
    Enemy e = current();
    MoveStep step = e.pass_step();
    pass_step_regs(e, step);
    leave_cell_centre(e);
    leave(step_scratch(step.reach));
}
extern "C" void Enemy_PickPassDirection(void) {
    Enemy e = current();
    PassPick p = e.pick_pass_direction();
    pass_pick_regs(e, p);
    leave(p.pick.how == Pick::Waiting ? Scratch::None : Scratch::Cell);
}
extern "C" void Enemy_UpdateBlockLayer(void) { run_type(Routine::BlockLayer); }
extern "C" void Enemy_LayBlock(void) {
    Enemy e = current();
    lay_block_regs(e, e.lay_block());
    Ret_RTL();
}
extern "C" void Enemy_LurkPose(void) {
    lurk_pose_regs(current().lurk_pose());
    Ret_RTL();
}
extern "C" void Enemy_LurkStep(void) {
    Enemy e = current();
    MoveStep step = e.lurk_step();
    lurk_step_regs(e, step);
    leave_cell_centre(e);
    leave(step_scratch(step.reach));
}
extern "C" void Enemy_WarmUp(void) {
    uint16_t count;
    bool warming = current().warming_up(&count);
    warm_regs(warming, count);
    Ret_RTL();
}
extern "C" void Enemy_DashStep(void) {
    Enemy e = current();
    DashStep step = e.dash_step();
    dash_step_regs(e, step);
    leave_cell_centre(e);
    bool centred = step.how != Dash::AheadBlocked && step.how != Dash::TargetBlocked && step.how != Dash::NotThere;
    leave(centred ? Scratch::Tolerance : Scratch::None);
}
extern "C" void Enemy_PickDashDirection(void) {
    Enemy e = current();
    DashPick p = e.pick_dash_direction();
    dash_pick_regs(e, p);
    leave(p.sighting ? Scratch::Cell : Scratch::None);
}
extern "C" void Enemy_SwitchWaysEven(void) {
    Enemy e = current();
    e.switch_ways(SwitchParity::Even);
    switch_ways_regs(e);
    leave_cell_centre(e);
    Ret_RTL();
}
extern "C" void Enemy_SwitchWaysOdd(void) {
    Enemy e = current();
    e.switch_ways(SwitchParity::Odd);
    switch_ways_regs(e);
    leave_cell_centre(e);
    Ret_RTL();
}

// The puller's routines as asm calls them; the heading of the player is in $50 (C1:8AF9 noted it).
extern "C" void Enemy_LetGoOfPlayer(void) {
    Enemy e = current();
    e.let_go_of_player();
    let_go_regs(e);
    Ret_RTL();
}
extern "C" void Enemy_StopPulling(void) {
    current().stop_pulling();
    stop_pulling_regs();
    Ret_RTL();
}
extern "C" void Enemy_PullPlayer(void) {
    uint16_t towards = wram::u16(0x50);
    Enemy::pull_player(towards);
    pull_player_regs(towards);
    Ret_RTL();
}
extern "C" void Enemy_StartPulling(void) {
    Enemy e = current();
    uint16_t towards = wram::u16(0x50);
    e.start_pulling(towards);
    start_pulling_regs(e, towards);
    leave_cell_centre(e);
    Ret_RTL();
}
extern "C" void Enemy_ClaimPlayer(void) {
    Enemy e = current();
    PullTick tick{Pull::Taken, 0, 0, 0, 0, wram::u16(0x50), std::nullopt};
    if (e.claim_player(tick.towards)) {
        tick.how = Pull::Started;
        leave_cell_centre(e);
    }
    claim_regs(e, tick);
    Ret_RTL();
}
extern "C" void Enemy_LookToPull(void) {
    Enemy e = current();
    PullTick tick = e.look_to_pull();
    look_to_pull_regs(e, tick);
    if (tick.how == Pull::Started) leave_cell_centre(e);
    Ret_RTL();
}
extern "C" void Enemy_KeepPulling(void) {
    Enemy e = current();
    PullTick tick = e.keep_pulling();
    keep_pulling_regs(e, tick);
    Ret_RTL();
}
extern "C" void Enemy_PullTick(void) {
    Enemy e = current();
    PullTick tick = e.pull_tick();
    pull_tick_regs(e, tick);
    if (tick.how == Pull::Started) leave_cell_centre(e);
    Ret_RTL();
}
extern "C" void Enemy_FaceChaseKeepAction(void) { face_adapter(enemy::kChaseAnims, Enemy::Action::Keep); }

// C1:CB92: the compare that turned it down, or the animation flags it cleared bit 15 of (the carry
// of `cmp #0`).
extern "C" void Enemy_SpeedUpAfterHit(void) {
    Enemy e = current();
    uint16_t hits = e.u16(0xBE);
    if (e.speed_up_after_hit()) {
        g_cpu->y = Object::AnimFlags;
        load_a(e.u16(Object::AnimFlags));
        SetFlag(FC, 1);
    } else {
        g_cpu->a = hits;
        g_cpu->y = 0xBE;
        compare(hits, 3);
    }
    Ret_RTL();
}

// C1:8F11 / 8A48 (X stays when the heading did not change).
extern "C" void Enemy_FaceHurtChase(void) { face_adapter(enemy::kHurtChaseAnims); }
extern "C" void Enemy_FaceChase(void) { face_adapter(enemy::kChaseAnims); }

extern "C" void Enemy_ResetAI(void) {
    Enemy e = current();
    e.reset_ai();
    reset_regs(e);
    Ret_RTL();
}

extern "C" void Enemy_StartAttack(void) {
    Enemy e = current();
    bool started = e.start_attack();
    start_attack_regs(e, started);
    if (started) leave_cell_centre(e);
    Ret_RTL();
}

extern "C" void Enemy_NoteGfxCell(void) {
    Enemy e = current();
    e.note_gfx_cell();
    gfx_cell_regs(e);
    Ret_RTL();
}

// C1:8962 with A = the kind.
extern "C" void Enemy_SpawnBlast(void) {
    Enemy e = current();
    BlastKind kind = g_cpu->a ? BlastKind::Piercing : BlastKind::Plain;
    uint16_t raw = g_cpu->a, moves = e.u16(kMoveField);
    BlastSpawn spawn = e.spawn_blast(kind, wram::u16(0x5E));   // (the cell the caller noted)
    spawn_regs(spawn, moves);
    spawn_scratch(e, spawn, raw);                 // (any non-zero kind pierces; $50 keeps it as given)
    Ret_RTL();
}

extern "C" void Enemy_WaitAfterBlast(void) {
    Enemy e = current();
    uint16_t moves = e.u16(kMoveField);
    wait_regs(e, e.wait_after_blast(), moves);
    Ret_RTL();
}

extern "C" void Enemy_AttackPiercing(void) { attack_adapter(BlastKind::Piercing); }
extern "C" void Enemy_AttackPlain(void) { attack_adapter(BlastKind::Plain); }

extern "C" void Enemy_Dispatch(void) {
    Cpu *c = g_cpu;
    Enemy e = current();
    uint16_t brightness = wram::u8(0x30) & 0x0F, stage = wram::u16(wram::addr::CurrentStage) & 0xF0;
    bool awake = Enemy::awake_screen();
    TypeEntry entry(e);
    if (auto run = e.dispatch()) entry.finish(e, *run);
    if (!awake) {
        uint16_t limit = stage == 0x50 ? 7 : 0x0F;
        c->x = brightness;
        c->a = stage;
        SetNZ16(uint16_t(brightness - limit));
        SetFlag(FC, brightness >= limit);
        SetM8(0);
    }
    dead_scratch_poison(DEAD_DISPATCH);
    Ret_RTL();
}

