// Enemies (docs/restructure-plan.md, docs/enemies.md): the walkers of worlds 1-5. An enemy is an
// Object (a 256-byte record in WRAM) with a type, a cell it stands in (Cell), a cell it heads for
// (target_cell) and a heading; the per-type AI moves it from cell centre to cell centre. Bosses
// are not here (the CC bank).
//
// Step 1 (this file): the walker core every type builds on - looking at the neighbour cells,
// choosing a direction, starting, continuing and ending a move, and the generic walker of the
// plain types. Replaces C1:6554 (cell taken), 6571 (neighbours), 6466 (random direction), 63BB
// (continue), 63F6 + 640A (start a move), 6366 + 6315 (move step), 77AD (stay in the lane), 8074
// (stop at the centre), 9BFB (near the centre, in objects.cpp) and 62D7 (generic walker).
#pragma once
#include <cstdint>
#include <optional>

#include "objects.hpp"
#include "player.hpp"
#include "sound.hpp"

namespace enemy {

// The type code in an enemy's Kind (docs/enemies.md section 5); only the plain walkers so far.
enum class EnemyType : uint8_t {
    PlainWalkerA = 0x83,    // the generic walker: straight on until blocked, wait, random direction
    PlainWalkerB = 0x84,
    World2Walker = 0x8D,
    World3Walker = 0x8F,    // immune to flames until the stage's panels are lit
    World1Walker = 0x94,
    Rider = 0x99,           // world 3: sits on a mount made of a shot-down Shooter; hurts only while armed
    Shooter = 0x90,         // world 3: a walker that shoots; hit by a blast it becomes a mount
    Teleporter = 0x98,      // world 3: a walker that vanishes and comes back
    Type96 = 0x96,          // dies as soon as its timer is out
    CarrierA = 0xA4,        // carry another object and let go of it when hurt
    CarrierB = 0xA6,
};

// The direction an enemy moves in (+$6C, bits): Left and Right are the horizontal ones.
enum class Heading : uint16_t { Right = 1, Left = 2, Down = 4, Up = 8 };

// The move flags (+$C0).
enum class Move : uint16_t {
    None = 0,
    Moving = 0x8000,        // on its way to the target cell
    Hurt = 0x1000,          // frozen by a hit, until the hurt animation is over
    Recovered = 0x0800,     // the hurt animation is over: start again
    Dropped = 0x0002,       // a carrier: what it carried has been let go
};
constexpr Move operator|(Move a, Move b) { return Move(uint16_t(a) | uint16_t(b)); }
constexpr Move operator&(Move a, Move b) { return Move(uint16_t(a) & uint16_t(b)); }
constexpr Move operator~(Move a) { return Move(~uint16_t(a)); }

// The animation flags (+$68).
enum class AnimFlag : uint16_t {
    None = 0,
    Hurt = 0x0001,          // frozen and immune while the hurt animation plays
    Dying = 0x0002,         // the last hit point is gone: flashing until the timer is out
    Bursting = 0x0004,      // the burst animation of a finished dying enemy
    Gone = 0x0008,          // the last animation: it disappears when the timer is out
    Restart = 0x8000,       // start the animation again
};
constexpr AnimFlag operator|(AnimFlag a, AnimFlag b) { return AnimFlag(uint16_t(a) | uint16_t(b)); }
constexpr AnimFlag operator&(AnimFlag a, AnimFlag b) { return AnimFlag(uint16_t(a) & uint16_t(b)); }
constexpr AnimFlag operator~(AnimFlag a) { return AnimFlag(~uint16_t(a)); }

// What a flame did to the enemy (C1:50A4).
enum class FlameResult {
    AlreadyHurt,            // it is in its hurt animation
    Flashing,               // it is flashing (just hurt): immune for now
    Immune,                 // its hit points are $7F: flames do nothing
    NoFlame,                // no flame on its cell
    Wounded,                // hurt, hit points left
    Dying,                  // hurt and out of hit points
};

// What the end of the animation timer did to the enemy (C1:4ED5).
enum class TimerResult {
    Running,                // the timer is not out
    Died,                   // it fell apart (die())
    DeathAnimation,         // it goes on to the last animation (start_death_animation())
    DyingOver,              // the flashing is over (end_dying())
    Recovered,              // the hurt animation is over (recover())
};

// How a step ended.
enum class StepResult { Walking, Stopped };

// Why a live object is not the harmful enemy standing on a cell (C1:558E): the first test it
// fails.
enum class Skip {
    Hidden,                 // hidden or flashing
    NeverHurts,             // its type is one of the harmless ones (C5:D850)
    NotArmed,               // a Rider that has not armed itself yet
    Turned,                 // a Shooter or Teleporter that has become a mount / hidden
    NotAnEnemy,             // not an enemy type, or a gadget ($C0 and up)
    Harmless,               // marked harmless in its record
    Sleeping,               // dormant (off screen)
    OtherCell,
    Dying,
};

// What a flame-free, touching enemy does to a player (C1:5518).
enum class Touch {
    Ignored,                // the player is absent, off stage, untouchable or flashing
    Clear,                  // no enemy on the player's cell
    Dismounted,             // the player rode something: the ride ends
    Killed,                 // the player had no heart left
    Hurt,                   // it lost a heart (endless hearts: none) and flashes
};

struct CellOccupant;

// Looking at the player along a row or a column of cells (C1:9325-942A, 8AF9).
enum class Axis { Row, Column };
// What a scan along a line ended on.
enum class LineEnd {
    Reached,                // the player's cell: it is in sight
    Wall,                   // a solid tile (bit 7) in the way
    Bomb,                   // a bomb ($43) in the way
    OutOfRange,
};
// What a scan notes when it sees the player.
enum class Note { Nothing, Heading, Target };
struct LineOfSight {
    LineEnd end;
    std::optional<Heading> heading;     // the way the player is (Note::Heading)
    uint16_t step;                      // the cell offset of one step towards the player
    uint16_t cell;                      // the last cell looked at
    uint16_t left;                      // steps of the range that were left
    uint16_t tile;                      // the tile that stopped it (Wall, Bomb)
    bool in_sight() const { return end == LineEnd::Reached; }
};
// What looking for the player at all did (C1:8AF9).
struct Sighting {
    bool aligned_row, aligned_column;   // the player is in the same 8-pixel row / column band
    uint16_t band;                      // the player's band value that was compared last
    uint16_t own_band;                  // ... and the enemy's
    LineOfSight line;                   // the scan, when it was aligned
    bool in_sight() const { return (aligned_row || aligned_column) && line.in_sight(); }
};

// How far a step towards the target cell has got (the head of C1:6315, 6366, 8BC1 and 8EA9).
enum class Reach {
    Blocked,                // the target cell holds a wall or a bomb
    NotThere,               // the enemy has not got to the target cell yet
    NotCentred,             // in the target cell, but not near its centre yet
    Centred,                // at the centre of the target cell: time to decide what next
};
// Why an enemy may not go on into the next cell (C1:63BB).
enum class Blocker { None, Wall, Bomb, Taken };
// Where the list scan of C1:6554 ended: `index` in the lists, `entry` what was read there.
struct CellScan { bool taken; uint16_t index; uint16_t entry; };
// An enemy tries to go on into the cell after its target cell (C1:63BB). `cell` is that cell and
// `tile` what it holds; `index` is where the list scan ended (when it got that far).
struct Continuation {
    Blocker blocked;
    uint16_t cell, tile, index;
    explicit operator bool() const { return blocked == Blocker::None; }
};

// A chaser that cannot go on straight turns aside (C1:8BC1 and the routines under it).
struct DetourTurn {
    bool blocked;           // both sides are blocked
    bool turned;            // it changed its heading (otherwise it was going that way already)
    uint16_t probe;         // the side cell it looked at last
};
struct DetourStep {
    Reach reach;
    std::optional<DetourTurn> turn;     // at the centre of a cell: the turn
    bool out_of_legs;                   // the leg counter ran out
    std::optional<Continuation> cont;   // it tried to go on
    bool over;                          // the detour is over: it stopped
};
// C1:8EA9: one step of a chase leg.
struct ChaseLeg {
    Reach reach;
    std::optional<Continuation> cont;
    bool aim_changed;                   // the player moved to another side: the leg is over
    bool stopped;
};
// C1:8843: what a chaser does each frame.
struct ChaseTick {
    enum class Last { Velocity, Detour, Leg } last;
    Reach finished;                     // how the finishing of the last step went (Velocity)
    DetourStep detour;
    ChaseLeg leg;
};

class Enemy : public Object {
public:
    explicit Enemy(uint16_t p) : Object(p) {}

