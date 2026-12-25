// The jump pads $A0 / $E0.
#include "enemy_jump_pad.hpp"
#include "enemy_fields.hpp"
#include "sound.hpp"
#include "stage.hpp"

namespace enemy {
namespace {

// The state bits (+$00 low byte) of a player a jump pad throws: [0] a right pad, [1] a left one
// (C5:D8D4), and its motion words (C5:D8D8 along y, C5:D8E0 along x): [0] the speed, [1] its
// fraction, [2] / [3] what changes them each frame.
uint16_t throw_state(uint16_t i) { return wram::rom16(0xC5D8D4u + i * 2u); }
uint16_t throw_y(uint16_t i) { return wram::rom16(0xC5D8D8u + i * 2u); }
uint16_t throw_x(uint16_t i) { return wram::rom16(0xC5D8E0u + i * 2u); }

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
constexpr uint16_t kThrowCells = 0x10, kThrowCellsLeft = 0xFFF0;   // 8 cells right / left
constexpr uint16_t kFacingRight = 2, kFacingLeft = 4;
constexpr uint16_t kStateLowByte = 0x00FF;
// The player's fields (beyond player::off): the motion words of each axis.
constexpr uint16_t kPXFrac = 0x12, kPXSpeed = 0x14, kPXSpeedFrac = 0x16, kPXAccel = 0x24, kPXAccelFrac = 0x26;
constexpr uint16_t kPYFrac = 0x1A, kPYSpeed = 0x1C, kPYSpeedFrac = 0x1E, kPYAccel = 0x2C, kPYAccelFrac = 0x2E;
constexpr uint16_t kPMountedOn = 0xC2;            // the player's side word after a landing

// |a - b| (the sign of the 16-bit difference dropped).
uint16_t distance(uint16_t a, uint16_t b) {
    uint16_t d = uint16_t(a - b);
    return d & 0x8000 ? uint16_t(-d) : d;
}
// A right pad: the whole Kind word is $E0 (the original compares the word).
bool throws_right(const Enemy &e) { return e.u16(Object::Kind) == uint16_t(EnemyType::JumpPadRight); }
// The player stops: its control word frozen, its animation over.
void freeze_player(Object &p) {
    p.u16(player::off::Ctrl) = uint16_t((p.u16(player::off::Ctrl) | kFrozenCtrl) & kCtrlKeep);
    p.u16(Object::Timer) = kAnimationOver;
}

}  // namespace

bool Enemy::catch_player() const {
    Object p = first_player();
    if (u16(Cell) != p.u16(Cell)) return false;
    if (distance(u16(X), p.u16(X)) >= kCatchReach) return false;
    if (distance(u16(Y), p.u16(Y)) >= kCatchReach) return false;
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
    return true;
}

bool JumpPad::land_player() const {
    Object p = first_player();
    uint16_t cell = u16(kPadLanding);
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

void JumpPad::throw_player() const {
    Object p = first_player();
    u16(off_move) = uint16_t(u16(off_move) | kPadFlying);
    p.u16(kPYSpeed) = throw_y(0);
    p.u16(kPXSpeed) = throw_x(0);
    p.u16(kPYSpeedFrac) = throw_y(1);
    p.u16(kPXSpeedFrac) = throw_x(1);
    p.u16(kPYAccel) = throw_y(2);
    p.u16(kPXAccel) = throw_x(2);
    p.u16(kPYAccelFrac) = throw_y(3);
    p.u16(kPXAccelFrac) = throw_x(3);
    p.u16(X) = u16(X);
    p.u16(Y) = u16(Y);
    p.u16(kPXFrac) = 0;
    p.u16(kPYFrac) = 0;
    bool right = throws_right(*this);
    p.u16(State) = uint16_t((p.u16(State) & ~kStateLowByte) | throw_state(right ? 0 : 1));
    u16(kPadLanding) = uint16_t(u16(Cell) + (right ? kThrowCells : kThrowCellsLeft));
    p.u16(player::off::Mode) = uint16_t(p.u16(player::off::Mode) & ~player::mode::Absent);
    p.u16(player::off::Facing) = right ? kFacingRight : kFacingLeft;
    p.u16(player::off::Anim) = kThrownAnim;
    p.u16(player::off::Sprite) = kThrownSprite;
    freeze_player(p);
    sound::Command launch = sound::Command::effect(sound::Effect::JumpPadLaunch);
    sound::Queue::push(launch);
}

void JumpPad::update() const {
    move();
    drift();
    update_tile();
    uint16_t moves = u16(off_move);
    if (moves & kPadFlying) {                               // it has thrown the player: it waits for it to land
        land_player();
        return;
    }
    if (moves & kPadHolding) {                              // it holds the player while its count runs
        uint16_t count = u16(kPadLanding);
        if (count && --count) u16(kPadLanding) = count;
        else throw_player();
        return;
    }
    Object p = first_player();
    if (p.u16(player::off::Status) & kPlayerBusy) return;
    if (!catch_player()) return;
    p.u16(Y) = uint16_t(p.u16(Y) - 1);
    u16(off_move) = uint16_t(u16(off_move) | kPadHolding);
    p.u16(player::off::Mode) = uint16_t(p.u16(player::off::Mode) | player::mode::Absent);
    p.u16(player::off::Status) = uint16_t(p.u16(player::off::Status) | kPlayerThrown);
    p.u16(player::off::Mount) = uint16_t(p.u16(player::off::Mount) & ~kRidingFlag);
    u16(kPadLanding) = kPadHold;
    u16(AnimNumber) = kPadSpringAnim;
    u16(Timer) = 0;
    u16(AnimFlags) &= uint16_t(~kRestartAnim);
}

}  // namespace enemy
