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
#include <variant>
#include <array>

#include "objects.hpp"
#include "sound.hpp"

namespace bombs { class Bomb; }
namespace player { class Player; }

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
    ExtraLife = 0x96,       // wanders; the player that touches it gets a life
    BombEater = 0x95,       // walks over bombs and eats them; heads for the nearest within 5 cells
    Igniter = 0x91,         // a chaser; close to the player it stops and sets the cell next to it on fire
    CarrierA = 0xA4,        // carry another object and let go of it when hurt
    CarrierB = 0xA6,
    HurtChaser = 0x82,      // walks; once a hit has not killed it, it chases at 1 px a frame for good
    XRayChaser = 0x85,      // walks until it sees the player through walls, then chases for good
    QuickBlaster = 0x88,    // a chaser that sets off a blast on its own cell every 320 frames
    Blaster = 0x89,         // ... every 448 frames, a blast that goes through items
    QuickeningChaser = 0x93,    // as $85, and each of its first three hits makes it faster
    Puller = 0x8C,          // chases; a player it sees within 4 cells is pulled towards it
    EvenSwitchChaser = 0x8A,    // the switch panel even: a fast x-ray chaser; odd: a slow walker
    OddSwitchChaser = 0x97,     // ... the other way round
    Dasher = 0x86,          // after 64 frames: dashes up to 4 cells (towards the player in sight), rests
    JumpPadRight = 0xE0,    // world 3: catches the player on its centre, throws it 8 cells right
    JumpPadLeft = 0xA0,     // ... left (the two share the routine: the table is indexed by 6 bits)
    BlockPasser = 0x8E,     // walks through soft blocks and walls but $C5 / $C6; heads for a player in sight
    BlockLayer = 0x87,      // the generic walker; every third move it starts leaves a soft block behind
    Lurker = 0x8B,          // a walker that rests $500 frames wherever it stops, crouching at the end
    Charger = 0x81,         // a walker that charges (1.5 px a frame) at a player it sees in line within 6 cells
    Lunger = 0x92,          // a walker that lunges every 192 frames: a player 1-3 cells ahead gets a flame
    Shot = 0xB2,            // a Shooter's shot: flies until a wall, tile $43 or an object stops it
    Exit = 0x80,            // the exit: opens once the panels are done and no enemy that counts is left
};

