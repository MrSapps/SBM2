// World 3: the shooter ($90) and the teleporter ($98), which a blast turns into mounts the player can
// ride, and the rider ($99) such a blast throws off.
#include "enemies_world3.hpp"
#include "enemy_fields.hpp"
#include "object_list.hpp"
#include "rom.hpp"
#include "stage.hpp"
#include "tiles.hpp"
#include "wram.hpp"
#include "data.hpp"

// The tables in the ROM that only this file reads.
namespace rom {
// A mount's walking animation by the way its rider faces (C5:D952).
inline uint16_t mount_anim(uint16_t facing) { return wram::rom16(data::at(data::Name::EnemiesWorld3MountAnim) + facing); }
// The rider thrown off a mount, by the side it lands on (0 right, 1 left, 2 down, 3 up, 4 where it
// is): C5:D964 its x speed and fraction, y speed, and the fraction added to the y speed each frame;
// C5:D98C its State bits.
inline uint16_t rider_flight(uint16_t side, uint16_t i) { return wram::rom16(data::at(data::Name::EnemiesWorld3RiderFlight) + uint16_t(side * 8 + i * 2)); }
inline uint16_t rider_flight_state(uint16_t side) { return wram::rom16(data::at(data::Name::EnemiesWorld3RiderFlightState) + uint16_t(side * 2)); }
}  // namespace rom

