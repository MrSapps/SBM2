// World 3: the shooter ($90) and the teleporter ($98), which a blast turns into mounts the player can
// ride, and the rider ($99) such a blast throws off.
#include "enemies.hpp"
#include "enemy_fields.hpp"
#include "rom.hpp"
#include "stage.hpp"
#include "tiles.hpp"

// The tables in the ROM that only this file reads.
namespace rom {
// A mount's walking animation by the way its rider faces (C5:D952).
inline uint16_t mount_anim(uint16_t facing) { return wram::rom16(0xC5D952u + facing); }
// The rider thrown off a mount, by the side it lands on (0 right, 1 left, 2 down, 3 up, 4 where it
// is): C5:D964 its x speed and fraction, y speed, and the fraction added to the y speed each frame;
// C5:D98C its State bits.
inline uint16_t rider_flight(uint16_t side, uint16_t i) { return wram::rom16(0xC5D964u + uint16_t(side * 8 + i * 2)); }
inline uint16_t rider_flight_state(uint16_t side) { return wram::rom16(0xC5D98Cu + uint16_t(side * 2)); }
}  // namespace rom

namespace enemy {
namespace {

// The word +$D0 of the three types.
constexpr uint16_t kBusy = field::Chase;
constexpr uint16_t kBusyBits = 0x000F;          // a mount-to-be is busy: a flame does not stun it

// $90: shooting.
constexpr uint16_t kShooting = 0x0001;
constexpr uint16_t kReload = 0xDE;              // frames since the last shot
constexpr uint16_t kReloadFrames = 0x40;
constexpr int kShotReach = 10;                  // cells
constexpr HeadingAnims kShootAnims{0x14, 0x18, 0x16, 0x12};
constexpr uint16_t kMuzzle = 0x10;              // pixels from the shooter to the new shot
constexpr Heading kLookOrder[] = {Heading::Right, Heading::Left, Heading::Down, Heading::Up};

// $98: vanishing.
constexpr uint16_t kVanishing = 0x0001, kVanished = 0x0002, kReturning = 0x0004, kReturned = 0x0008;
constexpr uint16_t kWalkedFrames = 0xBC, kAwayFrames = 0xBA;
constexpr uint16_t kWalkFor = 0x1C0, kStayAwayFor = 0xC0;
constexpr uint16_t kVanishAnim = 0x18, kReturnAnim = 0x1A;
constexpr uint16_t kInvisible = 0x0040;         // Flags
constexpr uint32_t kReturnCells = 0x7FE100;     // $80 cells it may come back on
constexpr uint32_t kReturnCellKinds = 0x7FE000; // per cell: bits 6-7 bar it
constexpr uint16_t kFirstOther = 8;             // the first list entry after the players

// The mount.
constexpr uint16_t kOffScreen = 0x2000;         // Flags
constexpr uint16_t kFlashingFlag = 0x0020;      // Flags
constexpr uint16_t kMountTile = 0xC9;           // a mount nobody rides is solid while the player rides another
constexpr uint16_t kTurnedLook = 0x93;          // 24-bit pointer: the per-frame code of the mount's looks
constexpr uint16_t kMountReach = 8;             // pixels
constexpr uint16_t kRidingPose = 8, kJumpingPose = 4;   // the player's animations
constexpr uint16_t kFacingSeen = 0xC2;          // the player's facing the mount last turned to
constexpr uint16_t kMountStarted = 2;

// $99.
constexpr uint16_t kYAccelFrac = 0x2E;          // what Object::accelerate() adds to the y speed (fraction)
constexpr uint16_t kLaunchedBit = 0x0080, kFalling = 0x0040, kLanded = 0x0100;
constexpr uint16_t kLandingSide = 0xC2, kLandingCell = 0xC4;
constexpr int16_t kLandings[] = {4, -4, 0x100, -0x100};  // two cells right, left, down, up
constexpr uint16_t kRiseFrom = 0x10;            // pixels above the mount
constexpr uint16_t kRunAnim = 0x0C, kBounceAnim = 0x12, kFlyAnim = 0x10;
constexpr uint32_t kRiderFrames = 0x7E5D6E;     // the rider's frame counter, set with the stage's objects
constexpr uint16_t kRiderLook = 0xA5;           // 24-bit pointer
constexpr uint32_t kRiderLookCode = 0xC286B6, kRiderCode = 0xC28374;
constexpr uint32_t kRiderRecord = 0xC2DC61;     // hit points, kind and speed of the rider

uint16_t distance(uint16_t a, uint16_t b) {
    uint16_t d = uint16_t(a - b);
    return d & 0x8000 ? uint16_t(-d) : d;
}

}  // namespace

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

// ---------------------------------------------------------------------------------------------
// The mount a Shooter or Teleporter turns into

void Enemy::throw_rider() const {
    auto rider = launch(uint16_t(EnemyType::Rider));
    if (!rider) return;
    rider->u16(field::FrameCount) = wram::u16(kRiderFrames);
    for (int i = 0; i < 3; i++) rider->u8(kRiderLook + i) = uint8_t(kRiderLookCode >> (8 * i));
    rider->set_ai(kRiderCode);
    for (int i = 0; i < 6; i++) rider->u8(0x40 + i) = wram::rom8(kRiderRecord + i);
    rider->u16(off_speed) = wram::rom8(kRiderRecord + 6);
    rider->u16(off_speed_frac) = wram::rom16(kRiderRecord + 6) & 0xFF00;
}

void Enemy::become_mount() const {
    u16(field::Mount) |= mount::Turned;
    for (int i = 0; i < 3; i++) u8(AiRoutine + i) = u8(kTurnedLook + i);
    stop_y();
    stop_x();
    u16(off_action) = 0;
    u16(AnimFlags) &= uint16_t(~uint16_t(AnimFlag::Restart | AnimFlag::Hurt));
    u16(field::Palette) = u16(field::NormalPalette);
    u16(Flags) &= uint16_t(~kFlashingFlag);
    u8(field::FlashTime) = 0;
}

bool Enemy::stunned_tick() const {
    if (u16(field::Mount) & mount::Stunned) {
        if (u16(Timer) == kAnimationOver) {
            stop_on_cell_centre();
            throw_rider();
            become_mount();
        }
    } else {
        if (u8(Tile) != tile::Flame) return false;
        stun();
    }
    drift();
    flash();
    return true;
}

void Enemy::stand_as_mount() const {
    if (u16(Flags) & kOffScreen) return;
    uint16_t cell = u16(Cell);
    stage::CellCentre at = stage::Map::centre(cell);
    u16(X) = at.x;
    u16(Y) = at.y;
    bool blocks = !(u16(AnimFlags) & uint16_t(AnimFlag::Hurt)) && (first_player().u16(player::off::Mount) & kRides);
    wram::tile(cell) = blocks ? kMountTile : uint16_t(wram::cell_item(cell));
}

bool Enemy::take_up_player() const {
    Object p = first_player();
    uint16_t cell = u16(Cell);
    if (cell != p.u16(Cell) || distance(u16(X), p.u16(X)) >= kMountReach || distance(u16(Y), p.u16(Y)) >= kMountReach)
        return false;
    u16(field::Mount) |= mount::Ridden;
    p.u16(player::off::Mount) |= kRides;
    p.u16(player::off::Louie) = ptr();
    wram::tile(cell) = wram::cell_item(cell);
    p.u16(X) = u16(X);
    p.u16(Y) = u16(Y);
    hold_player_in_pose(player::off::Anim, kRidingPose);
    stop_speeds(p);
    return true;
}

void Enemy::follow_player() const {
    Object p = first_player();
    if (p.u16(player::off::Anim) == kJumpingPose) return;
    u16(X) = p.u16(X);
    u16(Y) = p.u16(Y);
    u16(kLaunchedAt) = kMountStarted;
    uint16_t facing = p.u16(player::off::Facing);
    if (facing == u16(kFacingSeen)) return;
    u16(kFacingSeen) = facing;
    u16(AnimNumber) = rom::mount_anim(facing);
    u16(Timer) = 0;
    u16(AnimFlags) &= uint16_t(~uint16_t(AnimFlag::Restart));
}

void Enemy::update_mount() const {
    common_tick();
    if (!(u16(field::Mount) & mount::Ridden)) {
        stand_as_mount();
        Object p = first_player();
        bool free = !(p.u16(player::off::Mount) & kRides) && !(p.u16(player::off::Status) & kPlayerBusyBits) &&
                    !(u16(AnimFlags) & uint16_t(AnimFlag::Hurt));
        if (!free || !take_up_player()) {
            flame_check();
            return;
        }
    }
    follow_player();
}

// ---------------------------------------------------------------------------------------------
// $90: the shooter

void Enemy::shoot(Heading heading) const {
    auto shot = launch(uint16_t(EnemyType::Shot));
    if (!shot) return;
    u16(kBusy) |= kShooting;
    pose_on_centre(kShootAnims.of(heading));
    u8(field::HitPoints) = kImmune;
    u16(kReload) = 0;

    bool horizontal = heading == Heading::Right || heading == Heading::Left;
    bool back = heading == Heading::Left || heading == Heading::Up;
    shot->u16(horizontal ? X : Y) += back ? uint16_t(-kMuzzle) : kMuzzle;
    shot->u16(off_step) = step_towards(heading);
    if (horizontal) {                                       // 1.5 px a frame
        shot->u16(XSpeed) = 1;
        shot->u16(XSpeedFrac) = 0x8000;
    } else {
        shot->u16(YSpeed) = 2;
    }
    if (back) shot->u16(State) |= horizontal ? RunsLeft : RunsUp;
    shot->u16(field::FrameCount) = u16(field::FrameCount);
    for (int i = 0; i < 3; i++) shot->u8(AiRoutine + i) = u8(AiRoutine + i);
}

bool Enemy::look_to_shoot() const {
    if (first_player().u16(State) & player::state::Dying) return false;
    uint16_t reload = u16(kReload);
    if (reload < kReloadFrames) {
        u16(kReload) = uint16_t(reload + 1);
        return false;
    }
    if (!near_cell_centre(rom::enemy_centre_tolerance(u16(off_speed)))) return false;
    for (Heading heading : kLookOrder)
        if (player_ahead(heading, kShotReach)) {
            shoot(heading);
            return true;
        }
    return false;
}

bool Enemy::shoot_tick() const {
    if (!(u16(kBusy) & kShooting) && !look_to_shoot()) return false;
    if (u16(Timer) == kAnimationOver) {                     // the shot's animation is over: walk on
        u16(off_move) = 0;
        u16(kBusy) = 0;
        u16(kReload) = 0;
        u16(off_target) = u16(Cell);
        u8(field::HitPoints) = 1;
    }
    return true;
}

void Enemy::update_shooter() const {
    if (!(u16(kBusy) & kBusyBits)) {
        if (u16(field::Mount) & mount::Turned) {
            update_mount();
            return;
        }
        if (stunned_tick()) return;
    }
    common_tick();
    if (!shoot_tick()) walk();
}

// ---------------------------------------------------------------------------------------------
// $98: the teleporter

void Enemy::pick_return_cell() const {
    for (uint16_t i = wram::u16(wram::addr::RandomWord) & 0xFE;; i = (i + 2) & 0xFE) {
        uint16_t cell = wram::u16(kReturnCells + i);
        wram::u16(wram::addr::LastCellTested) = cell;
        if (wram::u16(kReturnCellKinds + cell) & (tile::Solid | tile::Occupied)) continue;
        bool taken = false;
        for (uint16_t k = kFirstOther; !taken && wram::u16(wram::addr::ObjectList + k) != kNoEntry; k += 2)
            taken = wram::u16(wram::addr::ObjectCells + k) == cell || wram::u16(wram::addr::ObjectTargetCells + k) == cell;
        if (taken) continue;
        u16(Cell) = cell;
        return;
    }
}

void Enemy::away_tick() const {
    uint16_t frames = uint16_t(u16(kAwayFrames) + 1);
    u16(kAwayFrames) = frames;
    if (frames < kStayAwayFor) return;
    if (!(u16(kBusy) & kReturning)) {
        pick_return_cell();
        u16(kBusy) |= kReturning;
        pose_on_centre(kReturnAnim);
        u16(Flags) &= uint16_t(~kInvisible);
    }
    if ((u16(kBusy) & kReturned) || u16(Timer) != kAnimationOver) return;
    u16(kBusy) &= uint16_t(~kBusyBits);
    u8(field::HitPoints) = 1;
    u16(off_move) = 0;
    u16(kAwayFrames) = 0;
    u16(kWalkedFrames) = 0;
    u16(off_target) = u16(Cell);
}

bool Enemy::teleport_tick() const {
    if (u16(field::Mount) & (mount::Turned | mount::Stunned)) return false;
    uint16_t walked = uint16_t(u16(kWalkedFrames) + 1);
    u16(kWalkedFrames) = walked;
    if (walked < kWalkFor) return false;
    if ((u16(kBusy) & kVanishing) && (u16(kBusy) & kVanished)) {
        away_tick();
        return true;
    }
    if (!(u16(kBusy) & kVanishing)) {
        u16(kBusy) |= kVanishing;
        pose_on_centre(kVanishAnim);
        u8(field::HitPoints) = kImmune;
        u16(kAwayFrames) = 0;
    }
    if (!(u16(kBusy) & kVanished) && u16(Timer) == kAnimationOver) {
        u16(kBusy) |= kVanished;
        u16(Flags) |= kInvisible;
    }
    return true;
}

void Enemy::update_teleporter() const {
    if (u16(field::Mount) & mount::Turned) {
        update_mount();
        return;
    }
    if (!(u16(kBusy) & kBusyBits) && stunned_tick()) return;
    common_tick();
    if (!teleport_tick()) walk();
}

// ---------------------------------------------------------------------------------------------
// $99: the rider

void Enemy::pick_landing() const {
    update_tile();
    uint16_t cell = u16(Cell);
    uint16_t side = 0;
    for (int16_t offset : kLandings) {
        uint16_t landing = uint16_t(cell + offset);
        if (!(wram::tile(landing) & tile::Solid)) {
            u16(kLandingSide) = side;
            u16(kLandingCell) = landing;
            return;
        }
        side++;
    }
    u16(kLandingSide) = side;                               // nowhere to go: straight up and down
    u16(kLandingCell) = cell;
}

void Enemy::fly_off() const {
    u16(kBusy) |= kLaunchedBit;
    pick_landing();
    uint16_t side = u16(kLandingSide);
    u16(XSpeed) = rom::rider_flight(side, 0);
    u16(XSpeedFrac) = rom::rider_flight(side, 1);
    u16(YSpeed) = rom::rider_flight(side, 2);
    u16(kYAccelFrac) = rom::rider_flight(side, 3);
    u16(State) = uint16_t((u16(State) & 0xFF00) | rom::rider_flight_state(side));
    u16(Y) -= kRiseFrom;
}

void Enemy::land_or_bounce() const {
    stop_x();
    stop_y();
    update_tile();
    uint16_t cell = u16(Cell);
    stage::CellCentre at = stage::Map::centre(cell);
    u16(X) = at.x;
    u16(Y) = at.y;
    u16(State) &= 0xFF00;
    u16(kLaunchedAt) = 0;
    u16(Timer) = 0;
    u16(AnimNumber) = kRunAnim;
    u16(AnimFlags) &= uint16_t(~uint16_t(AnimFlag::Restart));
    if (wram::tile(cell) & tile::Solid) {                   // a bomb or block got there: one cell on
        u16(AnimNumber) = kBounceAnim;
        u16(kLandingCell) += 2;
        u16(XSpeedFrac) = 0x8000;
    } else {
        u16(kBusy) |= kLanded;
    }
}

void Enemy::flight_tick() const {
    if (u16(AnimFlags) & uint16_t(AnimFlag::Hurt)) timer_done();
    accelerate();
    move();
    drift();
    limit_speed();
    flash();
    update_tile();
    note_gfx_cell();
    if (!(u16(kBusy) & kFalling)) {
        if (u16(YSpeed) != 0) return;
        u16(kBusy) |= kFalling;
    }
    if (u16(Cell) == u16(kLandingCell)) land_or_bounce();
}

void Enemy::update_rider() const {
    if (!(u16(kBusy) & kLaunchedBit)) fly_off();
    else if (!(u16(kBusy) & kLanded)) flight_tick();
    else update_generic();
}

}  // namespace enemy
