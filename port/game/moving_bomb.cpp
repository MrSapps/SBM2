// A bomb on the move (thrown.hpp): the per-frame code of the objects that stand for a bomb that flies,
// rolls after a kick or rides a belt, and of what flies off a blown up or knocked over thing.
#include "blocks.hpp"
#include "bombs.hpp"
#include "enemies_carried.hpp"
#include "object_list.hpp"
#include "player.hpp"
#include "rom.hpp"
#include "sound.hpp"
#include "stage.hpp"
#include "thrown.hpp"
#include "tiles.hpp"
#include "shared_constants.hpp"
#include "wram.hpp"
#include "data.hpp"

// The tables in the ROM that only this file reads.
namespace rom {
// ... of a bomb that bounces off a player or jumps again, and of an item that flies off.
inline uint32_t bounce_path(uint16_t distance, uint16_t direction) {
    return wram::rom24(wram::rom24(data::at(data::Name::BouncePaths) + uint16_t(distance * 4u)) + uint16_t(direction * 2u));
}
inline uint32_t item_path(uint16_t distance, uint16_t direction) {
    return wram::rom24(wram::rom24(data::at(data::Name::ThrowPaths) + distance * 4u) + direction * 2u);
}
// A random distance for them (by a random even number), and the ways back: of a rolling bomb, off a
// player, off a wall that sends things back.
inline uint16_t flight_distance(uint16_t random) { return wram::rom16(data::at(data::Name::MovingBombFlightDistance) + random); }
inline uint16_t turned_back(uint16_t direction) { return wram::rom16(data::at(data::Name::MovingBombTurnedBack) + uint16_t(direction * 2u)); }
inline uint16_t opposite(uint16_t direction) { return wram::rom16(data::at(data::Name::MovingBombOpposite) + direction); }
inline uint16_t sent_back(uint16_t direction) { return wram::rom16(data::at(data::Name::OppositeDirections) + direction); }
// The animation of a bomb (by its kind) or an item that falls into a pit.
inline uint16_t falling_bomb(uint8_t kind) { return wram::rom16(data::at(data::Name::MovingBombFallingBomb) + uint8_t(kind << 1)); }
inline uint16_t falling_item() { return wram::rom16(data::at(data::Name::MovingBombFallingItem)); }
}  // namespace rom

