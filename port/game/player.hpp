// The player (docs/restructure-plan.md): the bomb button, the hit check, dying.
//
// A player is a 256-byte object in WRAM ($7E8000 + $100 * n). Replaces the asm routines
// C0:2945-2B9D (the buttons for bombs), 3082 (bomb button), 3163 (too many bombs), 319A (object on the player's cell), 31EB (bomb
// at the player), 34C0 (place a bomb), 3583 (the bomb's range), E46C (a bomb went off),
// A5C9 (hit check) and A675 (death).
#pragma once
#include <cstdint>
#include <optional>

#include "wram.hpp"

namespace bombs { class Bomb; }

class Object;
namespace battle_arena { enum class Door; }

namespace player {

namespace state { constexpr uint16_t Live = 0x8000, Offstage = 0x0400, Dying = 0x0800; }
namespace mode {
constexpr uint16_t Absent = 0x8000, Untouchable = 0x0200;
// where it is in what an arena does to it
constexpr uint16_t Jumps = 0x0001, JumpFalls = 0x0002, JumpSteered = 0x0004;
constexpr uint16_t HitBySpikes = 0x0008, OutOfHole = 0x0010, InHole = 0x0020;
constexpr uint16_t InDoor = 0x0040, FlungOut = 0x0080, OnLever = 0x0100;
constexpr uint16_t RidesBelt = 0x0200;            // (a bomb)
constexpr uint16_t InTunnel = 0x0400, InPipe = 0x0800;
}  // namespace mode
namespace flag { constexpr uint16_t Computer = 0x0001, Teleported = 0x0010, Flashing = 0x0020, Armed = 0x0040; }
namespace status {
constexpr uint16_t Stunned = 0x0001, CarriesBomb = 0x0002, SpecialMove = 0x0004, Waits = 0x0080, OutOfReach = 0x0800;
constexpr uint16_t BeingThrown = 0x0020;          // (a bomb or an item)
constexpr uint16_t AtJunction = 0x0040, RunsInPipe = 0x0100, Hidden = 0x0200, ClimbedIn = 0x0400;   // in a pipe
constexpr uint16_t ThrownUp = 0x1000, ComesDown = 0x2000;
constexpr uint16_t Kept = 0xC000;                 // what is left when it is back on its feet
}  // namespace status
namespace ctrl {
constexpr uint16_t Alternate = 0x0002, OnSpeedFloor = 0x0004, HeldByFloor = 0x0008;
constexpr uint16_t JumpHeld = 0x0100, StopHeld = 0x0200, BombHeld = 0x0400, DetonateHeld = 0x0800;   // buttons
constexpr uint16_t NewAnimation = 0x3000, Mask = 0x3FFF;   // the animation starts anew
}  // namespace ctrl

enum class Arena { Battle, Stage };

// A player slot: a view over WRAM (the player's 16-bit address in bank $7E).
class Player {
public:
    explicit Player(uint16_t id) : r_(&g_state->objects.record(id)), id_(id) {}
    uint16_t ptr() const { return id_; }
    ObjectRecord *operator->() const { return r_; }
    ObjectRecord &operator*() const { return *r_; }
    uint16_t &operator->*(ObjectRecord::Word field) const { return r_->*field; }
    uint8_t &operator->*(ObjectRecord::Byte field) const { return r_->*field; }
    int number() const { return (id_ >> 8) & 0x7F; }

    // The player a bomb belongs to (bombs of the special thrower belong to its object).
    static Player owner_of(bombs::Bomb b);
    // Player `n`, 0 on.
    static Player numbered(uint8_t n) { return Player(uint16_t((n | 0x80) << 8)); }
    // C0:E46C  One of this player's bombs has gone off: it has one less out and may place more.
    void bomb_went_off() const;