    EnemyType type() const { return EnemyType(uint8_t(u8(Kind))); }
    uint16_t target_cell() const { return u16(off_target); }
    Heading heading() const { return Heading(uint16_t(u16(off_heading))); }
    // (The heading is a set of bits: a record that never got one (0) counts as horizontal.)
    bool moves_horizontally() const { return uint16_t(heading()) < uint16_t(Heading::Down); }
    bool heads(Heading h) const { return uint16_t(u16(off_heading)) & uint16_t(h); }
    bool has(Move flag) const { return (move_flags() & flag) != Move::None; }
    bool moving() const { return has(Move::Moving); }

    // C1:6554  Another enemy stands in `cell` or heads for it (the lists ObjectCells and
    // ObjectTargetCells, from the first enemy on).
    static bool cell_taken(uint16_t cell);
    static CellScan scan_cells(uint16_t cell);

    // C1:62D7  The generic walker: the flame check and the tick, then it goes on with a move or
    // waits and picks a new direction.
    void update_generic() const;

    // C1:6571  Remember the four neighbour cells and their tiles (nothing at the top edge).
    void read_neighbours() const;
    // C1:6466  Wait out the pause, then try a random direction. True: it picked a free one and set
    // the target, heading and step; start_move() sets it off.
    bool try_pick_direction() const;
    // C1:63F6  Start the move: the speed in the direction of the heading.
    void start_move() const;
    // C1:640A  Set the speed along the heading, from Speed and SpeedFrac (the move flags stay).
    void set_velocity() const;
    // C1:63BB  Aim at the next cell on, if it is free (the result is true then): that cell is the
    // new target.
    Continuation try_continue() const;
    // C1:6366  One step of a move: stays in its lane and stops (waiting $20 frames) in front of a
    // wall or bomb, or at the centre of a cell whose next cell is blocked.
    StepResult move_step() const;
    // C1:6315  The same up to the target cell, where the move simply ends. `how` receives how far
    // the step had got.
    StepResult finish_step(Reach *how = nullptr) const;
    // The head of the step routines: keeps to the lane, then looks at the target cell.
    Reach reach() const;
    // C1:50A4  A flame on the enemy's cell hurts it; a hurt enemy with no hit point left starts
    // dying.
    FlameResult flame_check() const;
    // C1:5110  Hurt: it stops and plays the hurt animation (a carrier lets go first).
    void hurt() const;
    // C1:5177  A carrier lets go of what it carries and faces its way again.
    void let_go() const;
    // Whether let_go() has something to drop (it carries something it has not dropped yet).
    bool drops_carried() const;
    // C1:51BE  A carrier drops what it carries: a free object (type $F1) appears at its position,
    // one row up. False: no free object slot (nothing happens).
    bool drop_carried() const;
    // C1:525E  The dropped object takes the carrier's heading and the graphics rows of that heading.
    void copy_carried_tiles(const Object &dropped) const;
    // C1:4F25  The hurt animation is over: the walking animation again.
    void recover() const;
    // C1:50EE  The last hit point is gone: flashing, then the timer ends it.
    void start_dying() const;
    // C1:4ED5  The animation timer ran out: what happens next depends on the animation flags.
    // `burst` receives the sound queued when the flashing is over (if it burst).
    TimerResult timer_done(std::optional<sound::Command> *burst = nullptr) const;
    // C1:5028  The enemy falls apart: score, or (a shooter or teleporter) its cell goes back to
    // what it was.
    void die() const;
    // C1:4FFB  The last animation of the death.
    void start_death_animation() const;
    // C1:4F6A  The flashing is over: a blast-type effect hands the stage a signal; any other
    // enemy bursts (sound, burst animation). Returns the sound it queued, as queued.
    std::optional<sound::Command> end_dying() const;
    // C1:65D2  What every enemy does each frame: the hurt timer, the movement, the platform drift,
    // the flash, and the tile it stands on.
    void common_tick() const;