// The per-type routines that run natively (the table C1:623E gives the routine of a type; the
// others still run in the interpreter).
enum class Routine : uint32_t {
    Generic = 0xC162D7,     // the plain walkers
    HurtChaser = 0xC18B35,
    XRayChaser = 0xC18A8F,
    QuickBlaster = 0xC187BB,
    Blaster = 0xC186EB,
    QuickeningChaser = 0xC1CAEF,
    Puller = 0xC1844F,
    EvenSwitchChaser = 0xC1B85A,
    OddSwitchChaser = 0xC1B81B,
    Dasher = 0xC1664B,
    Lurker = 0xC1836E,
    BlockLayer = 0xC1CD70,
    BlockPasser = 0xC1CBE7,
    JumpPad = 0xC1A4FE,
    Lunger = 0xC1BDD9,
    Charger = 0xC190D2,
    Exit = 0xC1947F,
    Shot = 0xC1BFD5,
    Lifter = 0xC16B90,      // the mini-bosses $A4 / $A6
    Juggler = 0xC16D3C,     // ... $A5 / $A7 / $A8
    ExtraLife = 0xC1CA78,   // from here on: the types of update_plain()
    BombEater = 0xC1B347,
    Igniter = 0xC1BA6B,
    Shooter = 0xC1C091,
    Teleporter = 0xC1C473,
    Rider = 0xC196FA,
    Cart = 0xC1989E,
    Shuttle = 0xC19C66,
    TrackBlock = 0xC1A1ED,
    LiftOff = 0xC1A43F,
    Furnace = 0xC1A8CE,
    PushBlock = 0xC1A6F3,
    SpatBomb = 0xC1AAC0,
    PulledBomb = 0xC1AB52,
    KickedBomb = 0xC1B0E0,
    WalkingBomb = 0xC1B07D,
    ThrownBomb = 0xC1B1AE,
    SunSpawner = 0xCCEA01,
    DropperSpawner = 0xCCEA28,
    BouncerSpawner = 0xCCEA4F,
    RobotSpawner = 0xCCEA76,
    FinalSpawner = 0xCCEA9D,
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
    // A blaster's attack (the low bits, as the carrier's).
    Attacking = 0x0001,     // its count ran out: the attack runs instead of the walk
    Crouching = 0x0002,     // it crouches on its cell's centre
    Blasted = 0x0004,       // the blast went off
    Resting = 0x0008,       // it rests after the blast
    // A puller's hold on the player (the low bits too).
    Pulling = 0x0001,       // it holds the player in its pull
    LetGo = 0x0008,         // a hit made it let go (once)
    // A charger's charge (the low bits too).
    Charging = 0x0080,      // it saw the player: it stands, then charges
    Rushing = 0x0040,       // ... the wait is over: it charges
    // A carrier's throw (the low bits too).
    Throwing = 0x0001,      // it threw what it carried: the throw's animation runs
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

// What a blast's hit did to the enemy (C1:1E54): a Shooter or Teleporter is stunned (C1:1E6F),
// any other enemy loses a hit point (C1:1EE2).
enum class Blow {
    Mounted,                // a Shooter that has become a mount: nothing
    AlreadyStunned,         // it is stunned already
    Busy,                   // its +$D0 count is running: nothing
    Stunned,                // stunned: frozen and flashing until it is let go
    Immune,                 // its hit points are $7F: nothing
    Shielded,               // a carrier busy with what it carries: nothing
    Wounded,                // hurt, one hit point fewer
    Dying,                  // hurt, and that was the last hit point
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
// C1:64FE: what an enemy noted of its cells in the object lists.
enum class Noted { NotListed, Hidden, HiddenMount, Visible };
struct Noting { Noted how; uint16_t index; };

// One step of a move (C1:6366): how far it had got, and the cell on it tried when centred.
struct MoveStep {
    Reach reach;
    std::optional<Continuation> cont;   // centred: the try to go on
    StepResult result;
};
// How a random direction pick went (C1:6466).
enum class Pick {
    Waiting,                // the pause is not over (the wait counted down)
    Wall,                   // the random direction holds a wall
    Bomb,                   // ... or a bomb
    Taken,                  // another enemy stands in that cell or heads for it
    Picked,                 // the target, heading and step are set
};
struct DirectionPick {
    Pick how;
    uint16_t index;         // the random direction (0-3: up, down, left, right)
    uint16_t value;         // Waiting: the wait left; Wall / Bomb: the tile
    CellScan scan;          // Taken: where the list scan ended
    explicit operator bool() const { return how == Pick::Picked; }
};
// What a walker does once the hurt check has let it go (C1:62F7 and its copies in the types
// that walk until they chase): a move goes on, or it looks around and picks a direction.
struct Walk {
    bool stepped;                       // it was moving: one step
    MoveStep step;
    bool top_row;                       // (not moving) it stands in the top row: no neighbours read
    DirectionPick pick;
    bool started;                       // it picked a direction and started the move
};
// The hurt check at the head of the walker types (C1:62E3 and its copies).
enum class Resume {
    NotHurt,                // it was not hurt
    Frozen,                 // hurt, the hurt animation still runs: nothing more this frame
    Resumed,                // the hurt animation is over: the move starts again
};
// The flame check and the tick every walker type starts its frame with.
struct Head {
    FlameResult flame;
    uint16_t cell_before;   // the cell before the tick (the tile update moves it)
};
// C1:62D7: the frame of the generic walker.
struct GenericTick {
    Head head;
    Resume resume;
    Walk walk;              // unless Frozen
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

// The frame of a walker that turns into a chaser for good (C1:8A8F, 8B35): the head, the hurt
// check, then the chase, or a look for the player (the types that look) and the walk.
struct ChaserTick {
    Head head;
    Resume resume;
    bool chasing;                       // it chased (otherwise it walked); not when Frozen
    std::optional<Sighting> sighting;   // walking: it looked for the player
    bool spotted;                       // ... saw it, and chases from the next frame on
    Walk walk;
    ChaseTick chase;
};

// The blast a blaster sets off (C1:8962 with A = the kind).
enum class BlastKind : uint16_t {
    Plain = 0,              // $88
    Piercing = 1,           // $89: the flames go through items
};
// C1:8962: how the blast went.
struct BlastSpawn {
    enum class How {
        AlreadyBlasted,     // it went off before
        Crouching,          // the crouch animation is not over (`timer` is its timer)
        NoSlot,             // every bomb slot is in use: no blast (it counts as gone off)
        Spawned,
    } how;
    uint16_t timer;
    uint16_t slot;                      // Spawned: the bomb (its slot in bank $7F)
    std::optional<uint16_t> last_cell;  // Spawned: the last cell a flame side looked at
    bool flame_c, flame_v;              // Spawned: the carry and overflow the extensions left
};
// C1:88D4: what the wait after the blast did.
enum class BlastWait {
    NotBlasted,             // no blast yet
    Counting,               // the countdown (+$BC) runs
    Resting,                // it rests (the rest animation is not over)
    Over,                   // the rest is over: the AI starts again (reset_ai)
    StartedRest,            // the rest starts
};
// C1:8777 / 8890: the frame of a blaster's attack.
struct AttackTick {
    bool reset;             // it stood on a tile with bit 6 set: no attack, the AI starts again
    bool started;           // the crouch started this frame
    BlastSpawn spawn;
    BlastWait wait;
};
// C1:86EB / 87BB: the frame of a blaster.
struct BlasterTick {
    bool counted;           // it counted towards the attack
    uint16_t count;         // ... to this
    bool attacked;          // the attack ran (otherwise `rest`: the head, the chase or the walk)
    AttackTick attack;
    ChaserTick rest;
};

// C1:84B0: what a puller did about the player this frame.
enum class Pull {
    Resting,        // its count (+$EC) has not reached $40 yet
    Hurt,           // it is hurt (and let go already, or held nothing)
    LetGo,          // it is hurt: it lets go of the player
    PlayerDying,    // C1:8520: the player is dying: it does not look
    OffCentre,      // ... it is not near the centre of its cell
    Unseen,         // ... the player is not in sight within 4 cells
    Started,        // ... it is: the pull starts (C1:85D5)
    Taken,          // ... another puller holds the player: it gives up (C1:86A6)
    Holding,        // C1:84F7: the player is still in sight: the pull goes on
    Escaped,        // ... it is not: it gives up
    Tired,          // ... the pull went on for $140 frames: it gives up
};
struct PullTick {
    Pull how;
    uint16_t count;                     // +$EC after the count (Resting), +$BE (Holding, Tired)
    uint16_t moves;                     // the move flags it tested
    uint16_t player_state;              // PlayerDying: the player's state word
    uint16_t tolerance;                 // from OffCentre on: how near the centre counts
    uint16_t towards;                   // Started / Taken: the heading of the player (bits)
    std::optional<Sighting> sighting;   // from Unseen on (and C1:84F7)
    bool busy() const { return how == Pull::Started || how == Pull::Holding; }
};
// C1:844F: the frame of a puller.
struct PullerTick {
    Head head;
    PullTick pull;
    Resume resume;                      // (when it was not busy with the player)
    bool chasing;
    uint16_t heading, facing_before;    // chasing: what C1:8573 compared
    ChaseTick chase;
    Walk walk;
};

// $8A / $97: the switch panel's state ($7E5AAC) they chase at.
enum class SwitchParity { Even, Odd };
// C1:B85A / B81B: the frame of a switch chaser.
struct SwitchChaserTick {
    bool checked;           // it was not hurt: it looked at the panel from its cell's centre ...
    uint16_t tolerance;     // ... this near
    bool centred;           // ... and was
    uint16_t state, noted;  // ... the panel's state, and the one it had noted (+$BE)
    bool switched;          // ... which differed: it changed its ways (C1:B937 / B9D1)
    bool chases;            // the chaser's frame (otherwise the walker's, C1:62D7)
    GenericTick walker;
    ChaserTick chaser;
    uint16_t heading, facing_before;    // chasing: what C1:BD92 compared
};

// C1:66B1: how one step of a dash ($86) went.
enum class Dash {
    AheadBlocked,           // the cell on from its own holds a wall or a bomb: it stops
    TargetBlocked,          // ... the target cell does
    NotThere,               // it has not got to the target cell yet
    NotCentred,             // in the target cell, not near its centre yet
    Continued,              // at the centre: it goes on to the next cell
    Done,                   // ... it has dashed 4 cells: it stops
    Stuck,                  // ... the next cell is not free: it stops
};
struct DashStep {
    Dash how;
    uint16_t ahead;                     // the cell on from its own (its cell + the step)
    uint16_t target;                    // the target cell it looked at
    uint16_t tile;                      // AheadBlocked / TargetBlocked: the tile that stopped it
    uint16_t tolerance;                 // from NotCentred on: how near the centre counts
    uint16_t cells;                     // Continued / Done / Stuck: the cells it has dashed (+$BE)
    std::optional<Continuation> cont;   // Continued / Stuck: the try to go on
    bool stopped() const { return how != Dash::NotThere && how != Dash::NotCentred && how != Dash::Continued; }
};
// C1:6751: a dasher picks its direction: towards the player when it sees it, else at random.
struct DashPick {
    std::optional<Sighting> sighting;   // the wait was over: it looked
    DirectionPick pick;
};
// C1:664B: the frame of a dasher.
struct DasherTick {
    Head head;
    bool warming;                       // its first 64 frames: nothing more
    uint16_t warm_count;                // not warming: the count it compared (+$BC)
    Resume resume;
    bool stepped;                       // it was dashing: one step
    DashStep step;
    DashPick pick;                      // not dashing: it looked around and picked a direction
    bool started;                       // ... and set off
};

// C1:83B0: the lurker's pose at the end of its rest.
struct LurkPose {
    bool hurt;                          // it is hurt: nothing
    uint16_t moves;                     // the move flags it tested
    uint16_t wait;                      // ... else the rest it has left (+$4E)
    bool crouched;                      // ... at $20: it crouches
};
// C1:836E: the frame of a lurker.
struct LurkerTick {
    Head head;
    LurkPose pose;
    Resume resume;
    Walk walk;                          // unless Frozen; its step is C1:83E0
};

// C1:CDB2: the block a block layer leaves behind.
struct BlockDrop {
    uint16_t count;                     // the moves it counted (+$BE) ...
    bool due;                           // ... up to 3: a block is due
    uint16_t tile;                      // ... what its cell holds (only an empty one gets the block)
    bool laid;
};
// C1:CD70: the frame of a block layer.
struct BlockLayerTick {
    GenericTick walker;
    std::optional<BlockDrop> drop;      // it started a move
};

// C1:CC87: a block passer picks its direction: towards the player when it sees it, else (when
// the wait is over) at random.
struct PassPick {
    Sighting sighting;
    DirectionPick pick;
    Noting noted;                       // Picked: C1:64FE noted the new target
};
// C1:CBE7: the frame of a block passer.
struct PasserTick {
    Head head;
    Resume resume;
    bool stepped;                       // it was moving: one step (C1:CC2D)
    MoveStep step;
    PassPick pick;                      // not moving: it looked around and picked a direction ...
    bool started;                       // ... and set off
};

// C1:9661: an object catches the first player standing (within 8 pixels each way) on its cell.
struct Catch {
    uint16_t cell, player_cell;         // the cells it compared
    uint16_t dx, dy;                    // ... then the distances (the sign dropped)
    bool dx_overflow, dy_overflow;      // ... and the overflow of their subtractions
    enum class How { OtherCell, FarX, FarY, Caught } how;
    explicit operator bool() const { return how == How::Caught; }
};
// C1:A603: a jump pad throws the player.
struct Throw {
    uint16_t side;                      // 0: a right pad, 2: a left one (X at the end)
    uint16_t sound_next, sound_head;    // the sound queue: its tail + 4 and its head before the push
    bool sound_stored;                  // ... the launch sound got a slot
    sound::Command sound;               // ... as it was queued
};
// C1:A4FE: the frame of a jump pad.
// C1:94B1: the first player pushing up against the exit from the cell below it.
enum class ExitHold {
    OffTile,                            // the player's tile is not 1
    NotPushing,                         // ... it does not press up
    Elsewhere,                          // ... the cell 8 px above it is not the exit's
    Held,                               // ... it is: its y goes to the centre of its cell
};
// (Elsewhere, Held) the cell 8 px above the player and the pixel position it looked at.
struct ExitPush { ExitHold how; uint16_t looked, x, y; };
// C1:9601: the exit opens.
struct ExitOpening {
    bool opened;                        // the count is out (at once in worlds 1 and 3): it opens
    std::optional<sound::Command> sound;   // the last sound it queued ($4B the first frame, $71 at the end)
    bool sound_carry;                   // ... C3:A4B5's carry (the slot after the tail reached the head)
    uint16_t count;                     // the frames counted (not worlds 1 and 3)
};
// C1:9518: a flame on the closed exit lets out the first enemy hidden in it.
enum class Release {
    BossStage,                          // stages x-7 and x-8: nothing
    NotBurning,                         // no flame on the exit
    NoneHidden,                         // no enemy left to let out
    Released,                           // one came out at its home cell
};
struct ExitRelease {
    Release how;
    uint16_t position;                  // the list position it stopped at ($22)
    enum class Last { None, Awake, Kept } last;   // NoneHidden: what the last entry was (none at all, not
                                                  // hidden, of a kind the exit keeps)
    uint16_t entry;                     // the last object it looked at (Released: the one let out)
};
// C1:BFD5: the frame of a shot ($B2).
struct ShotTick {
    uint16_t cell_before;               // the cell before the tile update
    enum class How {
        Stopped,                        // a wall (bit 7) or tile $43 on its cell: it is gone
        Missed,                         // nothing on its cell it could hit (it may be gone all the same)
        Spent,                          // an object of a Kind with bits 8-11 on its cell: it is gone
        AlreadyHurt,                    // an enemy on its cell is in its hurt animation
        Struck,                         // ... it hit one (C1:1E54)
    } how;
    bool wall;                          // Stopped: by the tile's bit 7 (not tile $43)
    uint16_t position;                  // the list position it got to ($5C)
    uint16_t target;                    // the last object it looked at ($82)
    enum class Look { Cell, Flags, Kind } last;   // what it tested last
    Blow blow;                          // Struck
};

// The mini-bosses ($A4-$A8). While the stage's intro runs ($7E5E48 on) the boss walks out of the
// gate; a carrier ($A4 / $A6) picks up a bomb it stands on and throws it at the player.
// C1:6813: a frame of the walk out of the gate.
enum class WalkInLeg {
    Aside,                  // along the gate's column until the cell towards the middle is open
    Across,                 // along the row to the middle column
    Up,                     // up until it stands on a tile of code 9: the intro is over
};
struct WalkIn {
    bool started;           // its first frame (C1:6AEC)
    bool gate_shut;         // the gate's cell is solid: it waits
    WalkInLeg leg;
    bool leg_over;          // Aside / Across: the leg ended, it stopped on its cell's centre
    bool posed;             // the leg's animation was set (its first frame)
    uint16_t probe;         // Aside: the cell towards the middle it looked at
    uint16_t tile;          // ... its tile; Up: the tile it stands on
    bool arrived;           // Up: the intro is over
};
// C1:6E72: where a carrier throws what it carries.
struct ThrowAim {
    std::optional<Heading> seen;        // the way it saw the player (none: the way it faces, 3 cells)
    uint16_t distance;                  // the cells to the player ($56)
    std::optional<uint16_t> cell;       // the last cell a look stepped on
    Heading stepped_along;              // ... the look it was
    bool thrown;                        // a free object slot: the throw went off
};
// C1:6E46: the frame's part of a carrier with a bomb in its hands.
struct ThrowTick {
    enum class How {
        Lifting,                        // the lift's animation runs
        Thrown,                         // it is over: it threw
        Throwing,                       // the throw's animation runs; `over`: it ended
    } how;
    bool over;
    ThrowAim aim;
};

// C1:722A: what a mini-boss did with one of its bombs (by the world).
enum class BombTrick { None, Kick, Walk, Detonate };    // the worlds 1, 3 and 4; the others none
struct BombPlay {
    BombTrick trick;
    enum class How {
        Ignored,            // not a world with a trick
        PlayerAbsent,       // Kick / Detonate: the first player is not on the stage
        OnBoss,             // Detonate: the bomb lies on the boss's own cell
        Unseen,             // Kick: no line to the player within 10 cells whose first cell is free;
                            // Detonate: nobody in its reach
        Spared,             // Detonate: the first spawned object is in its reach
        FuseLow,            // Kick / Walk: under 3 fuse ticks left: left alone
        NoSlot,             // ... no free object slot
        Kicked,             // it slides towards the player (a type $EF object)
        Walking,            // it walks (a type $B0 object)
        Detonated,          // the player is in its reach: it goes off at once
    } how;
    std::optional<bool> overflow;       // the overflow of the last cell sum of the looks
};
// C1:71FA: the frame's tricks with the bombs of the special thrower.
struct BombsPlay {
    static constexpr size_t kMaxPlays = 40;    // the bomb slots (C1:278C)
    std::array<BombPlay, kMaxPlays> plays;
    size_t count;                       // the plays filled in
    uint16_t end;                       // the list position of the end mark
    std::optional<uint16_t> last;       // the last bomb of the list
};

// C1:8098: whether the next two cells ahead are free (no bomb, flame, solid tile or blast).
struct WayAhead {
    bool blocked;
    enum class By { Bomb, Flame, Solid, Blast } by;     // blocked: what stopped it
    uint16_t cell;                      // the last cell it looked at
    uint16_t tile, blast;               // ... what lies there
    bool overflow;                      // the overflow of its step
};
// C1:80F1: a mini-boss lays a bomb on its cell.
enum class Lay {
    Busy,                               // it carries something (+$50)
    NoBombs,                            // its bombs are all out (+$F1)
    Barred,                             // its cell's tile has bit 6
    Occupied,                           // an item or a type $29 object lies on its cell (C1:813D)
    NoSlot,                             // no free bomb slot (its counts went all the same)
    Laid,
};
struct BombLay {
    Lay how;
    uint16_t tile;                      // Barred: its cell's tile
    uint16_t position;                  // the object list position C1:813D stopped at ($68)
    std::optional<uint16_t> looked_at;  // ... the last object of $8400 on it looked at ($A6)
    bool matched;                       // ... one of them was an item or $29 (it noted its cell in $66)
    uint16_t found_cell;                // Occupied: the cell
    bool flame_c, flame_v;              // Laid: the flags the flame sides left
};
// C1:80D0: after the decision, with the way ahead free, the count to the next bomb.
struct HuntAfter {
    WayAhead way;
    enum class How { Blocked, Counting, Laying } how;
    uint16_t count;                     // Counting: what is left
    BombLay lay;
};
// C1:7755: a frame of a mini-boss's hunt.
struct HuntStep {
    enum class How {
        Blocked,                        // a bomb or solid tile on its target cell: it stopped and decided
        Walking,                        // not on its target cell yet
        OffCentre,                      // on it, not near its centre yet
        Decided,                        // near the centre: it decided
    } how;
    uint16_t tolerance;                 // OffCentre / Decided: the centre box
    std::optional<BombLay> corner;      // Blocked / Decided: cornered, it laid a bomb (C1:7973)
    HuntAfter after;
};

// C1:6CDE: a mini-boss that stays on one cell too long gets a blast mark there (it flees it).
struct Linger {
    enum class How {
        Hurt,                           // hurt: nothing
        Moved,                          // on another cell: the count starts again (the old mark goes)
        Counting,                       // on the same cell, the count still below the limit
        Marked,                         // the limit passed, the mark already set
        Marking,                        // the limit passed: it marks its cell
    } how;
    uint16_t count;                     // Counting: the frames on the cell
    uint16_t mark;                      // Moved / Marked: the mark there was (0: none)
    uint16_t left;                      // Moved: the cell it was on
};
// C1:6BF4: the four looks 6 px around it for the stage's border tile.
struct BorderLook {
    uint16_t x, y;                      // the pixel of the last look
    uint16_t tile, index;               // ... the tile there, and C0:BFE2's cell index ($4E)
    uint8_t looks;                      // looks made (1-4)
    bool touched;                       // the last one saw the border: it stopped, its hunt reset
};
// C1:6D96: the lifter's (types $A4/$A6) contact with a bomb on its cell.
struct BombContact {
    enum class How {
        Carrying,                       // it carries (+$50 = 1): the throw goes on
        Busy,                           // +$50 something else: nothing
        Hurt,                           // hurt: nothing
        NoBomb,                         // no bomb tile on its cell
        NotFound,                       // no bomb of the list fit: it ran to the end mark
        Lifted,                         // it picked up the bomb on its cell
    } how;
    ThrowTick throwing;                 // Carrying
    uint16_t tile;                      // NoBomb: its cell's tile
    uint16_t position;                  // NotFound: the list position of the end mark
    // NotFound: why the last bomb looked at did not fit (None: the list was empty)
    enum class Miss { None, Fuse, Busy, NotLive, Elsewhere } miss;
};

// C1:67FD: while the stage's intro runs, a mini-boss only walks in.
struct IntroTick {
    bool running;
    WalkIn walk;                        // running
};
// C1:6B90 / 6D3C: the frame of a mini-boss.
enum class MiniBoss {
    Lifter,                             // $A4 / $A6 (C1:6B90): lifts the bombs on its cell and throws them
    Juggler,                            // $A5 / $A7 / $A8 (C1:6D3C): plays with the bombs of the list
};
struct MiniBossTick {
    MiniBoss kind;
    IntroTick intro;                    // running: nothing more
    Head head;
    BombContact contact;                // Lifter
    BombsPlay plays;                    // Juggler
    Linger linger;
    BorderLook border;
    enum class How {
        Intro,
        Busy,                           // the lifter carries (+$50): nothing more
        Hurt,                           // hurt, the animation not over yet
        Hunting,                        // its hunt runs (+$C0 bit 15)
        Wandering,                      // it walks about at random
    } how;
    bool recovered;                     // the hurt animation was over: stopped, its hunt reset
    HuntStep hunt;                      // Hunting
    Walk walk;                          // Wandering
};

// C1:947F: the frame of the exit ($80).
struct ExitTick {
    uint16_t cell_before;               // the cell before the tile update
    enum class How {
        Open,                           // it has opened: its animation runs, then its cell's tile is back
        Shut,                           // the panels are not done: it holds the player
        Opening,                        // they are: it opens
        Blocked,                        // an enemy that counts is alive: it holds the player, lets one out
    } how;
    bool finished;                      // Open: the animation is over (the tile is back)
    ExitPush push;                      // Shut, Blocked
    ExitOpening opening;                // Opening
    ExitRelease release;                // Blocked
};

struct JumpPadTick {
    uint16_t cell_before;               // the cell before the tile update
    uint16_t moves;                     // the move flags it tested
    enum class How {
        Flying,                         // it has thrown the player: it waits for it to land ...
        Holding,                        // it holds the player while its count (+$C2) runs ...
        Thrown,                         // ... the count ran out: it throws it
        Busy,                           // idle; the player is busy (status $0803): no catch
        Missed,                         // ... the catch failed
        Caught,                         // ... it caught the player
    } how;
    bool landed;                        // Flying: the player came down on the landing cell
    uint16_t landing;                   // ... the cell it compared with the player's
    uint16_t count;                     // Holding: the count left
    uint16_t player_status;             // idle: the player's status word it tested
    Catch grab;
    Throw thrown;
};

// C1:BE71: what the strike of a lunge ($92) found.
enum class Strike {
    AlreadyStruck,          // it struck the player before (+$D0 bit 1)
    TooEarly,               // the lunge's frame count (+$DA) is below $3E ...
    TooLate,                // ... or $55 and up: no strike
    Hit,                    // the player stands 1-3 cells ahead: a flame on its cell
    Missed,                 // it does not
};
struct LungeStrike {
    Strike how;
    uint16_t tested;                    // the state (AlreadyStruck), else the frame count it compared
    uint16_t cell;                      // Hit: the player's cell; Missed: the last cell it looked at
    uint16_t player_cell;
};
// C1:BEDF: a frame of the lunge.
struct LungeFrame {
    bool over;                          // the animation is over: the lunge ends (else: the strike)
    LungeStrike strike;
    uint16_t struck;                    // over: the cell it struck (0: none) ...
    uint16_t saved, floor;              // ... the tile it kept of it and the cell's floor (CellItems)
};
// C1:BE1E: the lunge's part of the frame.
enum class Lunge {
    Hurt,                   // it is hurt: no lunge
    Lunging,                // it lunges (a frame of it)
    Counting,               // it counts towards the next lunge
    OffCentre,              // the count is out but it is not near the centre of its cell
    Started,                // ... it is: the lunge starts
};
struct LungeTick {
    Lunge how;
    uint16_t moves;                     // the move flags it tested
    uint16_t state;                     // from Lunging on: the lunge state (+$D0) it tested
    uint16_t count;                     // Counting: the count after it; OffCentre / Started: the count
    uint16_t tolerance;                 // OffCentre / Started: how near the centre counts
    LungeFrame frame;                   // Lunging
    bool busy() const { return (how == Lunge::Lunging && !frame.over) || how == Lunge::Started; }
};
// C1:BDD9: the frame of a lunger.
struct LungerTick {
    Head head;
    LungeTick lunge;
    Resume resume;                      // not busy with the lunge: the generic walker's
    Walk walk;                          // ... unless Frozen
};

// C1:9178: a step of a charger's walk: as C1:6366, but at a cell's centre it looks for the player.
struct WatchStep {
    Reach reach;
    std::optional<Sighting> sighting;   // centred: the look (C1:91D3)
    std::optional<Continuation> cont;   // ... it did not see the player: the try to go on
    StepResult result;
    bool charged() const { return sighting && sighting->in_sight(); }
};
// C1:9128: a step of the charge.
struct ChargeStep {
    enum class How {
        Rushing,                        // it charges: a move step (C1:6366)
        Waiting,                        // it stands before the charge (+$CA counts down)
        SetOff,                         // ... the wait is over: the charge's speed, then the step
    } how;
    uint16_t wait;                      // Waiting: the wait left
    MoveStep step;                      // Rushing / SetOff
};
// C1:90D2: the frame of a charger.
struct ChargerTick {
    Head head;
    Resume resume;
    enum class How { Walking, Charging, Watching } how;   // (unless Frozen)
    ChargeStep charge;
    WatchStep watch;
    Walk walk;                          // Walking: it stood: the look around and the pick
};

// A type whose routine has nothing to tell its caller (Enemy::update_plain).
struct PlainTick {};

// What the native routine of a type did (Enemy::dispatch).
struct TypeRun {
    Routine routine;
    std::variant<PlainTick, GenericTick, ChaserTick, BlasterTick, PullerTick, SwitchChaserTick, DasherTick, LurkerTick,
                 BlockLayerTick, PasserTick, JumpPadTick, LungerTick, ChargerTick, ExitTick, ShotTick, MiniBossTick> tick;
};

// The animation a chaser shows for each heading.
struct HeadingAnims {
    uint16_t right, left, down, up;
    constexpr uint16_t of(Heading h) const {
        return h == Heading::Right ? right : h == Heading::Left ? left : h == Heading::Down ? down : up;
    }
};
constexpr HeadingAnims kHurtChaseAnims{0x16, 0x1A, 0x18, 0x14};   // C1:8F11
constexpr HeadingAnims kChaseAnims{0x0A, 0x0E, 0x0C, 0x08};       // C1:8A48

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
    GenericTick update_generic() const;
    // The flame check and the tick (C1:50A4, C1:65D2).
    Head flame_and_tick() const;
    // The hurt check: a hurt enemy waits for its hurt animation to end (Frozen), then starts its
    // move again keeping only Moving and the type bit 14 of its move flags (Resumed).
    Resume hurt_check() const;
    void forget_hurt() const;
    Resume resume_after_hurt() const;
    // Go on with the move, or look around and pick a direction.
    Walk walk() const;

