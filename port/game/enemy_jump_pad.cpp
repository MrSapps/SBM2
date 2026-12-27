// The jump pads $A0 / $E0.
#include "enemy_jump_pad.hpp"
#include "enemy_fields.hpp"
#include "sound.hpp"
#include "stage.hpp"
#include "wram.hpp"
#include "data.hpp"

namespace enemy {
namespace {

// The state bits (+$00 low byte) of a player a jump pad throws: [0] a right pad, [1] a left one
// (C5:D8D4), and its motion words (C5:D8D8 along y, C5:D8E0 along x): [0] the speed, [1] its
// fraction, [2] / [3] what changes them each frame.
uint16_t throw_state(uint16_t i) { return wram::rom16(data::at(data::Name::EnemyJumpPadThrowState) + i * 2u); }
uint16_t throw_y(uint16_t i) { return wram::rom16(data::at(data::Name::EnemyJumpPadThrowY) + i * 2u); }
uint16_t throw_x(uint16_t i) { return wram::rom16(data::at(data::Name::EnemyJumpPadThrowX) + i * 2u); }

constexpr uint16_t kPadFlying = 0x8000;           // +$C0: it threw the player
constexpr uint16_t kPadHolding = 0x0001;          // +$C0: it holds the player
constexpr uint16_t kRiding = 0x4000;              // +$C0 of what caught the player
constexpr uint16_t kPadHold = 0x24;               // frames it holds the player
constexpr uint16_t kPadSpringAnim = 2;
constexpr uint16_t kCatchReach = 8;               // pixels each way
constexpr uint16_t kPlayerBusy = 0x0803;          // the player's status: what stops a catch
constexpr uint16_t kPlayerThrown = 0x0801;        // ... set while it is held and thrown
constexpr uint16_t kRidingFlag = 0x8000;          // the player's mount word: it rides an object
constexpr uint16_t kCaughtAnim = 8, kThrownAnim = 4;
constexpr uint16_t kThrownSprite = 2;
constexpr uint16_t kFrozenCtrl = 0x3000, kCtrlKeep = 0x3FFF;   // the player's control word
constexpr uint16_t kThrowCells = 0x10, kThrowCellsLeft = 0xFFF0;   // 8 cells right / left
constexpr uint16_t kFacingRight = 2, kFacingLeft = 4;
constexpr uint16_t kStateLowByte = 0x00FF;
// The player's fields (beyond player::off): the motion words of each axis.

// |a - b| (the sign of the 16-bit difference dropped).
uint16_t distance(uint16_t a, uint16_t b) {
    uint16_t d = uint16_t(a - b);
    return d & 0x8000 ? uint16_t(-d) : d;
}
// A right pad: the whole Kind word is $E0 (the original compares the word).
bool throws_right(const Enemy &e) { return e->kind == uint16_t(EnemyType::JumpPadRight); }
// The player stops: its control word frozen, its animation over.
void freeze_player(Object &p) {
    p->control = uint16_t((p->control | kFrozenCtrl) & kCtrlKeep);
    p->timer = kAnimationOver;
}

}  // namespace

bool Enemy::catch_player() const {
    Object p = first_player();
    if (r_->cell != p->cell) return false;
    if (distance(r_->x, p->x) >= kCatchReach) return false;
    if (distance(r_->y, p->y) >= kCatchReach) return false;
    r_->move = uint16_t(r_->move | kRiding);
    p->mount = uint16_t(p->mount | kRidingFlag);
    p->louie = ptr();
    p->x = r_->x;
    p->y = r_->y;
    p->animation = kCaughtAnim;
    freeze_player(p);
    p->pad = 0;
    p->x_speed = 0;
    p->x_speed_fraction = 0;
    p->y_speed = 0;
    p->y_speed_fraction = 0;
    return true;
}

bool JumpPad::land_player() const {
    Object p = first_player();
    uint16_t cell = r_->pad_landing;
    if (cell != p->cell) return false;
    stage::CellCentre at = stage::Map::centre(cell);
    p->x = at.x;
    p->y = at.y;
    r_->move = 0;
    p.stop_x();
    p.stop_y();
    p->status = 0;
    p->animation = 0;
    uint16_t facing = throws_right(*this) ? kFacingRight : kFacingLeft;
    p->animation_set = facing;
    p->mounted_on = facing;
    freeze_player(p);
    return true;
}

void JumpPad::throw_player() const {
    Object p = first_player();
    r_->move = uint16_t(r_->move | kPadFlying);
    p->y_speed = throw_y(0);
    p->x_speed = throw_x(0);
    p->y_speed_fraction = throw_y(1);
    p->x_speed_fraction = throw_x(1);
    p->y_acceleration = throw_y(2);
    p->x_acceleration = throw_x(2);
    p->y_acceleration_fraction = throw_y(3);
    p->x_acceleration_fraction = throw_x(3);
    p->x = r_->x;
    p->y = r_->y;
    p->x_fraction = 0;
    p->y_fraction = 0;
    bool right = throws_right(*this);
    p->state = uint16_t((p->state & ~kStateLowByte) | throw_state(right ? 0 : 1));
    r_->pad_landing = uint16_t(r_->cell + (right ? kThrowCells : kThrowCellsLeft));
    p->mode = uint16_t(p->mode & ~player::mode::Absent);
    p->facing = right ? kFacingRight : kFacingLeft;
    p->animation = kThrownAnim;
    p->animation_set = kThrownSprite;
    freeze_player(p);
    sound::play(sound::Effect::JumpPadLaunch);
}

void JumpPad::update() const {
    move();
    drift();
    update_tile();
    uint16_t moves = r_->move;
    if (moves & kPadFlying) {                               // it has thrown the player: it waits for it to land
        land_player();
        return;
    }
    if (moves & kPadHolding) {                              // it holds the player while its count runs
        uint16_t count = r_->pad_landing;
        if (count && --count) r_->pad_landing = count;
        else throw_player();
        return;
    }
    Object p = first_player();
    if (p->status & kPlayerBusy) return;
    if (!catch_player()) return;
    p->y = uint16_t(p->y - 1);
    r_->move = uint16_t(r_->move | kPadHolding);
    p->mode = uint16_t(p->mode | player::mode::Absent);
    p->status = uint16_t(p->status | kPlayerThrown);
    p->mount = uint16_t(p->mount & ~kRidingFlag);
    r_->pad_landing = kPadHold;
    r_->animation_number = kPadSpringAnim;
    r_->timer = 0;
    r_->animation_flags &= uint16_t(~kRestartAnim);
}

}  // namespace enemy