    // C1:64FE  Where the live object list stands in `index` (the end of the list when it is not
    // there) and what is written for it in ObjectCells / ObjectTargetCells.
    enum class Noted { NotListed, Hidden, HiddenMount, Visible };
    struct Noting { Noted how; uint16_t index; };
    Noting note_cells() const;

    // C1:5624  Whether its type is one of those that never hurt (the list C5:D850). `end` is the
    // list position the scan stopped at.
    struct HarmlessScan { bool harmless; uint16_t end; uint16_t entry; };
    HarmlessScan scan_harmless_types() const;

    // C1:558E  The first harmful enemy whose cell is `cell` (the players are in the list too).
    // `last_skip` is why the last object looked at was passed over; `index` where the list ended
    // (or the enemy was found).
    static CellOccupant on_cell(uint16_t cell);
    // Why this object is not a harmful enemy on `cell` (none: it is one).
    std::optional<Skip> skipped_for(uint16_t cell) const;

    // C1:5518  The player touches a harmful enemy: a rider dismounts, a player with hearts loses
    // one and flashes, one without dies.
    static Touch touch_player(const player::Player &p);

    // C1:61E8  Whether the screen is bright enough for the enemies to act (they freeze in fades).
    static bool awake_screen();
    // C1:61E8  Run the type's routine (when the screen is bright enough).
    void dispatch() const;
    // C1:623E  The routine of this type (the table is indexed by the type's low 6 bits), and the
    // table offset it was found at.
    uint32_t ai_routine(uint16_t *table_offset = nullptr) const;