    // C1:6571  Remember the four neighbour cells and their tiles (nothing at the top edge).
    void read_neighbours() const;
    // C1:6466  Wait out the pause, then try a random direction. Picked: it set the target,
    // heading and step; start_move() sets it off.
    DirectionPick try_pick_direction() const;
    // C1:63F6  Start the move: the speed in the direction of the heading.
    void start_move() const;
    // C1:640A  Set the speed along the heading, from Speed and SpeedFrac (the move flags stay).
    void set_velocity() const;
    // C1:63BB  Aim at the next cell on, if it is free (the result is true then): that cell is the
    // new target.
    Continuation try_continue() const;
    // C1:6366  One step of a move: stays in its lane and stops (waiting $20 frames) in front of a
    // wall or bomb, or at the centre of a cell whose next cell is blocked.
    MoveStep move_step() const;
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
    // C1:1F41  ... the stop and the hurt animation alone.
    void freeze_hurt() const;
    // C1:1E54  A blast hits it: a Shooter or Teleporter is stunned, any other enemy is hurt.
    Blow struck() const;
    // C1:1E6F  Stunned (unless it is a mount, stunned already or busy): it stops, and flashes in
    // the stun animation until something lets it go.
    Blow stun() const;
    // C1:1EE2  Hit (unless immune, or a carrier busy carrying): hurt, and one hit point fewer; the
    // last one starts its dying.
    Blow take_hit() const;
    // C1:5177  A carrier lets go of what it carries and faces its way again.
    void let_go() const;
    // Whether let_go() has something to drop (it carries something it has not dropped yet).
    bool drops_carried() const;
    // C1:51BE  A carrier drops what it carries: a free object (type $F1) appears at its position,
    // one row up. False: no free object slot (nothing happens).
    bool drop_carried() const;
    // C1:525E  The dropped object takes the carrier's heading and the graphics rows of that heading.
    void copy_carried_tiles(const Object &dropped) const;
    // C1:51BE / 7011  What it carries becomes a free object (type $F1) one row up, heading
    // `heading`, with the graphics rows of `tiles` for that heading. False: no free object slot.
    bool release_carried(uint16_t heading, uint32_t tiles) const;
    // C1:525E / 70E6  The released object's heading and its graphics rows from `tiles`.
    void copy_tiles(const Object &released, uint16_t heading, uint32_t tiles) const;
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
    using Noted = enemy::Noted;
    using Noting = enemy::Noting;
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
    // C1:61E8  Run the type's routine (when the screen is bright enough). Returns what a native
    // routine did (none: the screen is dark, or the routine ran in the interpreter).
    std::optional<TypeRun> dispatch() const;
    // C1:623E  The routine of this type (the table is indexed by the type's low 6 bits), and the
    // table offset it was found at.
    uint32_t ai_routine(uint16_t *table_offset = nullptr) const;

