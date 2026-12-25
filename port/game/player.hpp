// The player (docs/restructure-plan.md): the bomb button, the hit check, dying.
//
// A player is a 256-byte object in WRAM ($7E8000 + $100 * n). Replaces the asm routines
// C0:2945-2B9D (the buttons for bombs), 3082 (bomb button), 3163 (too many bombs), 319A (object on the player's cell), 31EB (bomb
// at the player), 34C0 (place a bomb), 3583 (the bomb's range), E46C (a bomb went off),
// A5C9 (hit check) and A675 (death).
#pragma once
#include <cstdint>
#include <optional>

#include "bombs.hpp"
#include "wram.hpp"

class Object;
namespace battle_arena { enum class Door; }

namespace player {

namespace off {
constexpr uint16_t State = 0x00;      // see state::
constexpr uint16_t Mode = 0x02;       // see mode::
constexpr uint16_t Flags = 0x04;      // see flag::
constexpr uint16_t Anim = 0x50;       // animation number
constexpr uint16_t Status = 0x52;     // bit 2: ..., bit 0: ...
constexpr uint16_t AnimFrame = 0x56;
constexpr uint16_t Mount = 0x60;      // bit 15: riding a Louie
constexpr uint16_t Louie = 0x62;      // the Louie it rides (its object's address in bank $7E)
constexpr uint16_t Sprite = 0x6A;     // sprite / animation set
constexpr uint16_t Pad = 0x6E;        // pad bits, bit 7 = bomb button
constexpr uint16_t Cell = 0xA8;       // TileMap cell offset
constexpr uint16_t Pos = 0xAA;        // position index (the bomb's graphics index)
constexpr uint16_t Tile = 0xB4;       // tile under the player (& $3F = type)
constexpr uint16_t FlashTimer = 0xB9;
constexpr uint16_t Ctrl = 0x0E;       // bit 10: bomb button was held (edge detection)
constexpr uint16_t MaxBombs = 0xE1;   // how many it may have out
constexpr uint16_t Hearts = 0xEF;     // $80 and up: endless
constexpr uint16_t BombsLeft = 0xF1;
constexpr uint16_t Range = 0xF2;
constexpr uint16_t BombKind = 0xF3;   // bit 1: only one bomb at a time
constexpr uint16_t Kind = 0xF5;       // 2 = ..., 3 and 6: special bomb counting
constexpr uint16_t Serial = 0xF6;
constexpr uint16_t Placed = 0xF8;     // bombs out
constexpr uint16_t LastBombKind = 0x42;
constexpr uint16_t Carried = 0x40;    // the bomb it lifts
constexpr uint16_t Facing = 0x5E;     // the direction it faces (2 right, 4 left, 8 down, $10 up)
// motion (player_motion.cpp)
constexpr uint16_t Wanted = 0x28;     // directions the slide pushes towards (pad bits)
constexpr uint16_t EaseStep = 0x3A;
constexpr uint16_t SlideStep = 0x32;
constexpr uint16_t Engaged = 0x52;    // bit 15 / 14: a horizontal / vertical push began
constexpr uint16_t DriveY = 0x58, DriveX = 0x5A;
constexpr uint16_t FastY = 0xA0, FastYFrac = 0xA2, FastX = 0xA4, FastXFrac = 0xA6;   // pad speeds
constexpr uint16_t Level = 0xF0;      // byte: index into the speed tables
constexpr uint16_t OwnLevel = 0xE0;   // byte: the level it has without a disease
// in the arenas (player_arena.cpp) and in the air
constexpr uint16_t LastTurns = 0x9A;  // the pad as it was; the directions a computer player had in mind
constexpr uint16_t Plan = 0xBE;       // (of a computer player)
constexpr uint16_t JumpsFrom = 0xC0;  // the height it comes down to
constexpr uint16_t SentTo = 0xC2;     // the direction it is sent to
constexpr uint16_t Pushes = 0xC4;     // byte: frames it has pushed against a door
constexpr uint16_t Shadow = 0xC8;     // its shadow's object, while it is in the air
constexpr uint16_t LandingCell = 0xCC;
constexpr uint16_t HeldFrames = 0xCE; // how long the speed floor still holds it
}  // namespace off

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
namespace flag { constexpr uint16_t Teleported = 0x0010, Flashing = 0x0020, Armed = 0x0040; }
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
    explicit Player(uint16_t p) : p_(p) {}
    uint16_t ptr() const { return p_; }
    uint32_t base() const { return 0x7E0000u | p_; }
    wram::Ref<uint8_t> u8(uint16_t o) const { return wram::u8(base() + o); }
    wram::Ref<uint16_t> u16(uint16_t o) const { return wram::u16(base() + o); }
    int number() const { return (p_ >> 8) & 0x7F; }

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

private:
    void park() const;
    void get_up() const;
    void check_time() const;
    bool moved() const;
    void steer_shuttle() const;
    void turn() const;
    void collect(uint16_t picture) const;
    void catch_disease() const;
    uint16_t scatter_skulls() const;
    std::optional<uint16_t> lose_one(uint16_t sort) const;
    std::optional<uint16_t> lose_something(uint16_t &turn) const;
    bool new_press(uint16_t button, uint16_t held) const;
    bool rides_a_shuttle() const;
    void eased_motion() const;
    uint16_t way_off(Arena arena) const;
    void face(uint16_t direction) const;
    void fly_off(uint16_t direction) const;       // C0:83C2
    void burn_in_flight() const;
    void turn_in_flight() const;
    void fly_into_hazard() const;
    void come_down() const;
    void press_by_itself() const;
    uint16_t direction_in_mind() const;
    void restart_animation() const;
    void pose(uint16_t status, uint16_t anim) const;
    void sink_into_spring() const;
    void leave_spring() const;
    Object cast_shadow() const;
    void remove_shadow() const;
    void stand_up() const;
    void drop_carried_bomb() const;
    bool lies_about() const;
    bool acts_on_cell() const;
    void use_pipe_mouth() const;
    void climb_into_pipe() const;
    void start_in_pipe() const;
    void run_in_pipe(uint16_t way) const;
    void follow_pipe() const;
    void turn_at_junction() const;
    void leave_pipe() const;
    void travel_pipe() const;
    void enter_tunnel() const;
    void turn_back(bool down) const;
    void use_doors() const;
    void push_door(bool at_wall, uint16_t sprite, battle_arena::Door door) const;
    void go_through_door() const;
    void fling_out() const;
    void use_teleport() const;
    void arrive_at(uint16_t cell) const;
    bool a_bomb_jumps_onto(uint16_t cell) const;
    void step_on_speed_floor() const;
    void leave_speed_floor() const;
    void pull_lever(void (*pull)()) const;
    void fall_into_hole() const;
    void come_out_of_hole() const;
    void step_on_spikes() const;
    void spring_arena_trap() const;
    void ride_belt(uint16_t to) const;
    void ride_belt_corner(uint16_t corner) const;
    void start_jump() const;
    void fly_and_land() const;
    void steer_jump() const;
    void steer_in_air() const;
    bool has_landed() const;
    void be_pulled(uint16_t to) const;
    void stand_still_on_belt() const;
    void spring_trap() const;
    bool survives_trap() const;
    void enter_exit() const;
    void kick_belt_riders() const;
    bool bomb_in_the_way() const;
    bool object_in_the_way() const;
    std::optional<bombs::Bomb> place_bomb() const;
    uint8_t blast_range() const;

