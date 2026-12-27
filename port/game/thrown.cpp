// Thrown bombs: see thrown.hpp.
#include "thrown.hpp"
#include "bombs.hpp"
#include "object_list.hpp"
#include "sound.hpp"

#include "enemies_carried.hpp"
#include "rom.hpp"
#include "stage.hpp"
#include "tiles.hpp"
#include "data.hpp"

// The tables in the ROM that only this file reads.
namespace rom {
// Thrown bombs: the record they start from, the object flags a flight direction (2 right, 4
// left, 8 down, $10 up) sets, the direction a dying player's bomb flies off in (picked by the
// frame's random number), and the path of a throw by direction and distance in cells.
constexpr data::Ref kThrownRecord = data::Name::ThrownRecord;
}  // namespace rom

namespace thrown {
namespace {

constexpr uint16_t kFirstObjectEntry = 5;         // the players and the first effect are not looked at

constexpr uint16_t kLiftedY = 0x10;               // a thrown bomb starts this far above its thrower
constexpr uint16_t kFlying = 0x10, kSliding = 0x20;   // its +$52
// The conveyor arena ($7E5D60 bit 15): the cells of its two levers, and how far each has been pulled.
constexpr uint16_t kUpperLeverCell = 0x0410, kLowerLeverCell = 0x0510;
constexpr uint16_t kLeverPulled = 0;
constexpr uint16_t kSlidingState = 0x9400, kSlidingMode = 0x0200;
constexpr uint16_t kMotionFlags = 0x000F;         // State: which way it moves, whether it brakes
constexpr uint16_t kRollingSpeed = 2;
constexpr uint16_t kNotOnArrow = 0x8000;
constexpr uint16_t kDefaultDistance = 3, kScatterDistance = 1, kLastDistance = 5;
constexpr uint16_t kBattleFirst = 2, kStageFirst = 3;   // the nearest cell the search looks at
constexpr uint16_t kStepAcross = 2, kStepDown = 0x80;   // cell offsets of a step right / down
constexpr uint16_t kUpFromStage = 6;              // in stages from this one on a bomb thrown at nothing goes up
constexpr uint16_t kFacingMask = 0x1F, kRandomMask = 0x1E;
constexpr uint16_t kBeltOwnerMask = 0x0F;
constexpr uint16_t kDebrisRaise = 0x0E;           // debris starts this far above the cell's centre
constexpr uint16_t kDebrisDistance = 3;
constexpr uint16_t kDebrisFacingRight = 0, kDebrisFacingLeft = 4, kDebrisFacingOther = 2;

// The rolling counter picks one of the frame's random words, and that a direction.
uint16_t next_direction() {
    uint16_t roll = (g_state->bombs.random_step + 2) & kRandomMask;
    g_state->bombs.random_step = roll;
    return rom::scatter_direction(g_state->random.numbers[roll / 2] & kRandomMask);
}

bool player_on(uint16_t cell) {
    for (uint16_t p = 0x8000; p < 0x8400; p += 0x100)
        if (Object(p)->cell == cell) return true;
    return false;
}

bool object_on(uint16_t cell) {
    for (const object_list::Listed &o : object_list::from(kFirstObjectEntry))
        if (o.cell() == cell) return true;
    return false;
}

// C0:2DCF (battle) / C1:2015 (stage)  How far the thrower's bomb flies: the number of cells to
// the first player (battle) or object (stage) in its way, looking from the second (battle) or
// third (stage) cell to the fifth; three if none is there or the thrower faces nowhere.
uint16_t landing_distance(Object thrower, bool battle) {
    uint16_t step;
    switch (thrower->facing) {
    case Right: step = kStepAcross; break;
    case Left:  step = uint16_t(-kStepAcross); break;
    case Down:  step = kStepDown; break;
    case Up:    step = uint16_t(-kStepDown); break;
    default:    return kDefaultDistance;
    }
    uint16_t cell = thrower->cell;
    for (uint16_t n = battle ? kBattleFirst : kStageFirst; n <= kLastDistance; n++) {
        uint16_t at = uint16_t(cell + n * step);
        if (battle ? player_on(at) : object_on(at)) return n;
    }
    return kDefaultDistance;
}

bool in_battle() { return g_state->mode.flags & game_mode::Battle; }

}  // namespace

// What the throw and the scatter share: the bomb starts over the thrower, a little above it.
void Thrown::start_over(Object thrower) {
    r_->bomb = thrower->bomb;
    r_->x = thrower->x;
    r_->y = uint16_t(thrower->y - kLiftedY) & g_state->stage.y_mask;
    r_->status = kFlying;
    stop_x();
    stop_y();
    r_->bomb_kind = thrower->bomb_kind;
}

// The direction (it goes into the state too) and the path, which depends on it and the distance.
void Thrown::aim(uint16_t direction, uint16_t distance) {
    r_->facing = direction;
    r_->state = r_->state | rom::flight_flags(direction);
    set_path(rom::throw_path(distance, direction));
}

// A thrown bomb: aimed, with the distance kept and the bomb's own sprite.
void Thrown::fly(uint16_t direction, uint16_t distance) {
    aim(direction, distance);
    r_->distance = distance;
    r_->animation_set = rom::bomb_sprite(r_->bomb_kind);
}

std::optional<Thrown> Thrown::throw_from(Object thrower) {
    auto spawned = Object::spawn_from(rom::kThrownRecord);
    if (!spawned) return std::nullopt;
    Thrown t(*spawned);
    t.start_over(thrower);
    t->owner = thrower->own_palette;
    t->mode = 0;
    uint16_t direction = thrower->facing & kFacingMask;
    if (!direction)
        direction = (!in_battle() && (g_state->stage.number & 0x0F) >= kUpFromStage) ? Up : Down;
    t.fly(direction, landing_distance(thrower, in_battle()));
    t->flight_time = 1;
    sound::play(sound::Effect::BombThrown);
    return t;
}

std::optional<Thrown> Thrown::scatter_from(Object dying) {
    auto spawned = Object::spawn_from(rom::kThrownRecord);
    if (!spawned) return std::nullopt;
    Thrown t(*spawned);
    t.start_over(dying);
    t->owner = dying->owner;
    t.fly(rom::scatter_direction(g_state->random.numbers[0] & kRandomMask), kScatterDistance);
    return t;
}

bool Thrown::slides() const { return r_->status & kSliding; }

// C0:8CC6  A bomb thrown onto one of the levers pulls it.
void Thrown::pull_lever() const {
    if (!(r_->status & kFlying)) return;
    if (r_->cell == kUpperLeverCell) g_state->arena.belt_lever.step = kLeverPulled;
    else if (r_->cell == kLowerLeverCell) g_state->arena.speed_lever.step = kLeverPulled;
}

void Thrown::land() const {
    if (g_state->stage.belts_run & 0x8000) pull_lever();
    const enemy::MovingBomb object(ptr());       // (the enemies' bombs land the same way)
    object.note_gfx_cell();
    update_tile();
    object.land_bomb(bombs::Bomb(r_->bomb));
}

std::optional<Thrown> Thrown::slide_from(bombs::Bomb on_belt) {
    on_belt.state() = on_belt.state() | bombs::state::Frozen;
    g_state->player.hazard_cell = on_belt.cell();
    auto spawned = Object::spawn_from(rom::kThrownRecord);
    if (!spawned) return std::nullopt;
    Thrown t(*spawned);
    t->cell_step = g_state->objects.last_step;
    t->cell = on_belt.cell();
    stage::CellCentre c = stage::Map::centre(on_belt.cell());
    t->x = c.x;
    t->y = c.y & g_state->stage.y_mask;
    t->bomb = on_belt.ptr();
    uint8_t owner = on_belt.owner() & kBeltOwnerMask;
    t->owner = owner;
    t->owner_copy = owner;
    t->mode = kSlidingMode;
    t->state = kSlidingState;
    t.stop_x();
    t.stop_y();
    uint8_t set = on_belt.state() & bombs::state::AnimSet;
    t->bomb_kind = set;
    t->animation_set = rom::bomb_sprite(set);
    t->flight_time = 0;
    stage::Map::restore(on_belt.cell(), on_belt.gfx());
    return t;
}

std::optional<Thrown> Thrown::bounce_off(bombs::Bomb bomb) {
    bomb.state() = bomb.state() | bombs::state::Frozen;
    auto spawned = Object::spawn_from(rom::kThrownRecord);
    if (!spawned) return std::nullopt;
    Thrown t(*spawned);
    t->cell_step = g_state->objects.last_step;
    t->cell = bomb.cell();
    t->bomb = bomb.ptr();
    t->owner = bomb.owner() & kBeltOwnerMask;
    t->status = kFlying;
    stage::CellCentre c = stage::Map::centre(bomb.cell());
    t->x = c.x;
    t->y = uint16_t(c.y - kDebrisRaise);
    t.stop_x();
    t.stop_y();
    t.aim(next_direction(), kScatterDistance);
    uint8_t set = bomb.state() & bombs::state::AnimSet;
    t->bomb_kind = set;
    t->animation_set = rom::bomb_sprite(set);
    t->flight_time = 0;
    stage::Map::restore(bomb.cell(), bomb.gfx());
    bomb.clear_blast_map();
    return t;
}

void Thrown::roll_off(Object pusher, uint16_t cell, uint16_t direction, uint16_t step) const {
    r_->cell_step = step;
    r_->cell = cell;
    const stage::CellCentre c = stage::Map::centre(cell);
    r_->x = c.x;
    r_->y = c.y & g_state->stage.y_mask;
    stop_x();
    stop_y();
    r_->facing = direction;
    r_->state = r_->state | rom::flight_flags(direction) | (pusher->state & kMotionFlags);
    (direction == Right || direction == Left ? r_->x_speed : r_->y_speed) = kRollingSpeed;
    r_->flight_time = 0;
}

std::optional<Thrown> Thrown::roll_from(bombs::Bomb bomb, Object kicker, uint16_t direction, uint16_t step) {
    bomb.state() = bomb.state() | bombs::state::Frozen;
    bomb.clear_blast_map();
    auto spawned = Object::spawn_from(rom::kThrownRecord);
    if (!spawned) return std::nullopt;
    const Thrown t(*spawned);
    t.roll_off(kicker, bomb.cell(), direction, step);
    t->bomb = bomb.ptr();
    t->owner = bomb.owner() & kBeltOwnerMask;
    t->status = kSliding;
    t->arrow_state = kNotOnArrow;
    t->mode = 0;
    const uint8_t set = bomb.state() & bombs::state::AnimSet;
    t->bomb_kind = set;
    t->animation_set = rom::bomb_sprite(set);
    stage::Map::restore(bomb.cell(), bomb.gfx());
    sound::play(sound::Effect::BombKicked);
    return t;
}

uint16_t Thrown::spin(uint16_t direction) {
    return (direction & Right) ? kDebrisFacingRight : (direction & Left) ? kDebrisFacingLeft : kDebrisFacingOther;
}

void Thrown::stop_new() const {
    const uint16_t y_fraction = r_->y_speed_fraction;
    stop_x();
    stop_y();
    r_->y_speed_fraction = y_fraction;
}

std::optional<Thrown> Thrown::debris_of(uint16_t cell, uint16_t gfx) {
    auto spawned = Object::spawn_from(rom::kDebrisRecord);
    if (!spawned) return std::nullopt;
    Thrown t(*spawned);
    stage::CellCentre c = stage::Map::centre(cell);
    t->x = c.x;
    t->y = uint16_t(c.y - kDebrisRaise);
    t->debris_code = item_picture::Skull;
    t.stop_new();
    uint16_t direction = next_direction();
    t.aim(direction, kDebrisDistance);
    t->animation_set = spin(direction);
    stage::Map::restore(cell, gfx);
    return t;
}

}  // namespace thrown