    // Run one of the types that report nothing; false: `routine` is not one of them.
    bool update_plain(Routine routine) const;

    // C1:9325 / 937D / 93D2 / 942A  Walk cell by cell from the enemy towards the player's cell along
    // a row or column, up to `range` steps; solid tiles and bombs stop it unless `through_walls`.
    // Note::Target: a sighting makes the next cell towards the player the target.
    LineOfSight look_along(Axis axis, Note note, uint16_t range, bool through_walls) const;
    // C1:8AF9  The player is in the same 8-pixel row or column band: look along it (C1:91D3 notes
    // the target).
    Sighting look_for_player(uint16_t range, bool through_walls, Note note = Note::Heading) const;
    // C1:8AEB  Look 8 cells through walls and bombs (it sets the stage's sight words so first).
    Sighting look_through_walls() const;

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
    // Whether it chases (+$D0 bit 7).
    bool chasing() const;
    // C1:8F11 / 8A48 / CB53  Show the animation of its heading when the heading changed since it
    // last looked (+$DA); the action starts over (not for C1:CB53). True: it changed.
    enum class Action { Restart, Keep };
    bool face_heading(const HeadingAnims &anims, Action action = Action::Restart) const;

    // C1:8A8F  Type $85: walks, looking through walls; once it has seen the player it chases.
    ChaserTick update_xray_chaser() const;
    // C1:8B35  Type $82: walks; when it gets over a hit it chases at 1 px a frame.
    ChaserTick update_hurt_chaser() const;
    // C1:CB92  After each of its first three hits ($93) it is faster: 1, then 1.5 px a frame.
    // False: it had been hit three times already.
    bool speed_up_after_hit() const;
    // C1:CAEF  Type $93: as $85, getting faster as it is hit.
    ChaserTick update_quickening_chaser() const;