    // C0:A474, C1:5489  Its frame: hits, motion, the walls, the items it walks over (player_update.cpp). A
    // battle hands it every live object, not just the players.
    void update(Arena arena) const;
    // C0:A98E  It stops at walls, slips round corners, kicks bombs, pushes blocks (player_walls.cpp).
    void mind_the_walls() const;
    // C0:8282, C1:3D8D  On a cell that has turned solid it is thrown off, and flies on until there is room
    // for it (player_pushed_off.cpp).
    void leave_solid_cell(Arena arena) const;
    // C1:4031  In a stage: what the cell under it does to it - floor that crumbles, traps, belts, springs, the
    // exit (player_floor.cpp).
    void feel_floor() const;
    // C0:6376  World 3: off the belt nothing pulls it, and it kicks the bombs that ride by.
    void mind_the_belts() const;
    // C0:46E3, C0:5A73  On a spring, and in the air after it (player_spring.cpp).
    void stand_on_spring() const;
    void fly_off_spring() const;
    // C0:4337  In a battle: what the cell under it does to it (player_arena.cpp).
    void feel_arena_floor() const;
    // C0:5741  In a battle: what it is in the middle of - a pipe, a door, a jump off a spring.
    void go_on_in_arena() const;
    // C0:65F1  Where everybody can jump, the jump button.
    void jump() const;
    // C0:838C  Thrown off the cell it stands on, the way it faces.
    void push_off() const;
    // C0:456D  It stops in the middle of its cell.
    void stop_in_cell() const;
    // C0:AFAF  It stops at a bomb and kicks it, if it can; whether the bomb rolls off.
    bool kick() const;
    // C0:2945  This frame's buttons for bombs: the bomb button, detonating and stopping. (The update loops
    // hand it every live object, not just players.)
    void bomb_buttons() const;
    // C0:2A7A  The detonate button sets off this player's oldest remote bomb.
    void detonate_button() const;
    // C0:29FD  The stop button: the bombs it kicked that still slide stop where they are.
    void stop_button() const;
    // C0:3082  The bomb button: places a bomb if allowed and works out its blast.
    void bomb_button() const;
    // C0:A5C9  A flame (or one of the stage hazards) on the player's tile: a heart is lost and the
    // player flashes, or it dies.
    void hit_check() const;
    // C0:C01C  What the pad and the floor do to the speed this frame.
    void update_motion() const;
    // C0:C055  Remember the position and speed (the hit check and the move read them back).
    void save_motion() const;
    // C0:C2CE  The pad sets the speed along each axis (also for the objects that borrow it):
    // pick_speed(), steer(), slide().
    void apply_input() const;
    // C0:C290  The speeds the player can move at (by its level; a rider moves at level 1).
    void pick_speed() const;
    // The level pick_speed() looks the speeds up by, and whether it is the rider's fixed one.
    uint16_t speed_level() const;
    bool rides() const;
    // The pad sets (or stops) the speed along each axis: the part of C0:C2CE between the two.
    void steer() const;
    // C0:C34D  The slide works on the speeds the pad asked for.
    void slide() const;
    // C0:2CAF  The bomb button of a player in a special move: the player throws its bomb.
    void special_move() const;
    // C0:3055  A thrower places a bomb on every second press; whether this press does.
    bool thrower_places() const;
    // C0:2F6E  The player picks up the bomb it stands on (its own, when the fuse still has time).
    void pick_up_bomb() const;
    // C0:A675  The player dies (or is hurt, for the hazard kinds).
    void die() const;
    // C0:84BB, 8E8D  A bomb hits it: it sits down stunned and loses some of what it has collected
    // (player_items.cpp). Not while it is still shielded from the last time.
    void knock_down() const;
    bool shielded() const;
    // C0:5F45  The direction (heading::) the pad asks for, or a computer player has in mind.
    uint16_t wanted_direction() const;
    // It holds a bomb up.
    bool lifts_bomb() const;
    // C0:914A  Some of its things fly off: all its skulls, then others.
    void scatter_things() const;
    // C0:986A  It picks up the item on its cell. Whatever it is, a disease is over.
    void pick_up_item() const;
    // C0:01EE  Its powers follow from what it has collected and its disease.
    void apply_disease() const;
    // C0:3686  What its disease does in a frame, and that it is over.
    void suffer() const;
    // C0:9787  While it has full flames the flames it collected are kept apart; they count again.
    void uncover_flames() const;
    // C0:980D  It has caught something new: the disease is over, and its skull flies off.
    void throw_off_disease() const;
    // C1:29E0 + 2A3F  The mount takes the hit: the player flashes and stands free, the mount runs off.
    void lose_mount() const;

protected:
    ObjectRecord *r_;

    // Used by more than one of the files that make up the player.
    void eased_motion() const;
    uint16_t direction_in_mind() const;
    void restart_animation() const;
    void pose(uint16_t status, uint16_t anim) const;
    Object cast_shadow() const;
    void stand_up() const;
    void be_pulled(uint16_t to) const;

private:
    uint16_t id_;
};

}  // namespace player

// Hook-table adapters (game.c); the player is in [$6A].
// C0:E432 with the player in [$70]: one of its bombs is gone.
// C0:84BB with the player in [$82], C0:980D with it in [$6A].
// C0:A474, C1:5489 with it in [$6A].
// C0:456D, C0:838C, C1:3D83, C0:3686 with it in [$6A].
// C0:46E3, C0:5A73, C0:6376 with it in [$6A].
// C0:4337, C0:5741, C0:65F1 with it in [$6A].