    // C1:9325 / 937D / 93D2 / 942A  Walk cell by cell from the enemy towards the player's cell along
    // a row or column, up to `range` steps; solid tiles and bombs stop it unless `through_walls`.
    // Note::Target: a sighting makes the next cell towards the player the target.
    LineOfSight look_along(Axis axis, Note note, uint16_t range, bool through_walls) const;
    // C1:8AF9  The player is in the same 8-pixel row or column band: look along it.
    Sighting look_for_player(uint16_t range, bool through_walls) const;

    // The aim of a chaser: the low nibble of +$D0 holds the directions the player is in, as Heading
    // bits (both an x and a y bit when it is diagonal).
    // C1:906D  Work out the aim from the positions (8-pixel resolution).
    void aim_at_player() const;
    // How a chase leg starts (C1:8F58).
    enum class Leg { Horizontal, Vertical };
    struct LegStart {
        Leg leg;
        std::optional<uint16_t> vertical_distance;   // the distance in y it compared (diagonal aim only)
    };
    // C1:8F58  Start a leg towards the player along the axis it is further away on (ties:
    // horizontal); an aim with one axis starts along that one.
    LegStart start_leg() const;
    // C1:8FB3 / C1:9010  Start a leg to the right or left / down or up: stop, speed from the record,
    // one cell step, target and heading from the aim.
    void start_leg_horizontal() const;
    void start_leg_vertical() const;

    // The detour of a chaser (C1:8BA2-8E05): +$DC / +$DE say which side it turns to on the row /
    // column axis (0: right / down, 1: left / up); a chaser prefers to turn back on the axis it
    // is moving on and picks a random side on the other. +$CC counts the legs it may still go.
    // C1:8E05  Choose the sides from the heading and the random word.
    void choose_detour_sides() const;
    // C1:8DCF / C1:8D99  Head along the row (right or left) / the column (down or up), one cell.
    void turn_to(Axis axis) const;
    // C1:8C18  At a cell centre: turn to the side that is free (the first side the heading
    // prefers, then the other).
    DetourTurn detour_turn() const;
    // C1:8D29  The first move of a detour: aside along the other axis when that is free.
    void first_detour_move() const;
    // C1:8D0E  Start a detour.
    void start_detour() const;
    // C1:8BC1  One step of the detour; over when it stopped.
    DetourStep detour_step() const;
    // C1:8BA2  The detour (started on the first call); when it is over the chase goes on.
    DetourStep detour() const;
    // C1:8EA9  One step of a chase leg: it stops (and detours) when blocked or when the player
    // has moved to another side.
    ChaseLeg chase_leg() const;
    // C1:8843  The chaser's frame: finish the step, then detour or start a leg and take a step.
    ChaseTick chase_update() const;