    // The blasters ($88, $89).
    // C1:892D  Start the AI over: the type's state (+$C0-$DF) and the attack count go, the
    // walking animation, the target its own cell.
    void reset_ai() const;
    // C1:8A09  Crouch on the cell's centre for $20 frames (once). True: it started now.
    bool start_attack() const;
    // C1:6631  Note the graphics index of the cell it stands on (+$AA; the original leaves it in
    // $46 too, where the next direction pick reads it).
    uint16_t note_gfx_cell() const;
    // C1:8962  When the crouch animation is over, a blast centred on its cell (once).
    // `cell`: where the bomb is (the cell the frame's tile update noted: its own).
    BlastSpawn spawn_blast(BlastKind kind, uint16_t cell) const;
    // C1:88D4  After the blast: the countdown, then the rest animation, then the AI starts again.
    BlastWait wait_after_blast() const;
    // C1:8777 / 8890  The attack frame: no blast on a tile with bit 6 set.
    AttackTick attack(BlastKind kind) const;
    // C1:86EB / 87BB  A chaser that counts its frames; when the count is out it attacks.
    BlasterTick update_blaster(BlastKind kind) const;

    // The puller ($8C). One puller at a time holds the player ($7E5D9A / $7E5D9C).
    // C1:867B  Let go of the player (the hold's bits of the move flags go).
    void let_go_of_player() const;
    // C1:86A6  Let go and start over: the move, the chase and the counts go, the walking animation.
    void stop_pulling() const;
    // C1:861F  Pull the player towards a puller that sees it `towards` (heading bits): the pad
    // direction it is pushed in, the slide along that axis held. True: a vertical pull.
    static bool pull_player(uint16_t towards);
    // C1:85D5  Stop on the cell's centre, take hold of the player, the pull animation.
    void start_pulling(uint16_t towards) const;
    // C1:8559  Take hold of the player unless another puller has it (then give up). True: it did.
    bool claim_player(uint16_t towards) const;
    // C1:8520  Look for the player (4 cells, not through walls) from the centre of its cell.
    PullTick look_to_pull() const;
    // C1:84F7  Hold on while the player stays in sight, for $140 frames at most.
    PullTick keep_pulling() const;
    // C1:84B0  The pull's part of the frame: busy() when it holds the player (or just took it).
    PullTick pull_tick() const;
    // C1:844F  Type $8C: the pull, the hurt check, then the chase (from its second frame on).
    PullerTick update_puller() const;

    // The switch chasers ($8A, $97).
    // C1:B9D1 / B937  The panel changed: stop on the cell's centre and start over, at the
    // chaser's speed (1.25 px a frame) when the panel is on its parity, else the walker's (0.5),
    // with the matching palette bytes (+$93-95 / +$96-98 to +$90-92).
    void switch_ways(SwitchParity parity) const;
    // Whether it chases now: the state it noted is on its parity.
    bool chases_at(SwitchParity parity) const;
    // C1:B85A / B81B  Type $8A / $97.
    SwitchChaserTick update_switch_chaser(SwitchParity parity) const;

    // The dasher ($86).
    // C1:6698  Its first 64 frames (+$BC counts them) it stands still with no wait: true while
    // it counts.
    bool warming_up(uint16_t *count = nullptr) const;
    // C1:66B1  One step of a dash: it stops (and rests 128 frames, crouching) in front of a wall or
    // a bomb, after 4 cells, or at a cell whose next cell is not free.
    DashStep dash_step() const;
    // C1:6751  Wait out the rest, then pick a direction: towards the player if it sees it (8
    // cells, walls and bombs block), else at random; a picked direction starts a new count of cells.
    DashPick pick_dash_direction() const;
    // C1:664B  Type $86.
    DasherTick update_dasher() const;

    // The lurker ($8B).
    // C1:83B0  When its rest is down to $20 frames (and it is not hurt) it crouches.
    LurkPose lurk_pose() const;
    // C1:83E0  A step as C1:6366's, but a stop rests $500 frames in the rest pose.
    MoveStep lurk_step() const;
    // C1:836E  Type $8B: the generic walker with the pose and the long rest.
    LurkerTick update_lurker() const;

    // The block layer ($87).
    // C1:CDB2  Count the move it starts; on the third, an empty cell it stands in gets a soft block
    // (its graphics too) and the count starts over.
    BlockDrop lay_block() const;
    // C1:CD70  Type $87: the generic walker, and lay_block() when it starts a move.
    BlockLayerTick update_block_layer() const;

    // The block passer ($8E): only $C5 / $C6 and bombs stop it (and flames and other enemies
    // the cell on).
    // C1:CD39  Aim at the next cell on unless one of those is there.
    Continuation try_pass_on() const;
    // C1:CC2D  One step of a move, as C1:6366 with those blockers.
    MoveStep pass_step() const;
    // C1:CC87  Pick a direction: towards the player in sight (8 cells, walls and bombs block),
    // else, once the wait is over, at random; a picked direction is noted at once (C1:64FE).
    PassPick pick_pass_direction() const;
    // C1:CBE7  Type $8E.
    PasserTick update_block_passer() const;

