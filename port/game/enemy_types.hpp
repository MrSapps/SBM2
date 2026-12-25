// The words of the enemies' records and routines: the type codes, the routines of the table C1:623E, the
// heading and the flag words, and the small enums the walkers share.
#pragma once
#include <cstdint>

namespace enemy {

// The type code in an enemy's Kind (docs/enemies.md section 5).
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

// The per-type routines (the table C1:623E gives the routine of a type).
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
    ExtraLife = 0xC1CA78,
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

// The move flags (+$C0). The low bits mean something else to each family; the names say which.
enum class Move : uint16_t {
    None = 0,
    Moving = 0x8000,        // on its way to the target cell
    Hurt = 0x1000,          // frozen by a hit, until the hurt animation is over
    Recovered = 0x0800,     // the hurt animation is over: start again
    Dropped = 0x0002,       // a carrier: what it carried has been let go
    // A blaster's attack.
    Attacking = 0x0001,     // its count ran out: the attack runs instead of the walk
    Crouching = 0x0002,     // it crouches on its cell's centre
    Blasted = 0x0004,       // the blast went off
    Resting = 0x0008,       // it rests after the blast
    // A puller's hold on the player.
    Pulling = 0x0001,       // it holds the player in its pull
    LetGo = 0x0008,         // a hit made it let go (once)
    // A charger's charge.
    Charging = 0x0080,      // it saw the player: it stands, then charges
    Rushing = 0x0040,       // ... the wait is over: it charges
    // A carrier's throw.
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

// How far a step towards the target cell has got (the head of C1:6315, 6366, 8BC1 and 8EA9).
enum class Reach {
    Blocked,                // the target cell holds a wall or a bomb
    NotThere,               // the enemy has not got to the target cell yet
    NotCentred,             // in the target cell, but not near its centre yet
    Centred,                // at the centre of the target cell: time to decide what next
};
// How a step ended.
enum class StepResult { Walking, Stopped };
// What a frame of the walker did.
enum class Walked {
    Idle,                   // it waited, or was frozen by a hit
    Stepped,                // it was on its way: one step
    Started,                // it picked a direction and set off
};
// The hurt check at the head of the walker types (C1:62E3 and its copies).
enum class Resume {
    NotHurt,                // it was not hurt
    Frozen,                 // hurt, the hurt animation still runs: nothing more this frame
    Resumed,                // the hurt animation is over: the move starts again
};

// Looking at the player along a row or a column of cells (C1:9325-942A, 8AF9).
enum class Axis { Row, Column };
// What a scan notes when it sees the player.
enum class Note { Nothing, Heading, Target };
// A look that found the player: the way it is, and the cell offset of one step towards it.
struct Sight {
    Heading way;
    uint16_t step;
    Axis axis;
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

}  // namespace enemy