    // C1:77AD  Put the coordinate across the direction of movement on the middle of the cell.
    void keep_to_lane() const;

private:
    Move move_flags() const { return Move(uint16_t(u16(off_move))); }
    void set_move_flags(Move f) const { u16(off_move) = uint16_t(f); }

    // The side step of a detour on an axis: +-2 along the row, +-$80 along the column.
    uint16_t side_step(Axis axis) const;
    // Stand on the centre of the cell and wait; `keep` is what stays of the move flags.
    void stop_for_a_while(Move keep) const;
    // C1:64D6  Free the object's own entry in ObjectCells / ObjectTargetCells (its old target
    // must not block it), unless an earlier enemy heads for the cell that was tested last.
    void release_own_entry() const;

    // Fields of the record (beyond the Object ones).
    static constexpr uint16_t off_speed = 0x46;          // whole pixels per frame
    static constexpr uint16_t off_speed_frac = 0x48;
    static constexpr uint16_t off_step = 0x4A;           // the cell offset of one step on the heading
    static constexpr uint16_t off_target = 0x4C;         // the cell it heads for
    static constexpr uint16_t off_wait = 0x4E;           // frames to stand still before the next move
    static constexpr uint16_t off_kind = 0x44;           // index of the kind in the score / animation tables
    static constexpr uint16_t off_action = 0x50;         // what the type is busy with (0 = nothing)
    static constexpr uint16_t off_heading = 0x6C;
    static constexpr uint16_t off_move = 0xC0;
};

struct CellOccupant { std::optional<Enemy> enemy; uint16_t index; std::optional<Skip> last_skip; };

// C1:52C5  The per-frame update of every live object from the first enemy on: non-enemies, then
// the awake enemies' AI and cell notes, then everyone's animation, wrap and timer. Returns
// whether the last object it went through was a sleeping enemy (its tests are all that ran).
bool update_objects();

}  // namespace enemy

// Hook adapters (game.c); the enemy is in [$6A]. The carry flag is the original's answer where
// the asm callers branch on it.
extern "C" void Enemy_CellTaken(void);
extern "C" void Enemy_UpdateGeneric(void);
extern "C" void Enemy_ReadNeighbours(void);
extern "C" void Enemy_PickRandomMove(void);
extern "C" void Enemy_StartMove(void);
extern "C" void Enemy_SetVelocity(void);
extern "C" void Enemy_ContinueMove(void);
extern "C" void Enemy_MoveStep(void);
extern "C" void Enemy_FinishStep(void);
extern "C" void Enemy_KeepToLane(void);
extern "C" void Enemy_StopAtCentre(void);
extern "C" void Enemy_FlameCheck(void);
extern "C" void Enemy_Hurt(void);
extern "C" void Enemy_HurtStop(void);
extern "C" void Enemy_HurtDone(void);
extern "C" void Enemy_Dying(void);
extern "C" void Enemy_TimerDone(void);
extern "C" void Enemy_Die(void);
extern "C" void Enemy_DeathAnimation(void);
extern "C" void Enemy_DyingOver(void);
extern "C" void Enemy_CommonTick(void);
extern "C" void Enemy_DropCarried(void);
extern "C" void Enemy_CarriedTiles(void);
extern "C" void Enemy_NoteCells(void);
extern "C" void Enemy_HarmlessType(void);
extern "C" void Enemy_OnPlayerCell(void);
extern "C" void Enemy_PlayerContact(void);
extern "C" void Enemy_Dispatch(void);
extern "C" void Enemy_ObjectsUpdate(void);
extern "C" void Enemy_SightRow(void);
extern "C" void Enemy_SightColumn(void);
extern "C" void Enemy_SightRowTarget(void);
extern "C" void Enemy_SightColumnTarget(void);
extern "C" void Enemy_SeesPlayer(void);
extern "C" void Enemy_SeesPlayerXRay(void);
extern "C" void Enemy_AimAtPlayer(void);
extern "C" void Enemy_StartLeg(void);
extern "C" void Enemy_StartLegHorizontal(void);
extern "C" void Enemy_StartLegVertical(void);
extern "C" void Enemy_ChaseDetour(void);
extern "C" void Enemy_ChaseLeg(void);
extern "C" void Enemy_ChaseUpdate(void);