    // The jump pads ($A0, $E0).
    // C1:9661  Catch the first player standing on its cell (8 pixels each way): it rides the
    // object (+$C0 bit 14), stands still on its position, its pad cleared.
    Catch catch_player() const;
    // C1:A585  The thrown player came down on the landing cell (+$C2): it stands on its centre,
    // still, facing the way it flew; the pad is idle again. True: it landed.
    bool land_player(uint16_t *landing = nullptr) const;
    // C1:A603  Throw the player 8 cells right ($E0) or left ($A0), with the launch sound.
    Throw throw_player() const;
    // C1:A4FE  Type $A0 / $E0.
    JumpPadTick update_jump_pad() const;

    // The charger ($81).
    // C1:929E / 9217  Set off along the row / column the player was seen on (`step` the cell
    // offset towards it): stopped, the charge's speed noted (1.5 px a frame), a wait of 32 frames,
    // the heading, its animation and the sign of the speed.
    void set_off_charge(Axis axis, uint16_t step) const;
    // C1:91D3  Look for the player (the stage's sight words; the target noted) and set off.
    Sighting look_to_charge() const;
    // C1:9178  A step of the walk: at a cell's centre it looks for the player first.
    WatchStep watch_step() const;
    // C1:9128  A step of the charge: the wait, then the speed, then move steps.
    ChargeStep charge_step() const;
    // C1:90D2  Type $81: the generic walker that watches for the player in line (6 cells).
    ChargerTick update_charger() const;

    // The lunger ($92).
    // C1:BF59  Start the lunge: the animation and the cell step of its heading, stopped on the
    // cell's centre, immune (its hit points kept in +$BB), the counts cleared.
    void start_lunge() const;
    // C1:BE71  In frames $3E-$54 of the lunge, a player 1-3 cells ahead gets a flame on its cell
    // (the tile there kept in +$DC, the cell in +$DE; once).
    LungeStrike strike() const;
    // C1:BEDF  A frame of the lunge: the strike until the animation is over, then the lunge ends
    // (the hit points back, the walking animation) and the struck cell gets its tile back.
    LungeFrame lunge_frame() const;
    // C1:BE1E  Count 192 frames, then lunge from the centre of a cell.
    LungeTick lunge_tick() const;
    // C1:BDD9  Type $92: the head, the lunge; when it is not busy with it, the generic walker.
    LungerTick update_lunger() const;

    // C1:BFD5  Type $B2, a Shooter's shot: the tick, then a wall or tile $43 on its cell ends it
    // (C1:BFDE); otherwise each object on its cell from the first enemy on (C1:BFFD): an awake one
    // of a Kind with bits 8-11 ends it; an enemy that is not a gadget ends it (not a hidden
    // Teleporter) and, unless hurt already, is struck if its type is below $1A or $24-$28.
    ShotTick update_shot() const;

    // C1:947F  Type $80, the exit: the drift, the flash and the tile update, then its work (C1:94F6).
    ExitTick update_exit() const;
    // C1:9490  Opened, once its animation is over its cell gets back the tile under it (true).
    bool finish_opening() const;
    // C1:94B1  The first player, on a tile of code 1 and pressing up with the exit's cell 8 px
    // above it, is held on the centre of its own cell.
    ExitPush hold_player() const;
    // C1:9601  The exit opens: sound $4B once, then (not in worlds 1 and 3) $40 frames and sound
    // $71; then the move flags' bit 15 and the gate object's next animation.
    ExitOpening open() const;
    // C1:9518 (after the hold)  An enemy that counts is alive: the opening starts over; a flame on
    // the exit (not on a boss stage) makes the gate flash and lets out the first hidden enemy.
    ExitRelease release_hidden() const;
    // The mini-bosses ($A4-$A8).
    // C1:6813  The intro's walk out of the gate, once the gate's cell is open: along the gate's
    // column until the cell towards the middle is open, along the row to the middle, then up to
    // a tile of code 9, where the intro ends.
    WalkIn walk_in() const;
    // C1:6AEC  Its first frame: it and the first player stop flashing, it stands on its cell's
    // centre and notes the quarter of the screen it starts in.
    void start_walk_in() const;
    // C1:6E46  A carrier with a bomb in its hands: once the lift's animation is over it throws;
    // once the throw's is over it walks again, empty-handed.
    ThrowTick throw_tick() const;
    // C1:6E0E  The throw's animation is over: the walking animation, nothing carried (true).
    bool finish_throw() const;
    // C1:6E72  Look for the player along the row and the column (right, left, up, down; the
    // stage's border stops a look) and throw that way; none: the way it faces, 3 cells.
    ThrowAim aim_throw() const;
    // C1:7011  Throw what it carries `distance` cells towards `heading`: a new object (type $F1)
    // one row up, on the path of the throw. False: no free object slot.
    bool throw_carried(uint16_t heading, uint16_t distance) const;
    // C1:715A  Pick up the bomb it stands on: on its cell's centre, the lift's animation by its
    // heading; the bomb is held (frozen) and its cell and blast marks cleared.
    void pick_up(uint16_t bomb) const;
    // C1:71FA  Each bomb of the special thrower that is not going off or held: play_bomb().
    BombsPlay play_bombs() const;
    // C1:722A  By the world: kick it (world 1), make it walk (world 3, C1:724E) or set it off
    // (world 4).
    BombPlay play_bomb(uint16_t bomb) const;
    // C1:7372  World 1: with the player in line within 10 cells and the bomb's next cell that way
    // free, it slides that way (C1:7473).
    BombPlay kick_bomb(uint16_t bomb) const;
    // C1:75E3  World 4: unless the bomb lies on the boss's cell, the first spawned object in the
    // bomb's reach spares it; the player in its reach sets it off.
    BombPlay detonate_bomb(uint16_t bomb) const;
    // C1:724E / 7473 (the head)  A bomb with 3 fuse ticks or more becomes a new object on its
    // cell's centre; the bomb is held, its cell restored. None: FuseLow or NoSlot in `how`.
    std::optional<Object> bomb_object(uint16_t bomb, BombPlay::How &how) const;
    // C1:755F  The object slides `heading` at 2 px a frame.
    static void slide(const Object &o, Heading heading);
    // C1:724E / 7473 (the tail)  The object takes the boss's palette, frame count and per-frame
    // code, and the kind `kind`; the bomb's blast marks are cleared.
    void finish_bomb_object(const Object &o, uint16_t bomb, uint16_t kind) const;
    // The hunt (C1:7755-833F).
    // C1:7755  Keep to the lane; at the centre of its target cell (or with a bomb or solid tile on
    // it) decide where to go, then count down to the next bomb while the way ahead is free.
    HuntStep hunt_step() const;
    // C1:77D0  Unless cornered or fleeing, aim at the player; then escape (cornered), flee, go on
    // (the same heading) or turn to the heading it picked. A cornered one may lay a bomb first.
    std::optional<BombLay> decide_hunt() const;
    // C1:7850  The headings towards the player along x and y; the one of the further axis (ties: y).
    void aim_hunt() const;
    // C1:78A4  Towards the player on the further axis when that cell is free, else on the other;
    // neither: cornered (it stands), or fleeing when its cell is a bomb or in a blast.
    void pick_hunt_way() const;
    // C1:7FA0  The free run (cells to a blast or a solid tile) up, down, right and left of `cell`.
    static void measure_runs(uint16_t cell);
    // C1:79E2  Stop on the cell's centre in the standing animation of its heading.
    void stand_still() const;
    // C1:8290 / 82E1 / 8310 / 833F  Head one cell on: its animation, step and target, on its
    // cell's centre (C1:82BF), the speed along the heading (C1:640A).
    void head(Heading heading) const;
    // The heading of a set of heading bits (right, left, down, then up) and its cell step.
    static Heading way_of(uint16_t bits);
    static uint16_t step_of(uint16_t bits);
    // C1:7973  Walled in on three sides (solid tiles, bombs): it lays a bomb.
    std::optional<BombLay> corner_check() const;
    // C1:7A1F  Cornered: in a blast or on a bomb it flees; else it heads for the player along x,
    // or y, when that cell is free (its bomb count set to 1).
    std::optional<BombLay> escape() const;
    // C1:7B0D  Fleeing: find a corridor out, or at the end of the one it walked take its side exit.
    void flee() const;
    // C1:7B67  The corridors right, left, up and down; it walks the first that leads out (right,
    // left, down, up), else it stands, cornered.
    void find_corridor() const;
    // C1:7CA9 / 7D5B / 7E08 / 7EB5  From its cell along `step` (while the cells are in a blast): its
    // length, and whether it leads out (a cell out of the blast, or an open side cell).
    void scan_corridor(uint32_t flags, uint32_t length, uint16_t step, uint16_t side1, uint16_t side2,
                       bool bounded) const;
    // C1:7BC9 / 7C01 / 7C39 / 7C71  Walk it to its end.
    void walk_corridor(Heading heading, uint32_t flags, uint32_t length, uint16_t step) const;
    // C1:7B34  Turn into the side exit at the corridor's end.
    void take_side_exit() const;
    // C1:8098  The two cells ahead.
    WayAhead way_ahead() const;
    // C1:80D0  With the way ahead free, count down to the next bomb (+$EC; reloaded from +$EA).
    HuntAfter after_hunt_step() const;
    // C1:80F1  Lay a bomb on its cell (C1:8184): not while it carries, with no bombs left, on a
    // tile with bit 6 or with an item or a type $29 object on the cell (C1:813D).
    BombLay lay_bomb() const;
    // The frame around the hunt.
    // C1:6B4D  Forget the move and the hunt: +$4A-$4E, +$6C/$6E, +$AC/$AE, +$BA-$BE, +$C0-$DF.
    void reset_hunt() const;
    // C1:6CDE  Count the frames on one cell; after $C0 the cell is marked as in a blast (one mark
    // at a time, gone when it moves on).
    Linger linger() const;
    // C1:6BF4  Look 6 px right, left, up and down for the border tile $C6 (C1:6CBE / 6C9E / 6C5E /
    // 6C7E); on it: stop on the cell's centre, its hunt fields and the 19 words at [$97]+$BA cleared.
    BorderLook look_for_border() const;
    // C1:6D96  The lifter: carrying, the throw goes on; else on a bomb tile it lifts the first
    // bomb of the list on its cell (with 2 fuse ticks or more, liftable, not exploding or frozen).
    BombContact lift_contact() const;
    // C1:67FD  While the stage's intro runs: the tile update, the flash tick and the walk in.
    IntroTick intro_tick() const;
    // C1:6B90 / 6D3C  The frame of a mini-boss: the intro, else the flame check and the tick, the
    // bombs (lifted or played with), the linger mark, the border look; then (not carrying, not
    // hurt) the hunt while it runs, else the random walk.
    MiniBossTick update_mini_boss(MiniBoss kind) const;