namespace enemy {
namespace {

// The word +$D0 of the three types.
constexpr uint16_t kBusyBits = 0x000F;          // a mount-to-be is busy: a flame does not stun it

// $90: shooting.
constexpr uint16_t kShooting = 0x0001;
constexpr uint16_t kReloadFrames = 0x40;
constexpr int kShotReach = 10;                  // cells
constexpr HeadingAnims kShootAnims{0x14, 0x18, 0x16, 0x12};
constexpr uint16_t kMuzzle = 0x10;              // pixels from the shooter to the new shot
constexpr Heading kLookOrder[] = {Heading::Right, Heading::Left, Heading::Down, Heading::Up};

// $98: vanishing.
constexpr uint16_t kVanishing = 0x0001, kVanished = 0x0002, kReturning = 0x0004, kReturned = 0x0008;
constexpr uint16_t kWalkFor = 0x1C0, kStayAwayFor = 0xC0;
constexpr uint16_t kVanishAnim = 0x18, kReturnAnim = 0x1A;
constexpr uint16_t kInvisible = 0x0040;         // Flags
constexpr uint16_t kFirstOther = 4;             // the first list entry after the players

// The mount.
constexpr uint16_t kOffScreen = 0x2000;         // Flags
constexpr uint16_t kFlashingFlag = 0x0020;      // Flags
constexpr uint16_t kMountTile = 0xC9;           // a mount nobody rides is solid while the player rides another
constexpr uint16_t kMountReach = 8;             // pixels
constexpr uint16_t kRidingPose = 8, kJumpingPose = 4;   // the player's animations
constexpr uint16_t kMountStarted = 2;

// $99.
constexpr uint16_t kLaunchedBit = 0x0080, kFalling = 0x0040, kLanded = 0x0100;
constexpr int16_t kLandings[] = {4, -4, 0x100, -0x100};  // two cells right, left, down, up
constexpr uint16_t kRiseFrom = 0x10;            // pixels above the mount
constexpr uint16_t kRunAnim = 0x0C, kBounceAnim = 0x12;
constexpr data::Ref kRiderPictures = data::Name::ObjectPictures, kRiderAnimation = data::Name::RiderAnimation;
constexpr data::Ref kRiderRecord = data::Name::EnemiesWorld3RiderRecord;     // hit points, kind and speed of the rider

uint16_t distance(uint16_t a, uint16_t b) {
    uint16_t d = uint16_t(a - b);
    return d & 0x8000 ? uint16_t(-d) : d;
}

}  // namespace

// ---------------------------------------------------------------------------------------------
// The mount a Shooter or Teleporter turns into

void World3Enemy::throw_rider() const {
    auto rider = launch(uint16_t(EnemyType::Rider));
    if (!rider) return;
    (*rider)->base_tile = g_state->enemies.rider_frames;
    (*rider)->animations[7] = kRiderPictures;
    rider->set_animation(kRiderAnimation);
    (*rider)->tile_set = wram::rom8(kRiderRecord);
    (*rider)->burst_sound = wram::rom8(kRiderRecord + 1);
    (*rider)->palette_id = wram::rom8(kRiderRecord + 2);
    (*rider)->hit_points = wram::rom8(kRiderRecord + 3);
    (*rider)->kind_index = wram::rom16(kRiderRecord + 4);
    (*rider)->speed = wram::rom8(kRiderRecord + 6);
    (*rider)->speed_fraction = wram::rom16(kRiderRecord + 6) & 0xFF00;
}

void World3Enemy::become_mount() const {
    r_->mount_state |= mount::Turned;
    r_->animations[0] = r_->animations[1];
    stop_y();
    stop_x();
    r_->action = 0;
    r_->animation_flags &= uint16_t(~uint16_t(AnimFlag::Restart | AnimFlag::Hurt));
    r_->palette = r_->own_palette;
    r_->flags &= uint16_t(~kFlashingFlag);
    r_->flash_time = 0;
}

bool World3Enemy::stunned_tick() const {
    if (r_->mount_state & mount::Stunned) {
        if (r_->timer == kAnimationOver) {
            stop_on_cell_centre();
            throw_rider();
            become_mount();
        }
    } else {
        if (r_->tile != tile::Flame) return false;
        stun();
    }
    drift();
    flash();
    return true;
}

void World3Enemy::stand_as_mount() const {
    if (r_->flags & kOffScreen) return;
    uint16_t cell = r_->cell;
    stage::CellCentre at = stage::Map::centre(cell);
    r_->x = at.x;
    r_->y = at.y;
    bool blocks = !(r_->animation_flags & uint16_t(AnimFlag::Hurt)) && (first_player()->mount & kRides);
    cells::tile(cell) = blocks ? kMountTile : uint16_t(cells::under(cell));
}

bool World3Enemy::take_up_player() const {
    Object p = first_player();
    uint16_t cell = r_->cell;
    if (cell != p->cell || distance(r_->x, p->x) >= kMountReach || distance(r_->y, p->y) >= kMountReach)
        return false;
    r_->mount_state |= mount::Ridden;
    p->mount |= kRides;
    p->louie = ptr();
    cells::tile(cell) = cells::under(cell);
    p->x = r_->x;
    p->y = r_->y;
    hold_player_in_pose(&ObjectRecord::animation, kRidingPose);
    stop_speeds(p);
    return true;
}

void World3Enemy::follow_player() const {
    Object p = first_player();
    if (p->animation == kJumpingPose) return;
    r_->x = p->x;
    r_->y = p->y;
    r_->started = kMountStarted;
    uint16_t facing = p->facing;
    if (facing == r_->facing_seen) return;
    r_->facing_seen = facing;
    r_->animation_number = rom::mount_anim(facing);
    r_->timer = 0;
    r_->animation_flags &= uint16_t(~uint16_t(AnimFlag::Restart));
}

void World3Enemy::update_mount() const {
    common_tick();
    if (!(r_->mount_state & mount::Ridden)) {
        stand_as_mount();
        Object p = first_player();
        bool free = !(p->mount & kRides) && !(p->status & kPlayerBusyBits) &&
                    !(r_->animation_flags & uint16_t(AnimFlag::Hurt));
        if (!free || !take_up_player()) {
            flame_check();
            return;
        }
    }
    follow_player();
}

// ---------------------------------------------------------------------------------------------
// $90: the shooter

void World3Enemy::shoot(Heading heading) const {
    auto shot = launch(uint16_t(EnemyType::Shot));
    if (!shot) return;
    r_->busy |= kShooting;
    pose_on_centre(kShootAnims.of(heading));
    r_->hit_points = kImmune;
    r_->reload = 0;

    bool horizontal = heading == Heading::Right || heading == Heading::Left;
    bool back = heading == Heading::Left || heading == Heading::Up;
    (*shot)->*(horizontal ? &ObjectRecord::x : &ObjectRecord::y) += back ? uint16_t(-kMuzzle) : kMuzzle;
    (*shot)->step = step_towards(heading);
    if (horizontal) {                                       // 1.5 px a frame
        (*shot)->x_speed = 1;
        (*shot)->x_speed_fraction = 0x8000;
    } else {
        (*shot)->y_speed = 2;
    }
    if (back) (*shot)->state |= horizontal ? RunsLeft : RunsUp;
    (*shot)->base_tile = r_->base_tile;
    (*shot)->animations[0] = r_->animations[0];
}

bool World3Enemy::look_to_shoot() const {
    if (first_player()->state & player::state::Dying) return false;
    uint16_t reload = r_->reload;
    if (reload < kReloadFrames) {
        r_->reload = uint16_t(reload + 1);
        return false;
    }
    if (!near_cell_centre(rom::enemy_centre_tolerance(r_->speed))) return false;
    for (Heading heading : kLookOrder)
        if (player_ahead(heading, kShotReach)) {
            shoot(heading);
            return true;
        }
    return false;
}

bool World3Enemy::shoot_tick() const {
    if (!(r_->busy & kShooting) && !look_to_shoot()) return false;
    if (r_->timer == kAnimationOver) {                     // the shot's animation is over: walk on
        r_->move = 0;
        r_->busy = 0;
        r_->reload = 0;
        r_->target = r_->cell;
        r_->hit_points = 1;
    }
    return true;
}

void World3Enemy::update_shooter() const {
    if (!(r_->busy & kBusyBits)) {
        if (r_->mount_state & mount::Turned) {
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

namespace {
// What was on a cell as the stage began: bits 6 and 7 bar it. (The original wrote its lists of soft blocks and of empty
// cells over the first four rows.)
uint16_t return_cell_kind(uint16_t cell) {
    const FieldState &field = g_state->field;
    const int n = cell / 2;
    if (n < FieldState::kListed) return field.soft_blocks[n];
    if (n < 2 * FieldState::kListed) return field.empty_cells[n - FieldState::kListed];
    return field.first_tiles[n];
}
}  // namespace

void World3Enemy::pick_return_cell() const {
    for (uint16_t i = g_state->random.numbers[0] & 0xFE;; i = (i + 2) & 0xFE) {
        uint16_t cell = g_state->field.empty_cells[i / 2];
        g_state->objects.last_cell_tested = cell;
        if (return_cell_kind(cell) & (tile::Solid | tile::Occupied)) continue;
        bool taken = false;
        for (const object_list::Listed &o : object_list::from(kFirstOther)) taken |= o.cell() == cell || o.target() == cell;
        if (taken) continue;
        r_->cell = cell;
        return;
    }
}

void World3Enemy::away_tick() const {
    uint16_t frames = uint16_t(r_->away_frames + 1);
    r_->away_frames = frames;
    if (frames < kStayAwayFor) return;
    if (!(r_->busy & kReturning)) {
        pick_return_cell();
        r_->busy |= kReturning;
        pose_on_centre(kReturnAnim);
        r_->flags &= uint16_t(~kInvisible);
    }
    if ((r_->busy & kReturned) || r_->timer != kAnimationOver) return;
    r_->busy &= uint16_t(~kBusyBits);
    r_->hit_points = 1;
    r_->move = 0;
    r_->away_frames = 0;
    r_->walked_frames = 0;
    r_->target = r_->cell;
}

bool World3Enemy::teleport_tick() const {
    if (r_->mount_state & (mount::Turned | mount::Stunned)) return false;
    uint16_t walked = uint16_t(r_->walked_frames + 1);
    r_->walked_frames = walked;
    if (walked < kWalkFor) return false;
    if ((r_->busy & kVanishing) && (r_->busy & kVanished)) {
        away_tick();
        return true;
    }
    if (!(r_->busy & kVanishing)) {
        r_->busy |= kVanishing;
        pose_on_centre(kVanishAnim);
        r_->hit_points = kImmune;
        r_->away_frames = 0;
    }
    if (!(r_->busy & kVanished) && r_->timer == kAnimationOver) {
        r_->busy |= kVanished;
        r_->flags |= kInvisible;
    }
    return true;
}

void World3Enemy::update_teleporter() const {
    if (r_->mount_state & mount::Turned) {
        update_mount();
        return;
    }
    if (!(r_->busy & kBusyBits) && stunned_tick()) return;
    common_tick();
    if (!teleport_tick()) walk();
}

// ---------------------------------------------------------------------------------------------
// $99: the rider

void World3Enemy::pick_landing() const {
    update_tile();
    uint16_t cell = r_->cell;
    uint16_t side = 0;
    for (int16_t offset : kLandings) {
        uint16_t landing = uint16_t(cell + offset);
        if (!(cells::tile(landing) & tile::Solid)) {
            r_->landing_side = side;
            r_->landing_cell = landing;
            return;
        }
        side++;
    }
    r_->landing_side = side;                               // nowhere to go: straight up and down
    r_->landing_cell = cell;
}

void World3Enemy::fly_off() const {
    r_->busy |= kLaunchedBit;
    pick_landing();
    uint16_t side = r_->landing_side;
    r_->x_speed = rom::rider_flight(side, 0);
    r_->x_speed_fraction = rom::rider_flight(side, 1);
    r_->y_speed = rom::rider_flight(side, 2);
    r_->y_acceleration_fraction = rom::rider_flight(side, 3);
    r_->state = uint16_t((r_->state & 0xFF00) | rom::rider_flight_state(side));
    r_->y -= kRiseFrom;
}

void World3Enemy::land_or_bounce() const {
    stop_x();
    stop_y();
    update_tile();
    uint16_t cell = r_->cell;
    stage::CellCentre at = stage::Map::centre(cell);
    r_->x = at.x;
    r_->y = at.y;
    r_->state &= 0xFF00;
    r_->started = 0;
    r_->timer = 0;
    r_->animation_number = kRunAnim;
    r_->animation_flags &= uint16_t(~uint16_t(AnimFlag::Restart));
    if (cells::tile(cell) & tile::Solid) {                   // a bomb or block got there: one cell on
        r_->animation_number = kBounceAnim;
        r_->landing_cell += 2;
        r_->x_speed_fraction = 0x8000;
    } else {
        r_->busy |= kLanded;
    }
}

void World3Enemy::flight_tick() const {
    if (r_->animation_flags & uint16_t(AnimFlag::Hurt)) timer_done();
    accelerate();
    move();
    drift();
    limit_speed();
    flash();
    update_tile();
    note_gfx_cell();
    if (!(r_->busy & kFalling)) {
        if (r_->y_speed != 0) return;
        r_->busy |= kFalling;
    }
    if (r_->cell == r_->landing_cell) land_or_bounce();
}

void World3Enemy::update_rider() const {
    if (!(r_->busy & kLaunchedBit)) fly_off();
    else if (!(r_->busy & kLanded)) flight_tick();
    else update_generic();
}

}  // namespace enemy