namespace thrown {
namespace {

constexpr uint16_t kRandomMask = 0x1E;

// Mode.
constexpr uint16_t kOnBelt = 0x0200;              // it rides a belt
constexpr uint16_t kParked = 0x0400;              // a rolling bomb that does nothing for now
constexpr uint16_t kTurnedRound = 0x1000;         // it has come off a wall that sends things back
constexpr uint16_t kFalls = 0x2000;               // it fell into a pit
// Status.
constexpr uint16_t kFlying = 0x0010, kRolling = 0x0020;
constexpr uint16_t kOutOfReach = 0x0800;          // (a player's:) dead
// Flags.
constexpr uint16_t kAbsent = 0x8000, kInvisible = 0x0040;
// BombKind.
constexpr uint8_t kPowerBomb = 0x02;              // knocks over whom it rolls into
constexpr uint8_t kJellyBomb = 0x08;              // bounces off what is in its way
constexpr uint16_t kKindMask = 0x1F;

constexpr uint16_t kTurnedByArrow = 0x0001, kIgnoresArrows = 0x8000;
constexpr uint16_t kClassMask = 0x0F00, kIntangible = 0x0400;   // Kind: things a bomb rolls through
constexpr uint16_t kDebris = 0x0200;              // Kind of an item that flies
constexpr uint16_t kFlightState = 0x000F, kSigns = 0x0003;      // State bits a flight sets

// Tiles.
constexpr uint16_t kBeltsEnd = 0x1B;
constexpr uint16_t kNoLanding = 0x11, kPitEdgeA = 0x12, kPitEdgeB = 0x13;
constexpr uint16_t kSoftBlockPicture = 0x1C02, kGoneX = 0x1FF, kGoneY = 0xF0;
constexpr uint16_t kWalkableOccupied = 0x50, kBouncer = 0xC0;
constexpr uint16_t kSendsBack = 0xCA, kPit = 0xC8;
constexpr uint16_t kArrowUp = 0x3C, kArrowDown = 0x3D, kArrowRight = 0x3E, kArrowLeft = 0x3F;
constexpr uint16_t kPictureMask = 0x03FF;         // TileGfxMap: 0 = no floor there

constexpr uint16_t kRollTolerance = 4, kArrowTolerance = 6, kBeltTolerance = 2;
constexpr uint16_t kRollSpeed = 2;
constexpr uint16_t kHopLift = 0x0E;               // how far above the floor a hop starts
constexpr uint16_t kItemLift = 0x10;
constexpr uint16_t kReach = 8, kCellSize = 0x10;
constexpr uint16_t kXyMask = 0x01FF;

// The position the object had before this frame's move (C1:0143): what it goes back to.

// A belt's pull (the player's fields of the same name, ObjectRecord::pulled_to).
constexpr uint16_t kBeltFast = 0x0001, kBeltReversed = 0x0002;  // ConveyorMode
constexpr uint16_t kSlowPullFrac = 0x8FFF, kFastPull = 2, kFastPullFrac = 0x4FFF;

// Enemies a landing bomb hits (C1:1F95).
constexpr uint16_t kFirstEnemyEntry = 5;
constexpr uint16_t kUntouched = 0x0800;           // State
constexpr uint16_t kPulledBombKind = 0xE9, kGadgetBit = 0x0040;
constexpr uint16_t kBounceOnly = 0x1000;          // +$C0: a bomb comes off it, and that is all
constexpr uint16_t kFirstHardType = 0x1A, kBlasterFirst = 0x24, kBlasterEnd = 0x29;

bool in_battle() { return g_state->mode.flags & game_mode::Battle; }

uint16_t step_along(uint16_t direction) {         // (anything but the first three counts as up)
    switch (direction) {
    case Right: return 2;
    case Left:  return uint16_t(-2);
    case Down:  return 0x80;
    default:    return uint16_t(-0x80);
    }
}

uint16_t cell_ahead(uint16_t cell, uint16_t to) { // (two directions at once: nowhere)
    switch (to) {
    case heading::Right: return uint16_t(cell + 2);
    case heading::Left:  return uint16_t(cell - 2);
    case heading::Down:  return uint16_t(cell + 0x80);
    case heading::Up:    return uint16_t(cell - 0x80);
    default:             return cell;
    }
}

uint16_t distance(uint16_t a, uint16_t b) {
    uint16_t d = uint16_t(a - b);
    return d & 0x8000 ? uint16_t(-d) : d;
}

// The nearest multiple of 16 on the first screen.
uint16_t to_grid(uint16_t v) { return uint16_t((v & 0xF0) + ((v & 0x0F) >= 8 ? 0x10 : 0)); }

// `visit` each listed object until it says true; whether one did.
template <class Visit>
bool any_listed(int first, Visit visit) {
    for (const object_list::Listed &o : object_list::from(first))
        if (visit(o)) return true;
    return false;
}

}  // namespace

// ---------------------------------------------------------------------------------------------
// The flight path

void Thrown::set_path(uint32_t path) const {
    r_->path = path;
}

// One frame of it: {state bits, x speed, y speed}. False: the path is over.
bool Thrown::follow_path() const {
    constexpr uint16_t kPathEnd = 0xFFFF, kPathEntry = 6;
    uint32_t path = r_->path;
    uint16_t bits = wram::rom16(path);
    if (bits == kPathEnd) return false;
    r_->state = uint16_t((r_->state & ~kFlightState) | bits);
    r_->x_speed = wram::rom16(path + 2);
    r_->y_speed = wram::rom16(path + 4);
    r_->path.skip(kPathEntry);
    return true;
}

// ---------------------------------------------------------------------------------------------
// The end of a bomb's way

// C1:3E86  It falls; when it is out of sight the bomb is gone and its owner may place another.
void Thrown::fall() const {
    if (r_->timer != kAnimationOver) return;     // (not Thrown::Timer)
    enemy::MovingBomb(ptr()).vanish_off_screen();
    if (r_->kind == kDebris) return;
    bombs::Bomb bomb(r_->bomb);
    player::Player::numbered(bomb.owner()).bomb_went_off();
    bomb.state() = 0;
}

// The item it runs over is gone.
void Thrown::clear_item() const {
    const uint16_t cell = r_->cell, gfx = r_->place;
    if (cells::picture(gfx) == item_picture::Skull) debris_of(cell, gfx);   // (it is not that easy to get rid of)
    else stage::Map::restore(cell, gfx);
}

// C0:8A09, C0:87FC, C1:328C  In a flame, over an item (which that is the end of), and its fuse:
// whether it has to go off now.
bool Thrown::goes_off() const {
    bombs::Bomb bomb(r_->bomb);
    uint16_t cell = r_->cell, type = cells::tile(cell) & tile::TypeMask;
    if (type == tile::Flame) {
        bomb.fuse() = 1;
        return true;
    }
    if (type == tile_type::Item) clear_item();
    return !bomb.held() && bomb.fuse() == 1;
}

// The fuse of a bomb on the move burns every other frame; a remote bomb's once it has been set off.
void Thrown::burn_fuse() const {
    constexpr uint8_t kSetOff = 4;                // a remote bomb with less has been set off
    if (!(g_state->frame.shown & 1) || (g_state->mode.flags & game_mode::BombsWait)) return;
    bombs::Bomb bomb(r_->bomb);
    uint8_t left = bomb.fuse();
    if ((bomb.state() & bombs::state::Held) && left >= kSetOff) return;   // (TicksAlways makes no difference here)
    if (left != 1) bomb.fuse() = uint8_t(left - 1);
}

// ---------------------------------------------------------------------------------------------
// On a belt

// C0:86B4-87A8  Somebody closer than a cell away on the side it is heading for (it does not mind who).
bool Thrown::somebody_ahead(uint16_t to) const {
    bool along_x = to == heading::Right || to == heading::Left;
    bool forth = to == heading::Right || to == heading::Down;
    const auto along = along_x ? &ObjectRecord::x : &ObjectRecord::y, across = along_x ? &ObjectRecord::y : &ObjectRecord::x;
    return any_listed(0, [&](const object_list::Listed &o) {
        if (o->flags & kAbsent) return false;
        if (distance(o->*across, r_->*across) >= kReach) return false;
        uint16_t gap = forth ? uint16_t(o->*along - r_->*along) : uint16_t(r_->*along - o->*along);
        return gap != 0 && gap < kCellSize;
    });
}

// C0:865F, 88C2  In a battle the belts move everything alike; this one stops before what is in its way.
void Thrown::mind_the_way() const {
    uint16_t to = heading();
    if (to && !somebody_ahead(to)) {
        uint16_t off_grid = (r_->x | r_->y) & 0x0F;
        if (off_grid >= 4 && off_grid < 12) return;          // between two cells
        uint16_t next = cell_ahead(r_->cell, to);
        uint16_t tile = cells::tile(next) & 0xFF;
        if (!(tile & tile::Occupied) || tile == tile::Item || !cells::under(next)) return;
        g_state->player.before.x = to_grid(r_->x);
        g_state->player.before.x_fraction = 0;
        g_state->player.before.y = to_grid(r_->y);
        g_state->player.before.y_fraction = 0;
    }
    r_->x_fraction = g_state->player.before.x_fraction;
    r_->x = g_state->player.before.x;
    r_->y_fraction = g_state->player.before.y_fraction;
    r_->y = g_state->player.before.y;
}

// C1:3114, 3177, 31DA, 323F  The belt goes on, or the next cell is free, or it is not at the end of this
// one yet; else it is put there.
bool Thrown::stopped_at_belts_end(uint16_t to) const {
    uint16_t cell = r_->cell;
    uint16_t tile = cells::tile(cell_ahead(cell, to)) & 0xFF;
    if (tile & tile::Occupied ? tile == tile::Item : tile >= cell_item::BeltRight && tile < kBeltsEnd) return false;
    stage::CellCentre centre = stage::Map::centre(cell);
    bool along_x = to == heading::Right || to == heading::Left;
    uint16_t &along = along_x ? r_->x : r_->y;
    const uint16_t middle = along_x ? centre.x : centre.y;
    if (distance(along, middle) >= kBeltTolerance) return false;
    along = middle;
    return true;
}

// C1:30B2  In a stage: the belt it lies on pulls it along the belt's middle.
void Thrown::be_pulled() const {
    uint16_t to, reversed;
    switch (r_->tile) {
    case cell_item::BeltRight: to = heading::Right, reversed = heading::Left; break;
    case cell_item::BeltLeft:  to = heading::Left, reversed = heading::Right; break;
    case cell_item::BeltUp:    to = heading::Up, reversed = heading::Down; break;
    case cell_item::BeltDown:  to = heading::Down, reversed = heading::Up; break;
    default: return;
    }
    bool along_x = to == heading::Right || to == heading::Left;
    stage::CellCentre centre = stage::Map::centre(r_->cell);
    if (along_x) r_->y = centre.y;
    else r_->x = centre.x;
    r_->x_pull = r_->x_pull_fraction = 0;
    r_->y_pull = r_->y_pull_fraction = 0;
    r_->pulled_to = 0;
    if (somebody_ahead(to) || stopped_at_belts_end(to)) return;
    uint16_t belts = g_state->arena.belts;
    bool fast = belts & kBeltFast;
    r_->*(along_x ? &ObjectRecord::x_pull : &ObjectRecord::y_pull) = fast ? kFastPull : 0;
    r_->*(along_x ? &ObjectRecord::x_pull_fraction : &ObjectRecord::y_pull_fraction) = fast ? kFastPullFrac : kSlowPullFrac;
    r_->pulled_to = belts & kBeltReversed ? reversed : to;
}

bool Thrown::rides_belt() const { return r_->mode & kOnBelt; }

void Thrown::roll_off_belt(uint16_t cell, uint16_t direction) const {
    constexpr uint16_t kStateKept = 0xFF00, kRollingState = 0x0400;
    r_->mode = 0;
    r_->cell_step = step_along(direction);
    r_->status = kRolling;
    const stage::CellCentre centre = stage::Map::centre(cell);
    r_->x = centre.x;
    r_->y = centre.y & g_state->stage.y_mask;
    clear_fractions();
    stop_x();
    stop_y();
    r_->x_pull = r_->x_pull_fraction = 0;
    r_->y_pull = r_->y_pull_fraction = 0;
    r_->pulled_to = 0;
    r_->state = (r_->state & kStateKept) | rom::flight_flags(direction) | kRollingState;
    r_->facing = direction;
    (direction == Right || direction == Left ? r_->x_speed : r_->y_speed) = kRollSpeed;
}

void Thrown::ride_belt() const {
    if (in_battle()) {
        if (goes_off()) land();
        else mind_the_way();
    } else {
        be_pulled();
        if (goes_off()) land();
    }
}

// ---------------------------------------------------------------------------------------------
// Rolling after a kick

// C1:050E  Somebody else is heading for `cell`: the bomb no longer counts as being anywhere.
bool Thrown::someone_heads_for(uint16_t cell) const {
    bool taken = any_listed(0, [&](const object_list::Listed &o) {
        return o.ptr() != ptr() && (o->state & 0x8000) && o.target() == cell;
    });
    if (taken)
        any_listed(0, [&](const object_list::Listed &o) {
            if (o.ptr() != ptr()) return false;
            o.cell() = 0;
            o.target() = 0;
            return true;
        });
    return taken;
}

// C0:8537  Whether nobody is in its way. A power bomb knocks over the player it rolls into.
bool Thrown::way_is_clear(uint16_t next) const {
    constexpr uint16_t kNotInTheWay = kOutOfReach | kFlying;
    const uint16_t cell = r_->cell;
    const bool power = r_->bomb_kind & kPowerBomb;
    std::optional<Object> knocked;
    bool blocked = any_listed(0, [&](const object_list::Listed &o) {
        if (o.ptr() == ptr() || (o->flags & kAbsent)) return false;
        if ((o->kind & kClassMask) == kIntangible || (o->status & kNotInTheWay)) return false;
        if (power && o.ptr() < kFirstNonPlayer) {
            if (o->cell == cell) knocked = o;
            return knocked.has_value();
        }
        return someone_heads_for(next) || o->cell == next;
    });
    if (!knocked) return !blocked;
    player::Player who(knocked->ptr());
    if (who.lifts_bomb()) scatter_from(*knocked);
    who.knock_down();
    return true;
}

// C0:8613  Back the way it came, from the middle of its cell.
void Thrown::turn_back() const {
    stage::CellCentre centre = stage::Map::centre(r_->cell);
    r_->x = centre.x;
    r_->y = centre.y;
    r_->state ^= kFlightState;
    uint16_t direction = rom::turned_back(r_->facing);
    r_->facing = direction;
    if (direction == Right) g_state->objects.last_step = 2;
    r_->cell_step = step_along(direction);
}

// C1:0000  Over the bomb on its cell and on.
void Thrown::hop_over() const {
    r_->status = kFlying;
    r_->y -= kHopLift;
    stop_x();
    stop_y();
    set_path(rom::throw_path(1, r_->facing));
    // (Not its own kind: that of the bomb kicked last.)
    const uint8_t kind = bombs::Bomb(g_state->bombs.last_kicked).state() & kKindMask;
    r_->bomb_kind = kind;
    r_->animation_set = rom::bomb_sprite(kind);
}

// C1:0F81  An arrow on the floor turns it, once.
void Thrown::follow_arrow() const {
    uint16_t tile = cells::tile(r_->cell);
    if ((tile & tile::TypeMask) < kArrowUp) {
        r_->arrow_state = 0;
        return;
    }
    if (r_->arrow_state & (kIgnoresArrows | kTurnedByArrow)) return;
    g_state->objects.last_step = kArrowTolerance;
    if (!near_cell_centre(kArrowTolerance)) return;
    r_->arrow_state |= kTurnedByArrow;
    stop_at_cell_centre();
    switch (tile) {
    case kArrowUp:    roll_towards(Up); break;
    case kArrowDown:  roll_towards(Down); break;
    case kArrowRight: roll_towards(Right); break;
    case kArrowLeft:  roll_towards(Left); break;
    }
}

void Thrown::roll_towards(Direction direction) const {
    bool along_x = direction == Right || direction == Left;
    bool back = direction == Left || direction == Up;
    uint16_t sign = along_x ? RunsLeft : RunsUp;
    r_->state = uint16_t((r_->state & ~sign) | (back ? sign : 0));
    r_->*(along_x ? &ObjectRecord::x_speed : &ObjectRecord::y_speed) = kRollSpeed;
    r_->cell_step = step_along(direction);
    r_->facing = direction;
}

void Thrown::roll() const {
    if (r_->mode & kParked) return;
    if (goes_off()) {
        land();
        return;
    }
    auto bump = [this] { r_->bomb_kind & kJellyBomb ? turn_back() : land(); };
    const uint16_t next = uint16_t(r_->cell + r_->cell_step);
    if (!way_is_clear(next)) {
        bump();
        return;
    }
    g_state->objects.last_step = kRollTolerance;
    if (near_cell_centre(kRollTolerance)) {
        uint16_t tile = cells::tile(next) & 0xFF;
        if ((tile & tile::Occupied) && tile != tile::Item && tile != kWalkableOccupied) {
            if (tile == kBouncer) turn_back();
            else if (cells::tile(r_->cell) == tile::BombTicking) hop_over();
            else bump();
            return;
        }
    }
    follow_arrow();
}

// ---------------------------------------------------------------------------------------------
// Coming down

// C1:3ECD  A wall that sends things back turns it round, once.
void Thrown::turn_at_wall() const {
    if ((r_->mode & kTurnedRound) || r_->tile != kSendsBack) return;
    r_->mode |= kTurnedRound;
    r_->facing = rom::sent_back(r_->facing);
    r_->state ^= kSigns;
}

// C1:3E11  Over a pit it falls.
void Thrown::fall_into_pit() const {
    if ((r_->mode & kFalls) || r_->tile != kPit) return;
    r_->mode |= kFalls;
    uint16_t animation = r_->kind == kDebris ? rom::falling_item() : rom::falling_bomb(r_->bomb_kind);
    r_->animation_set = animation;
    r_->pad = animation;
    r_->control = uint16_t((r_->control | 0x2000) & 0x3FFF);
    r_->timer = 0;
    r_->flags &= uint16_t(~kInvisible);
    stop_x();
    stop_y();
}

// C1:2F6C  Over a place without floor it goes on to the next cell that has some (round the stage if need be).
void Thrown::skip_missing_floor() const {
    if (r_->bomb_kind & kJellyBomb) return;
    if (cells::picture(r_->place) & kPictureMask) return;
    if (r_->mode & kFalls) return;
    uint16_t direction = r_->facing;
    uint16_t dx = 0, dy = 0;
    if (direction & Right) dx = kCellSize;
    else if (direction & Left) dx = uint16_t(-kCellSize);
    else if (direction & Down) dy = kCellSize;
    else if (direction & Up) dy = uint16_t(-kCellSize);
    else return;
    uint16_t x = r_->x, y = r_->y;
    for (;;) {
        uint16_t gfx = stage::Map::gfx_index_at(x, y);
        g_state->objects.last_cell_tested = gfx;
        if (cells::picture(gfx) & kPictureMask) {
            r_->place = gfx;
            break;
        }
        if (dx) x = uint16_t(x + dx) & kXyMask;
        else y = uint16_t(y + dy) & kXyMask;
    }
    if (dx) r_->x = x;
    else r_->y = y;
    update_tile();
}

// C0:93D1  One more hop the way it goes.
void Thrown::hop_on() const {
    stop_x();
    stop_y();
    r_->distance = 0;
    set_path(rom::throw_path(0, r_->facing));
    if (!in_battle()) {
        turn_at_wall();
        fall_into_pit();
    }
    skip_missing_floor();
}

void Thrown::face_anywhere() const {
    uint16_t direction = rom::scatter_direction(g_state->random.numbers[4] & kRandomMask);
    r_->facing = direction;
    r_->state = uint16_t((r_->state & 0xFF00) | rom::flight_flags(direction));
}

// C0:93A2  Somebody or something is where it comes down.
void Thrown::bounce() const {
    if (r_->bomb_kind & kJellyBomb) face_anywhere();
    hop_on();
}

// C0:92FB  A jelly bomb does not stay down.
void Thrown::jump_again() const {
    face_anywhere();
    stop_x();
    stop_y();
    set_path(rom::bounce_path(rom::flight_distance(g_state->random.numbers[2] & kRandomMask), r_->facing));
    stage::CellCentre centre = stage::Map::centre(r_->cell);
    r_->x = centre.x;
    r_->y = centre.y & g_state->stage.y_mask;
}

// C0:8E0A  Off the head of a player who holds a bomb up, back to where it came from.
void Thrown::bounce_off_player(Object who) const {
    r_->x = who->x;
    r_->y = who->y;
    stop_x();
    stop_y();
    uint16_t direction = r_->facing;
    set_path(rom::bounce_path(r_->distance, direction));
    r_->facing = rom::opposite(direction);
}

// C0:8D6A  The players on its cell.
bool Thrown::hits_players() const {
    bool hit = false;
    for (uint16_t n = 0; n < kPlayers; n++) {
        player::Player who = player::Player::numbered(uint8_t(n));
        Object o(who.ptr());
        if ((o->state & player::state::Dying) || (o->status & kOutOfReach)) continue;
        if (o->cell != r_->cell) continue;
        if (who.lifts_bomb()) {
            bool holds_power = o->bomb_kind & kPowerBomb;
            if (!(r_->bomb_kind & kPowerBomb) || holds_power) {
                bounce_off_player(o);
                hit = true;
                continue;
            }
            scatter_from(o);          // the heavier one: it loses its bomb
        }
        if (who.shielded()) continue;
        bounce();
        who.knock_down();
        hit = true;
    }
    return hit;
}

// C1:1F95  The enemies on its cell.
bool Thrown::hits_enemy() const {
    bool struck = false;
    any_listed(kFirstEnemyEntry, [&](const object_list::Listed &o) {
        if (o.ptr() == ptr() || o->cell != r_->cell || (o->state & kUntouched)) return false;
        uint16_t kind = o->kind;
        if (kind != kPulledBombKind && (kind & (kGadgetBit | 0xFF00))) return false;
        bounce();
        if ((o->arrow_state & kBounceOnly) || kind == kPulledBombKind) return true;
        uint16_t type = kind & 0x3F;
        if (type >= kFirstHardType && (type < kBlasterFirst || type >= kBlasterEnd)) return false;
        enemy::Enemy(o.ptr()).struck();
        struck = true;
        return true;
    });
    return struck;
}

// C0:8C6F  Something rides the belt on its cell.
bool Thrown::belt_is_taken() const {
    return any_listed(0, [&](const object_list::Listed &o) {
        return o->cell == r_->cell && (o->mode & kOnBelt);
    });
}

// C1:04A0  In a battle: another bomb or thing is on its cell, or heading for it.
bool Thrown::cell_is_taken() const {
    if (!in_battle()) return false;
    const uint16_t cell = r_->cell;
    return any_listed(kPlayers, [&](const object_list::Listed &o) {
        if (o.ptr() == ptr() || !(o->state & 0x8000) || (o->status & kFlying)) return false;
        return o.target() == cell || o->cell == cell;
    });
}

void Thrown::come_down() const {
    sound::play(sound::Effect::BombLands);
    r_->flags |= kInvisible;
    const uint16_t under = g_state->bombs.tile_under;
    bool on_belt = under >= cell_item::BeltRight && under < kBeltsEnd;
    if ((on_belt && belt_is_taken()) || cell_is_taken() || under == kNoLanding || (under & tile::Occupied)) {
        bounce();
        return;
    }
    if (!in_battle() && hits_enemy()) return;
    if (hits_players()) return;
    if ((r_->bomb_kind & kJellyBomb) && bombs::Bomb(r_->bomb).fuse() != 1) jump_again();
    else land();
}

void Thrown::fly() const {
    r_->flags &= uint16_t(~kInvisible);
    if (!follow_path()) come_down();
}

// ---------------------------------------------------------------------------------------------

void Thrown::update() const {
    g_state->bombs.tile_under = cells::tile(r_->cell);
    if (r_->mode & kFalls) {
        fall();
        return;
    }
    burn_fuse();
    uint16_t status = r_->status;
    if (status & kFlying) fly();
    else if (status & kRolling) roll();
    else if (r_->mode & kOnBelt) ride_belt();
}

// C0:9543  The block lies on the cell it has got to, and the object is gone.
void Thrown::settle_block() const {
    r_->state = 0;
    stop_x();
    stop_y();
    r_->x = kGoneX;
    r_->y = kGoneY;
    cells::tile(r_->cell) = tile::SoftBlock;
    cells::picture(r_->place) = kSoftBlockPicture;
}

void Thrown::slide_block() const {
    const uint16_t cell = r_->cell, type = cells::tile(cell) & tile::TypeMask;
    if (type == tile::Flame) {
        const uint16_t x = r_->x;
        settle_block();
        blocks::DissolvingBlock::start_pushed(cell, r_->place, x);
        return;
    }
    if (type == tile_type::Item) clear_item();
    const uint16_t next = uint16_t(cell + r_->cell_step);
    const bool taken = any_listed(0, [&](const object_list::Listed &o) {
        return !(o->status & (kOutOfReach | kFlying)) && (someone_heads_for(next) || o->cell == next);
    });
    const uint8_t ahead = uint8_t(cells::tile(next));
    if (taken || ((ahead & tile::Occupied) && ahead != tile::Item)) settle_block();
}

void Thrown::update_debris() const {
    if (r_->mode & kFalls) {
        fall();
        return;
    }
    if (follow_path()) return;
    sound::play(sound::Effect::ItemLands);
    const uint16_t cell = r_->cell, tile = cells::tile(cell);
    if (tile == kPitEdgeA || tile == kPitEdgeB || tile == kNoLanding || (tile & tile::Occupied) || tile == tile::Flame) {
        hop_on();
        return;
    }
    cells::picture(r_->place) = r_->debris_code;
    cells::tile(cell) = tile::Item;
    enemy::MovingBomb(ptr()).vanish_off_screen();
}

std::optional<Thrown> Thrown::item_from(Object loser, uint16_t picture, uint16_t count) {
    auto spawned = Object::spawn_from(rom::kDebrisRecord);
    if (!spawned) return std::nullopt;
    Thrown t(*spawned);
    t->x = loser->x;
    t->y = uint16_t(loser->y - kItemLift) & g_state->stage.y_mask;
    t->debris_code = picture;
    t.stop_new();
    uint16_t random = g_state->random.numbers[count] & kRandomMask;
    uint16_t direction = rom::scatter_direction(random);
    t->facing = direction;
    t->state |= rom::flight_flags(direction);
    t.set_path(rom::item_path(rom::flight_distance(random), direction));
    t->animation_set = spin(direction);
    return t;
}

}  // namespace thrown