    // The enemies that go after something (enemies_hunters.cpp).
    // C1:CABD  The extra life on the first player's cell: a life, and it is gone (true).
    bool give_life() const;
    // C1:CA78  Type $96.
    void update_extra_life() const;
    // C1:B389  The bomb on its cell goes (with 4 ticks of fuse or more, not exploding or frozen):
    // its cell and blast marks are cleared and its owner may place another.
    void eat_bomb() const;
    // C1:B792 / B695 / B6E6 / B737  The nearest bomb within 5 cells that way, up to a solid tile:
    // its distance ($FF: none) and slot go to the two fields.
    void smell(Heading heading, uint16_t distance_field, uint16_t bomb_field) const;
    // C1:B440  The way to the nearest bomb smelt.
    std::optional<Heading> nearest_smell() const;
    // C1:B5AE / B4C4 / B513 / B55F  Head that way unless another enemy has the next cell.
    void turn_to_bomb(Heading heading) const;
    // C1:B3F7  On a bomb it eats it; at the centre of a cell it looks for one.
    void seek_bomb() const;
    // C1:B61D  A move step (C1:6366) that only solid tiles stop, not bombs.
    MoveStep step_over_bombs() const;
    // C1:B347  Type $95.
    void update_bomb_eater() const;
    // C1:BCC1 / BCF8 / BC4E / BC85  The first player within `cells` cells that way, nothing between.
    bool player_ahead(Heading heading, int cells) const;
    // C1:BD2F  Stop on the cell's centre, immune, in the attack's animation.
    void start_igniting(Heading heading) const;
    // C1:BC12  From the centre of its cell it looks 4 cells each way for the player (true: started).
    bool look_to_ignite() const;
    // C1:BAF2  A player on a neighbour cell: that cell burns (once an attack).
    void ignite_neighbour() const;
    // C1:BB5E (the end)  The chase starts over and the burnt cell gets its floor back.
    void end_igniting() const;
    // C1:BAD2  The attack's part of the frame; true: nothing more this frame.
    bool ignite_tick() const;
    // C1:BA6B  Type $91.
    void update_igniter() const;


    // Shared by the machines, the mounts and the moving bombs.
    // A new object at its position, in its palette, starting to move (C1:C790, C1D1).
    std::optional<Object> launch(uint16_t kind) const;
    // On the centre of its cell, showing `anim` from its start.
    void pose_on_centre(uint16_t anim) const;
    // C1:9C53  The animation starts over.
    void restart_animation() const;
    // Move, drift and note the tile: a machine's frame has no hurt timer or flash.
    void move_and_tile() const;

    // World 3 (enemies_world3.cpp): mounts and their riders.
    // C1:C790  The rider thrown off appears.
    void throw_rider() const;
    // C1:C87A / C91D  It is a mount from now on.
    void become_mount() const;
    // C1:C0BC / C49E  Stunned by a flame it flashes, then loses its rider and is a mount. False:
    // neither stunned nor in a flame.
    bool stunned_tick() const;
    // C1:C721  Nobody on it: on its cell's centre, the cell solid while the player rides another.
    void stand_as_mount() const;
    // C1:C983  The first player on its cell, within 8 pixels, gets on (true).
    bool take_up_player() const;
    // C1:CA2A  Ridden: at the player's position, looking its way (not while it jumps off).
    void follow_player() const;
    // C1:C0A6 / C47A + C6EE  The frame of a mount.
    void update_mount() const;
    // C1:C1D1  Stop, immune, and shoot that way.
    void shoot(Heading heading) const;
    // C1:C186  64 frames after the last shot it looks 10 cells each way for the player.
    bool look_to_shoot() const;
    // C1:C13F  The shooting's part of the frame (true: nothing more this frame).
    bool shoot_tick() const;
    // C1:C091  Type $90.
    void update_shooter() const;
    // C1:C59E  A cell of the stage's list, at random, that no other enemy has.
    void pick_return_cell() const;
    // C1:C56F  Away: after 192 frames it comes back somewhere else.
    void away_tick() const;
    // C1:C523  After 448 frames of walking it vanishes (true: nothing more this frame).
    bool teleport_tick() const;
    // C1:C473  Type $98.
    void update_teleporter() const;
    // C1:982B  The side with a free cell two cells away the rider lands on.
    void pick_landing() const;
    // C1:97C3  Thrown off.
    void fly_off() const;
    // C1:9748  Down: it walks from now on, or hops on when the cell is solid.
    void land_or_bounce() const;
    // C1:65F1 / 971C  A frame of the flight.
    void flight_tick() const;
    // C1:96FA  Type $99: the flight, then the generic walker.
    void update_rider() const;

    // The machines (enemies_gadgets.cpp).
    // C1:9C2C  Ready for the next ride.
    void reset_cart() const;
    // C1:991F  At the end of the track the player walks up off it.
    void let_player_off() const;
    // C1:9A81  Take the first side the track goes on to, but not back; none: the ride is over.
    void take_turn(uint16_t track) const;
    // C1:9A2E  On the centre of a cell where the track does not go straight on: turn.
    void follow_track() const;
    // C1:99E5  Its picture and the player's, by its way.
    void face_cart() const;
    // C1:9954  The ride.
    void cart_ride() const;
    // C1:989E  Types $9A / $9B.
    void update_cart() const;
    // C1:A0F4 / A151 / A189 / A1C1  Go that way at its own speed.
    void set_course(Heading heading) const;
    // C1:A08F  The way along its lane, and the lane's end as the target.
    void pick_lane() const;
    // C1:9FA2  At the target cell's centre: it stands there.
    void arrive() const;
    // C1:9DBC / 9EDD  The player walks onto it / off it.
    void walk_aboard() const;
    void walk_ashore() const;
    // C1:9CDE  Standing at an end: the player gets on or off.
    void passenger_tick() const;
    // C1:9C66  Types $9C / $DC.
    void update_shuttle() const;
    // C1:A388  The way its track goes on, and the track's end as the target.
    void pick_track() const;
    // C1:A233  Its cell is solid, the one behind it track again.
    void block_track() const;
    // C1:A2B2  The first player stands right in front of it.
    bool player_in_front() const;
    // C1:A279  It pushes the player on the track in front of it along.
    void push_player() const;
    // C1:A1ED  Types $9D / $DD.
    void update_track_block() const;
    // C1:A43F  Types $9E / $DE: once its first animation is over it rises three cells and is gone.
    void update_lift_off() const;
    // C1:A93F  The bomb below it is swallowed and comes out as a $E3 object.
    void spit_out(bombs::Bomb bomb) const;
    // C1:A8CE  Types $9F / $DF.
    void update_furnace() const;
    // C1:AAC0  Types $A3 / $E3: after 16 frames it is the bomb again, about to go off.
    void update_spat_bomb() const;
    // C1:A810  Both cells solid, the floor behind it, the speed towards its side.
    void start_pushing() const;
    // C1:A72F  Settled: the hole is filled, or the block stands on its new cell.
    void settle_block() const;
    // C1:A6F3  Types $A2 / $E2.
    void update_push_block() const;