    uint16_t p_;
};

// C0:C2CE as the asm callers see it: the same work, and the registers the original leaves.
// `v_before` is the overflow flag it was called with.
void apply_input_for_asm(const Player &p, bool v_before);
// The registers C0:A675 leaves for its asm callers (also entered by a jump): A = the control word,
// X = $1C / $1E by the hazard kind, Y = its offset, carry = a hazard.
void die_registers(const Player &p);

}  // namespace player

// Hook-table adapters (game.c); the player is in [$6A].
extern "C" void Player_BombButtons(void);
// C0:E432 with the player in [$70]: one of its bombs is gone.
extern "C" void Player_BombReturned(void);
// C0:84BB with the player in [$82], C0:980D with it in [$6A].
extern "C" void Player_KnockDown(void);
extern "C" void Player_ThrowOffDisease(void);
// C0:A474, C1:5489 with it in [$6A].
extern "C" void Player_UpdateInBattle(void);
extern "C" void Player_UpdateInStage(void);
// C0:456D, C0:838C, C1:3D83, C0:3686 with it in [$6A].
extern "C" void Player_StopInCell(void);
extern "C" void Player_PushOff(void);
extern "C" void Player_LeaveSolidCell(void);
extern "C" void Player_Suffer(void);
// C0:46E3, C0:5A73, C0:6376 with it in [$6A].
extern "C" void Player_StandOnSpring(void);
extern "C" void Player_FlyOffSpring(void);
extern "C" void Player_MindTheBelts(void);
// C0:4337, C0:5741, C0:65F1 with it in [$6A].
extern "C" void Player_FeelArenaFloor(void);
extern "C" void Player_GoOnInArena(void);
extern "C" void Player_Jump(void);
extern "C" void Player_HitCheck(void);
extern "C" void Player_Die(void);
extern "C" void Player_MotionUpdate(void);
extern "C" void Player_SaveMotion(void);
extern "C" void Player_ApplyInput(void);
