#include "enemies.hpp"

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

bool Enemy::try_pick_direction() const {
    uint16_t wait = u16(off_wait);
    if (wait) {
        if (--wait) {
            u16(off_wait) = wait;
            return false;
        }
    }
    release_own_entry();
    uint16_t h = wram::u16(wram::addr::RandomWord) & 3;
    uint16_t tile = u16(rom::heading_tile_field(h));
    if ((tile & tile::Solid) || tile == tile::BombTicking) return false;
    uint16_t cell = u16(rom::heading_cell_field(h));
    wram::u16(kLastCellTested) = cell;
    if (cell_taken(cell)) return false;
    u16(off_action) = 0;
    u16(off_target) = cell;
    u16(AnimNumber) = rom::heading_anim(h);
    u16(off_step) = rom::heading_step(h);
    u16(off_heading) = rom::heading_bits(h);
    return true;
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

void Enemy::stop_for_a_while(Move keep) const {
    u16(off_wait) = kFrozenWait;
    stop_at_cell_centre();
    set_move_flags(move_flags() & keep);
}

StepResult Enemy::move_step() const {
    Reach r = reach();
    if (r == Reach::NotThere || r == Reach::NotCentred) return StepResult::Walking;
    if (r == Reach::Centred && try_continue()) return StepResult::Walking;
    stop_for_a_while(kKeepAfterStop);
    return StepResult::Stopped;
}

StepResult Enemy::finish_step(Reach *how) const {
    Reach r = reach();
    if (how) *how = r;
    if (r == Reach::NotThere || r == Reach::NotCentred) return StepResult::Walking;
    stop_for_a_while(kKeepAfterFinish);
    return StepResult::Stopped;
}

void Enemy::update_generic() const {
    flame_check();
    common_tick();
    if (has(Move::Hurt)) {
        if (!has(Move::Recovered)) return;                 // still frozen
        set_move_flags(move_flags() & kKeepOnResume);
        start_move();
    }
    if (moving()) {
        move_step();
        return;
    }
    read_neighbours();
    if (try_pick_direction()) start_move();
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
inline void leave_cell_centre(const enemy::Enemy &e) {
    uint16_t cell = e.u16(Object::Cell);
    stage::CellCentre at = stage::Map::centre(cell);
    wram::u16(0x40) = cell;
    wram::u16(0x42) = at.x;
    wram::u16(0x44) = at.y;
}
}  // namespace

extern "C" void Enemy_CellTaken(void) { done(enemy::Enemy::cell_taken(wram::u16(wram::addr::LastCellTested))); }
extern "C" void Enemy_UpdateGeneric(void) { current().update_generic(); done(false, Scratch::Both); }
extern "C" void Enemy_ReadNeighbours(void) {
    wram::u16(0x40) = current().u16(Object::Cell);     // (it keeps the cell there)
    current().read_neighbours();
    done();
}
extern "C" void Enemy_PickRandomMove(void) { done(!current().try_pick_direction(), Scratch::Cell); }
extern "C" void Enemy_StartMove(void) { current().start_move(); done(); }
extern "C" void Enemy_SetVelocity(void) { current().set_velocity(); done(); }
extern "C" void Enemy_ContinueMove(void) { done(!current().try_continue()); }
extern "C" void Enemy_MoveStep(void) { current().move_step(); leave_cell_centre(current()); done(false, Scratch::Tolerance); }
extern "C" void Enemy_FinishStep(void) {
    bool stopped = current().finish_step() == enemy::StepResult::Stopped;
    leave_cell_centre(current());
    done(stopped, Scratch::Tolerance);
}
extern "C" void Enemy_KeepToLane(void) { current().keep_to_lane(); leave_cell_centre(current()); done(); }
extern "C" void Enemy_StopAtCentre(void) { current().stop_at_cell_centre(); leave_cell_centre(current()); done(); }

// ---------------------------------------------------------------------------------------------
// Damage and death. The callers in asm may read the registers these leave (A, X, Y and the flags
// as the last instruction of the original left them); each routine below leaves them so.
namespace {
using enemy::AnimFlag;
using enemy::Enemy;
using enemy::EnemyType;

constexpr uint16_t kMove = 0xC0;              // Enemy::off_move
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
constexpr uint16_t kMountTurned = 0x8000;         // +$BE bit 15: a Shooter that has become a mount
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

void Enemy::dispatch() const {
    if (!awake_screen()) return;
    wram::u16(kDispatchGuard) = wram::u16(kDispatchGuard) & 0x7FFF;
    uint16_t offset;
    uint32_t routine = ai_routine(&offset);
    bridge::run_enemy_ai(ptr(), routine, offset, uint8_t(routine >> 16));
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

Sighting Enemy::look_for_player(uint16_t range, bool through_walls) const {
    Object player(kPlayer1);
    Sighting seen{false, false, 0, 0, {LineEnd::OutOfRange, std::nullopt, 0, 0, 0, 0}};
    seen.band = player.u16(Y) & kBand;
    seen.own_band = u16(Y) & kBand;
    if (seen.band == seen.own_band) {
        seen.aligned_row = true;
        seen.line = look_along(Axis::Row, Note::Heading, range, through_walls);
        return seen;
    }
    seen.band = player.u16(X) & kBand;
    seen.own_band = u16(X) & kBand;
    if (seen.band != seen.own_band) return seen;
    seen.aligned_column = true;
    seen.line = look_along(Axis::Column, Note::Heading, range, through_walls);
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
            e.dispatch();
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

extern "C" void Enemy_NoteCells(void) {
    Cpu *c = g_cpu;
    Enemy e = current();
    uint16_t kind = e.u16(Object::Kind);
    auto noted = e.note_cells();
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

extern "C" void Enemy_Dispatch(void) {
    Cpu *c = g_cpu;
    Enemy e = current();
    uint16_t brightness = wram::u8(0x30) & 0x0F, stage = wram::u16(wram::addr::CurrentStage) & 0xF0;
    bool awake = Enemy::awake_screen();
    e.dispatch();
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

void sees_adapter() {
    Cpu *c = g_cpu;
    Enemy e = current();
    uint16_t a8 = e.u16(Object::Cell);
    bool through = wram::u16(kSightFlags) & 0x8000;
    auto seen = e.look_for_player(wram::u16(kSightRange), through);
    if (!seen.aligned_row && !seen.aligned_column) {       // neither band matches
        wram::u16(0x40) = seen.band;
        c->a = seen.own_band;
        c->y = Object::X;
        SetFlag(FN, uint16_t(seen.own_band - seen.band) & 0x8000);
        SetFlag(FZ, 0);
        SetFlag(FC, 0);
    } else {
        auto line = seen.line;
        if (!through && line.end == enemy::LineEnd::OutOfRange) line.tile = wram::tile(line.cell);
        leave_scan(line, a8, false, through);
    }
    leave();
}
}  // namespace

extern "C" void Enemy_SightRow(void) { scan_adapter(Axis::Row, Note::Heading); }
extern "C" void Enemy_SightColumn(void) { scan_adapter(Axis::Column, Note::Heading); }
extern "C" void Enemy_SightRowTarget(void) { scan_adapter(Axis::Row, Note::Target); }
extern "C" void Enemy_SightColumnTarget(void) { scan_adapter(Axis::Column, Note::Target); }
extern "C" void Enemy_SeesPlayer(void) { sees_adapter(); }
extern "C" void Enemy_SeesPlayerXRay(void) {
    wram::u16(kSightRange) = 8;
    wram::u16(kSightFlags) = 0x8000;
    sees_adapter();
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

// C0:EE1C: A = the y centre of the enemy's cell, C and V from its last add: the cell's row top on
// screen plus 7, before the mask to the screen. (The cell and centre it leaves in $40-$44 are
// dead: DEAD_CHASE.)
inline void centre_regs(const Enemy &e) {
    constexpr uint16_t kRowMask = 0x0F80, kHalfCell = 7;
    uint16_t cell = e.u16(Object::Cell);
    uint16_t row_top = uint16_t(((cell & kRowMask) >> 3) - wram::u16(wram::addr::StageOriginY));
    load_a(stage::Map::centre(cell).y);
    SetFlag(FC, uint32_t(row_top) + kHalfCell > 0xFFFF);
    SetFlag(FV, add_overflows(row_top, kHalfCell));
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

// C1:9BFB (near the cell centre): the distance on the axis that decided it, |position - centre|.
void near_regs(const Enemy &e, uint16_t tolerance) {
    Cpu *c = g_cpu;
    stage::CellCentre at = stage::Map::centre(e.u16(Object::Cell));
    centre_regs(e);
    for (int axis = 0; axis < 2; axis++) {
        uint16_t position = e.u16(axis ? Object::Y : Object::X), centre = axis ? at.y : at.x;
        uint16_t d = uint16_t(position - centre);
        SetFlag(FV, ((position ^ centre) & (position ^ d) & 0x8000) != 0);
        if (d & 0x8000) d = uint16_t(-d);
        c->a = d;
        c->y = axis ? Object::Y : Object::X;
        compare(d, tolerance);
        if (d >= tolerance) { SetFlag(FC, 0); return; }
    }
    SetFlag(FC, 1);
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
    near_regs(e, rom::enemy_centre_tolerance(speed));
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
    ChaseTick tick = e.chase_update();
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
    leave_chase();
}