    // Bombs on the move (enemies_carried.cpp).
    // C0:8CA3  The object is gone (parked off screen).
    void vanish_off_screen() const;
    // The bomb stands on this object's cell, ticking.
    void put_down_bomb(bombs::Bomb bomb) const;
    static void work_out_blast(bombs::Bomb bomb);
    // C0:8CF0  Worlds 1 and stage 1-7: a power spot gives it nine cells; a pulled bomb its owner's range.
    void reset_range(bombs::Bomb bomb) const;
    // C0:8C14  The object goes and the bomb stands where it was; in a flame it goes off at once.
    void land_bomb(bombs::Bomb bomb) const;
    // C1:AF56  On the centre of the cell it is pulled to.
    bool reached_pull_cell() const;
    // C1:AECF / AE87 / AE3F / ADF7  The magnets that look at it within four cells, and how far.
    void look_for_magnets() const;
    // C1:AD18  A magnet has it: it shakes until it settles.
    void wobble() const;
    // C1:ACD7  Next to a magnet: caught.
    bool caught_by_magnet() const;
    // C1:AC77  One cell on towards the magnet of `side`, which must be free to take it.
    void pull_towards(int side) const;
    // C1:AB6B  The magnets' part of the frame.
    void pull_tick_by_magnets() const;
    // C1:AF90  Its fuse, flames and items on its way.
    void pulled_bomb_tick() const;
    // C1:AB52  Types $A9 / $E9.
    void update_pulled_bomb() const;
    // C1:B18A  The bomb stands still again.
    void stop_bomb() const;
    // C1:B15B  Every second frame a tick of its fuse; out: it stops (true).
    bool moving_bomb_fuse() const;
    // C1:B05D / B11A  In a flame it stops, about to go off (true).
    bool lit_by_flame() const;
    // C1:B138  The next cell is solid, a bomb or taken.
    bool kicked_bomb_blocked() const;
    // C1:B0E0  Types $AF / $EF.
    void update_kicked_bomb() const;
    // C1:B07D  Type $B0: an x-ray chaser with a fuse.
    void update_walking_bomb() const;
    // C1:B1CA  The next entry of its flight path.
    void follow_flight_path() const;
    // C1:B23B  The path is over: it is a bomb again, or hops on from an occupied cell.
    void come_down() const;
    // C1:B1AE  Types $B1 / $F1.
    void update_thrown_bomb() const;

    // C1:6571 / 6466 / 63F6  Read the neighbours, pick a random direction and start the move.
    Walk wander() const;

    // C1:77AD  Put the coordinate across the direction of movement on the middle of the cell.
    void keep_to_lane() const;

private:
    Move move_flags() const { return Move(uint16_t(u16(off_move))); }
    void set_move_flags(Move f) const { u16(off_move) = uint16_t(f); }

    // C1:C6CE  Stop, and stand on the centre of its cell (the fractions stay).
    void stop_on_cell_centre() const;
    // The side step of a detour on an axis: +-2 along the row, +-$80 along the column.
    uint16_t side_step(Axis axis) const;
    // Stand on the centre of the cell and wait `rest` frames; `keep` is what stays of the move
    // flags.
    void stop_for_a_while(Move keep, uint16_t rest) const;
    // The head of C1:66B1 (after the lane): the cell on and the target cell must be free; then
    // NotThere, or NotCentred for the caller to test.
    Dash dash_reach(DashStep &step) const;
    // C1:6366 / 83E0  A move step whose stop rests `rest` frames.
    MoveStep step_or_rest(uint16_t rest) const;
    // Walk with `step` as the step of a move in progress.
    Walk walk_with(MoveStep (Enemy::*step)() const) const;
    // The wait of C1:6466 / 6751: a pause that is not over counts down (Waiting).
    std::optional<DirectionPick> count_down_wait() const;
    // The rest of C1:6466 / 6751 once the wait is over and the own entry is free: try the heading
    // with index `h` (0-3: up, down, left, right).
    DirectionPick pick_heading(uint16_t h) const;
    // ... its cell part, once the neighbour's `tile` let it: taken by another enemy, or picked.
    DirectionPick take_heading(uint16_t h, uint16_t tile) const;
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
extern "C" void Enemy_FaceHurtChase(void);
extern "C" void Enemy_UpdateXRayChaser(void);
extern "C" void Enemy_UpdateHurtChaser(void);
extern "C" void Enemy_FaceChase(void);
extern "C" void Enemy_ResetAI(void);
extern "C" void Enemy_StartAttack(void);
extern "C" void Enemy_NoteGfxCell(void);
extern "C" void Enemy_SpawnBlast(void);
extern "C" void Enemy_WaitAfterBlast(void);
extern "C" void Enemy_AttackPiercing(void);
extern "C" void Enemy_AttackPlain(void);
extern "C" void Enemy_UpdateBlaster(void);
extern "C" void Enemy_UpdateQuickBlaster(void);
extern "C" void Enemy_FaceChaseKeepAction(void);
extern "C" void Enemy_SpeedUpAfterHit(void);
extern "C" void Enemy_UpdateQuickeningChaser(void);
extern "C" void Enemy_LetGoOfPlayer(void);
extern "C" void Enemy_StopPulling(void);
extern "C" void Enemy_PullPlayer(void);
extern "C" void Enemy_StartPulling(void);
extern "C" void Enemy_ClaimPlayer(void);
extern "C" void Enemy_LookToPull(void);
extern "C" void Enemy_KeepPulling(void);
extern "C" void Enemy_PullTick(void);
extern "C" void Enemy_UpdatePuller(void);
extern "C" void Enemy_SwitchWaysEven(void);
extern "C" void Enemy_SwitchWaysOdd(void);
extern "C" void Enemy_UpdateEvenSwitchChaser(void);
extern "C" void Enemy_UpdateOddSwitchChaser(void);
extern "C" void Enemy_WarmUp(void);
extern "C" void Enemy_DashStep(void);
extern "C" void Enemy_PickDashDirection(void);
extern "C" void Enemy_UpdateDasher(void);
extern "C" void Enemy_LurkPose(void);
extern "C" void Enemy_LurkStep(void);
extern "C" void Enemy_UpdateLurker(void);
extern "C" void Enemy_LayBlock(void);
extern "C" void Enemy_UpdateBlockLayer(void);
extern "C" void Enemy_TryPassOn(void);
extern "C" void Enemy_PassStep(void);
extern "C" void Enemy_PickPassDirection(void);
extern "C" void Enemy_UpdateBlockPasser(void);
extern "C" void Enemy_CatchPlayer(void);
extern "C" void Enemy_LandPlayer(void);
extern "C" void Enemy_ThrowPlayer(void);
extern "C" void Enemy_UpdateJumpPad(void);
extern "C" void Enemy_SetOffRow(void);
extern "C" void Enemy_SetOffColumn(void);
extern "C" void Enemy_LookToCharge(void);
extern "C" void Enemy_WatchStep(void);
extern "C" void Enemy_ChargeStep(void);
extern "C" void Enemy_UpdateCharger(void);
extern "C" void Enemy_StartLunge(void);
extern "C" void Enemy_Strike(void);
extern "C" void Enemy_LungeFrame(void);
extern "C" void Enemy_LungeTick(void);
extern "C" void Enemy_UpdateLunger(void);
extern "C" void Enemy_UpdateExit(void);
extern "C" void Enemy_UpdateShot(void);
extern "C" void Enemy_WalkIn(void);
extern "C" void Enemy_ThrowTick(void);
extern "C" void Enemy_PickUp(void);         // the bomb in [$97]
extern "C" void Enemy_PlayBombs(void);
extern "C" void Enemy_HuntStep(void);
extern "C" void Enemy_ResetHunt(void);
extern "C" void Enemy_Linger(void);
extern "C" void Enemy_LookForBorder(void);
extern "C" void Enemy_LiftContact(void);
extern "C" void Enemy_IntroTick(void);
extern "C" void Enemy_UpdateLifter(void);
extern "C" void Enemy_UpdateJuggler(void);
