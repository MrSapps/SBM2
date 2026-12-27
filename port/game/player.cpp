// The player: see player.hpp.
#include "player.hpp"

#include "bombs.hpp"
#include "object_list.hpp"
#include "objects.hpp"
#include "stage.hpp"
#include "sound.hpp"
#include "wram.hpp"
#include "thrown.hpp"
#include "tiles.hpp"
#include "data.hpp"

// The tables in the ROM that only this file reads.
namespace rom {
// What a player does with a bomb it throws: its pose by facing, and the one for picking it up.
inline uint16_t throw_pose(uint16_t facing) { return wram::rom16(data::at(data::Name::PlayerThrowPose) + facing); }
inline uint16_t lift_pose(uint16_t facing) { return wram::rom16(data::at(data::Name::PlayerLiftPose) + facing); }
}  // namespace rom

namespace player {
namespace {

constexpr uint16_t kFirstObject = 0x8400;         // objects below this are the players
constexpr uint16_t kObjectCarriesBit = 0x0100;    // (a thing a player can stand on a bomb with)
constexpr uint16_t kObjectKindOnBomb = 0x29;
constexpr uint16_t kSpecialRangeStage = 6;
constexpr unsigned kMaxBombsOutside = 9;          // outside battle, only nine bombs at once
constexpr uint8_t kNineCells = 9;
constexpr uint16_t kFuseTicks = 0x48;
constexpr uint16_t kFlashFrames = 0xC0;
constexpr uint16_t kHurtRange = 0x1C;             // animation sets of a hurt / dead player
constexpr uint16_t kDeadRange = 0x1E;
constexpr uint16_t kBombSerialStep = 1;
constexpr uint16_t kAnimHazard = 7;
constexpr uint16_t kAnimLifting = 8;
constexpr uint16_t kModeHazard1 = 0xC8, kModeHazard2 = 0xD0;   // $B9 values of the stage hazards
constexpr uint16_t kHurtFrames = 4;               // animation / frame numbers of a mount lost
constexpr uint16_t kSpriteHurt = 0x10;
constexpr uint16_t kLouieFreed = 0x0FFF;
constexpr uint16_t kLouieRunsAway = 0x8001;
constexpr uint8_t kMinFuseToLift = 4;             // a bomb about to go off cannot be picked up

namespace pad { constexpr uint16_t BombButton = 0x0080, Stop = 0x0040, Detonate = 0x8000; }
namespace kind { constexpr uint8_t Thrower = 2, Counts3 = 3, Counts6 = 6; }
namespace bomb_kind { constexpr uint8_t Power = 0x02; }   // one at a time, reaches nine cells

// A player with the bomb button: the steps only this file needs.
class Bomber : public Player {
public:
    explicit Bomber(const Player &p) : Player(p) {}
    bool new_press(uint16_t button, uint16_t held) const;
    bool rides_a_shuttle() const;
    bool bomb_in_the_way() const;
    bool object_in_the_way() const;
    std::optional<bombs::Bomb> place_bomb() const;
    uint8_t blast_range() const;
};
}  // namespace

// ---------------------------------------------------------------------------------------------
// The buttons

void Player::bomb_buttons() const {
    const Bomber self(*this);
    if (!(r_->state & state::Live) || (r_->state & state::Dying)) return;
    if (r_->status & status::Stunned) return;
    if ((r_->mode & mode::Absent) && !self.rides_a_shuttle()) return;
    bomb_button();
    detonate_button();
    stop_button();
}

// C0:2975  On a shuttle platform the player counts as absent, but may still use its bombs.
bool Bomber::rides_a_shuttle() const {
    constexpr uint16_t kShuttle = 0x00DC, kCarrying = 0x0800;
    const Object platform(r_->louie | 0x8000);
    return platform->kind == kShuttle && (platform->move & kCarrying);
}

// Whether `button` went down this frame; `held` is the Ctrl bit that remembers it.
bool Bomber::new_press(uint16_t button, uint16_t held) const {
    if (!(r_->pad & button)) {
        r_->control &= uint16_t(~held);
        return false;
    }
    if (r_->control & held) return false;
    r_->control |= held;
    return true;
}

void Player::detonate_button() const {
    const Bomber self(*this);
    constexpr int kMostPlayers = 8;
    if (self.new_press(pad::Detonate, ctrl::DetonateHeld)) bombs::detonate_oldest(uint8_t(number() % kMostPlayers));
}

void Player::stop_button() const {
    const Bomber self(*this);
    if (!self.new_press(pad::Stop, ctrl::StopHeld)) return;
    for (const Object &o : object_list::all()) {
        if (o.ptr() < kFirstObject) continue;
        const thrown::Thrown bomb{o};
        if (bomb.slides() && bomb->owner == number() &&
            cells::tile(bomb->cell) != tile::BombTicking)
            bomb.land();
    }
}

// ---------------------------------------------------------------------------------------------
// Bombs of a player

namespace {
unsigned bombs_out() {
    unsigned n = 0;
    while (bombs::listed(n)) ++n;
    return n;
}
}  // namespace

Player Player::owner_of(bombs::Bomb b) {
    if (b.state() & bombs::state::AltAnim) return Player(0x8500);     // the special thrower's object
    return numbered(b.owner());
}

void Player::bomb_went_off() const {
    uint8_t out = r_->kit.placed;
    if (out) r_->kit.placed = --out;
    uint8_t type = r_->kit.disease;
    uint8_t left;
    if (type == kind::Counts3) left = 0;
    else if (type == kind::Counts6) left = out ? 0 : 1;
    else left = uint8_t(r_->kit.bombs - r_->kit.placed);
    r_->kit.bombs_left = left;
}

// C0:31EB  A bomb already lies under the player (or the tile there does not take one).
bool Bomber::bomb_in_the_way() const {
    uint16_t t = r_->tile & tile::TypeMask;
    if (t == tile_type::NoBombs) return true;
    if (t == tile::Flame) return false;
    for (int i = 0; auto b = bombs::listed(i); i++)
        if (b->ticking() && b->gfx() == r_->place) return true;
    return false;
}

// C0:319A  An object that can sit on a bomb stands on the player's cell.
bool Bomber::object_in_the_way() const {
    for (const object_list::Listed &o : object_list::all()) {
        if (o.ptr() < kFirstObject) continue;
        uint16_t what = o->kind;
        if (!(what & kObjectCarriesBit) && (what & tile::TypeMask) != kObjectKindOnBomb) continue;
        if (o.target() == r_->cell || o->cell == r_->cell) return true;
    }
    return false;
}

// The bomb's range: the player's, or nine cells on the listed cells (stage 6 and world 1).
uint8_t Bomber::blast_range() const {
    uint16_t stage = g_state->stage.number;
    if (stage == kSpecialRangeStage || (stage & 0xF0) == 0x10) {
        for (const CellPlace &spot : g_state->field.special)
            if (spot.cell == r_->cell) return kNineCells;
    }
    return r_->kit.range;
}

// C0:34C0  Put a bomb of the player's in the first free slot.
std::optional<bombs::Bomb> Bomber::place_bomb() const {
    auto slot = bombs::Bomb::allocate();
    if (!slot) return std::nullopt;
    bombs::Bomb b = *slot;
    uint8_t kind = r_->kit.bomb_kind;
    if ((kind & bomb_kind::Power) && r_->kit.placed) kind = 0;
    r_->bomb_kind = kind;
    b.state() = uint16_t(kind) | bombs::state::Live;
    b.gfx() = r_->place;
    b.fuse() = kFuseTicks;
    b.owner() = uint8_t(number());
    b.attributes() = uint8_t((number() + 1) << 2);
    b.range() = blast_range();
    uint16_t serial = r_->kit.serial + kBombSerialStep;
    r_->kit.serial = serial;
    b.serial() = uint8_t(serial);
    b.timer() = 1;
    b.frame() = 0;
    b.cell() = r_->cell;
    cells::tile(b.cell()) = tile::BombTicking;
    if (b.state() & bomb_kind::Power) b.range() = kNineCells;
    return b;
}

// C0:2CAF  The bomb button of a player in a special move: it throws its bomb.
void Player::special_move() const {
    r_->status = status::Stunned;
    r_->animation_set = rom::throw_pose(r_->facing);
    r_->animation_frame = r_->animation - 1;
    r_->control = (r_->control | ctrl::NewAnimation) & ctrl::Mask;
    thrown::Thrown::throw_from(Object(ptr()));
}

// C0:3055  A thrower places a bomb on every second press.
bool Player::thrower_places() const {
    r_->control = r_->control ^ ctrl::Alternate;
    if (!(r_->control & ctrl::Alternate)) return false;
    r_->control = r_->control & ~ctrl::BombHeld;
    return !(r_->tile & tile::Occupied);
}

// C0:2F6E  Pick up the bomb on the player's cell: only its own, and not one about to go off.
void Player::pick_up_bomb() const {
    if (r_->status & (status::OutOfReach | status::Stunned | status::CarriesBomb)) return;
    for (int i = 0; i < bombs::kSlots; i++) {
        bombs::Bomb b = bombs::Bomb::slot(i);
        if (!b.live() || !b.ticking() || b.cell() != r_->cell) continue;
        if (b.fuse() < kMinFuseToLift) return;
        b.clear_blast_map();
        if ((ptr() & 0x0F00) != uint16_t(b.owner() << 8)) return;
        r_->bomb = b.ptr();
        r_->bomb_kind = uint8_t(b.state() & bombs::state::AnimSet);
        r_->status = r_->status | status::Stunned | status::CarriesBomb;
        r_->animation_set = rom::lift_pose(r_->facing);
        r_->animation = r_->animation + 1;
        r_->animation_frame = r_->animation;
        r_->control = (r_->control | ctrl::NewAnimation) & ctrl::Mask;
        r_->timer = 0;
        b.state() = b.state() | bombs::state::Frozen;
        stage::Map::restore(b.cell(), b.gfx());
        sound::play(sound::Effect::BombLifted);
        return;
    }
}

void Player::bomb_button() const {
    const Bomber self(*this);
    bool force = false;
    if (!(r_->pad & pad::BombButton)) {
        if (r_->status & status::SpecialMove) { special_move(); return; }
        if (r_->kit.disease == kind::Thrower) {
            if (!thrower_places()) return;
            force = true;
        } else {
            r_->control = r_->control & ~ctrl::BombHeld;   // released: the next press counts again
            return;
        }
    }
    if (!force) {
        uint16_t c = r_->control;
        if (c & ctrl::BombHeld) return;                        // still the same press
        r_->control = c | ctrl::BombHeld;
        uint8_t t = r_->tile;
        if (t & tile::Occupied) {                               // a bomb here: maybe pick it up
            if (!r_->kit.gloves) return;
            if ((t & tile::TypeMask) != tile_type::Bomb) return;
            if (r_->animation == kAnimLifting) return;
            pick_up_bomb();
            return;
        }
    }
    if (self.bomb_in_the_way() || self.object_in_the_way()) return;
    if (!(g_state->mode.flags & game_mode::Battle) && bombs_out() >= kMaxBombsOutside) return;
    uint8_t left = r_->kit.bombs_left;
    if (!left) return;
    r_->kit.bombs_left = left - 1;
    auto b = self.place_bomb();
    if (!b) return;
    sound::play(sound::Effect::BombPlaced);
    ++r_->kit.placed;
    g_state->player.blast_on_special = 0;
    bombs::light_cell(*b);
    for (bombs::Side s : {bombs::Side::Up, bombs::Side::Down, bombs::Side::Left, bombs::Side::Right}) b->extend(s);
    bombs::light_special_cells();
}

// ---------------------------------------------------------------------------------------------
// Getting hurt

void Player::hit_check() const {
    if (r_->mode & mode::Absent) return;
    if (r_->state & state::Offstage) return;
    if (r_->mode & mode::Untouchable) return;
    Object(ptr()).update_tile();
    if (r_->flags & flag::Flashing) return;
    g_state->player.hazard = 0;
    if ((r_->tile & tile::TypeMask) != tile::Flame) {
        // not a flame: the two stage-specific hazards
        uint16_t gm = g_state->mode.flags;
        if (gm & game_mode::Battle) return;
        if (gm == kModeHazard1) g_state->player.hazard = 1;
        else if (gm == kModeHazard2) g_state->player.hazard = 2;
        else return;
        stop_in_cell();                                         // (it hurts itself there)
    } else {
        if (!(g_state->mode.flags & game_mode::Battle) && (r_->mount & 0x8000)) {
            lose_mount();                                       // the Louie takes the hit
            return;
        }
        uint8_t hearts = r_->kit.hearts;
        if (hearts) {
            if (hearts < 0x80) r_->kit.hearts = hearts - 1;
            r_->flags = r_->flags | flag::Flashing;
            r_->flash_time = uint8_t(kFlashFrames);
            return;
        }
    }
    die();
}

void Player::stop_in_cell() const {
    uint16_t cell = r_->cell;
    g_state->player.hazard_cell = cell;
    stage::CellCentre at = stage::Map::centre(cell);
    r_->x = at.x;
    r_->y = at.y & g_state->stage.y_mask;
    Object o(ptr());
    o.stop_x();
    o.stop_y();
    o.update_tile();
}

// C1:29E0, C1:2A3F  The Louie takes the hit for its rider: the player is flashing and standing
// free, the Louie runs off.
void Player::lose_mount() const {
    r_->flags = r_->flags | flag::Flashing;
    r_->flash_time = uint8_t(kFlashFrames);
    r_->status = 1;
    r_->animation_set = kSpriteHurt;
    r_->animation = kHurtFrames;
    r_->animation_frame = 0;
    r_->control = (r_->control | ctrl::NewAnimation) & ctrl::Mask;
    r_->timer = 0;
    r_->pad = 0;
    r_->mount = r_->mount & 0x7FFF;
    Object louie(r_->louie);
    louie->animation = 0;
    louie->animation_set = kSpriteHurt;
    louie->timer = kLouieFreed;
    louie->animation_flags = (louie->animation_flags & 0x7FFF) | 3;
    louie->x_speed = louie->x_speed_fraction = 0;
    louie->y_speed = louie->y_speed_fraction = 0;
    louie->plan = kLouieRunsAway;
}

void Player::die() const {
    if (r_->status & status::CarriesBomb) thrown::Thrown::scatter_from(Object(ptr()));
    r_->kit.disease = 0;
    r_->flags = r_->flags & ~flag::Armed;
    r_->state = r_->state | state::Dying;
    r_->status = status::OutOfReach | status::Stunned;
    uint16_t hazard = g_state->player.hazard;
    uint16_t anim = hazard ? kAnimHazard : 0;
    r_->animation = anim;
    r_->animation_frame = anim;
    r_->animation_set = hazard == 1 ? kHurtRange : kDeadRange;
    r_->control = (r_->control | ctrl::NewAnimation) & ctrl::Mask;
}

}  // namespace player
