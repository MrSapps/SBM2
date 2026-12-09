// Bosses (docs/enemies.md section 6-8): the AI of the bank $CC bosses. A boss is a 64-byte
// record in $001000-$0017FF (not an Object: its own layout, run by BossEngineTick through the
// code pointer in the record's first three bytes); every frame the record's current state runs.
// The states of one boss are the named phases of its class; the pointer holds the address of the
// ROM routine each phase replaces, so the hook table maps that address to the phase.
//
// Converted so far: the sun (stage $17 and $37: body and its sparks).
#pragma once
#include <cstdint>

#include "wram.hpp"

// One boss record: the fields every boss uses. Fields are accessors; the offsets stay private.
class Boss {
public:
    explicit Boss(uint16_t record) : rec_(record) {}
    uint16_t record() const { return rec_; }

    wram::Ref<uint16_t> x() const { return u16(0x11); }
    wram::Ref<uint16_t> y() const { return u16(0x14); }
    wram::Ref<uint16_t> hit_points() const { return u16(0x20); }
    // Set by the flame / thrown bomb checks (BossFlameSense, BossBombObjHit) when it was hit.
    wram::Ref<uint16_t> hit() const { return u16(0x24); }
    // Frames of the hurt flash left (BossHurtTick2 counts it down).
    wram::Ref<uint16_t> hurt_timer() const { return u16(0x26); }
    // Where the body stood when it started to die.
    wram::Ref<uint16_t> rest_x() const { return u16(0x1A); }
    bool faces_left() const { return u8(0x0F) & 0x80; }
    void turn_around() const { u8(0x0F) ^= 0x80; }

    // C:E73D  Move along the facing by `speed` (8.8 fixed point, 24-bit position at +$10).
    void move_along_facing(uint16_t speed) const;
    // C:E74E  Move right by the signed `speed` (the same fixed point).
    void move_horizontally(uint16_t speed) const;
    // C:E787  Move down by the signed `speed` (the same fixed point, at +$13).
    void move_vertically(uint16_t speed) const;
    // C:E3A1  The draw offsets of the sprites round the body: the scroll registers in $7E5EF9 /
    // $7E5EFF are set to (anchor - position).
    void anchor_sprites(uint16_t anchor_x = 0x30, uint16_t anchor_y = 0x30) const;
    // C:A573  The player's position is inside `box` (4 words x1, x2, y1, y2 relative to the body,
    // offset by $1000) around the body.
    bool box_has_player(uint16_t box) const;
    // C:A538  Contact with the player: every other frame a marker child is spawned; touching sets
    // BossTouchP1 (the player dies). Returns the box it tested (a marker frame tests another).
    uint32_t touch_player(uint32_t box) const;

    // A record the boss makes beside itself (a spark, an explosion, a marker): C:E655 takes the
    // first free record, gives it the code `state`, the boss's position and `priority` (the order
    // the engine runs the records in) and links it into the list. When all 32 records are taken
    // the child is the (nonexistent) record past the last; the original then scribbles on the
    // memory there and so does this. `next` is the record the child was linked in front of.
    struct Child {
        uint16_t record;
        uint16_t next;
        bool made() const { return record != kNoRecord; }
    };
    static constexpr uint16_t kNoRecord = 0x1800;
    static constexpr uint8_t kDefaultPriority = 0x80;
    Child insert_child(uint32_t state, uint8_t priority) const;
    Child spawn_child(uint32_t state) const { return insert_child(state, kDefaultPriority); }

    // C:9C62  The boss is beaten: P1 keeps its hearts and is invulnerable until the stage ends.
    void defeated() const;
    // C:9C76  The player dies while the boss has no hit points left: it keeps one, so that the
    // stage is not won by a boss that dies together with the player.
    void keep_alive_while_player_dies() const;

    // The hurt flash is a palette script (records of a destination and a source, 16 colours each,
    // ended by a zero word). `by_hit_points` is a table of 4-byte entries (hit points, script
    // pointer) from which the flash picks the script of the first entry that has at least as
    // many hit points as the boss; `repeat` is the script run on the frame after.
    struct HurtFlash {
        uint32_t by_hit_points;
        uint32_t repeat;
    };
    // What a hurt tick did: nothing, counted a flash down, started one (the body was hit), or
    // started one and made the child that carries the fight on (`SplitLost`: the list was full).
    enum class Hurt : uint8_t { None, Flashing, Struck, Split, SplitLost };
    // C:A6E9  Counts the flash down (the boss loses a hit point when it ends) or, when the body
    // was hit, starts one.
    Hurt hurt_tick(HurtFlash flash) const;
    // C:A5BC  The same for the bosses that change at some hit points (a child carries on).
    Hurt hurt_tick_splitting(HurtFlash flash) const;

    // C:A266  Looks at the map under each of the points (x, y offsets from the body, ended by
    // $8000): a flame on one hurts the boss, and a lit bomb is eaten.
    bool sense_flames(uint32_t points) const;   // true when the last point ate a lit bomb
    // One point of the list (offsets from the body). True when it ate a lit bomb.
    bool sense_flame_at(uint16_t dx, uint16_t dy) const;
    // C:96D9  A bomb that has been thrown into `box` hurts the boss (and is gone).
    uint16_t sense_thrown_bombs(uint32_t box) const;   // the object that was hit, or 0
    // What became of one object of the list that function walks (a pointer into $7E).
    enum class Thrown : uint8_t { NotABomb, NotFlying, LeftOfBox, RightOfBox, AboveBox, BelowBox, Hit };
    Thrown sense_thrown_bomb(uint16_t object, uint32_t box) const;
    // Which edge of a box a point is outside of (tested in this order), or inside it.
    enum class BoxTest : uint8_t { LeftOf, RightOf, Above, Below, Inside };
    BoxTest test_box(uint32_t box, uint16_t px, uint16_t py) const;

protected:
    bool player_in_box(uint32_t box) const;
    // The sprite layer and sheet the record's animation draws on.
    void set_sprites(uint8_t layer, uint8_t sheet) const;
    // C:E49E  Start an animation script (bank $CA unless said).
    void start_animation(uint16_t script, uint8_t bank = 0xCA) const;
    // C:E4BE  Draw the current animation frame; true when the animation has run out.
    bool draw() const;
    // C:E70A  The record is done: out of the list.
    void remove() const;
    // C:9F44  Take the position of the boss controller (the first record, the body).
    void follow_controller() const;
    // The death every boss shares. `explosion_area` is the table the blasts of the dying body
    // are scattered by (see Explosion); the body stays where it died ($1A), the player is frozen.
    void begin_dying(uint16_t explosion_area, uint16_t frames) const;
    // While it dies the body stays at its rest position; `blink_below` frames before the end it
    // starts to blink off screen, a sound goes at that moment.
    void dying_blink(uint16_t blink_below) const;
    // The countdown is over: the score, the white-out child, the screen is cleared, the body gone.
    void vanish(uint16_t flash_child, uint16_t fade_frames) const;
    // The fade-out is over: the stage ends.
    void end_stage() const;
    wram::Ref<uint16_t> countdown() const { return u16(0x3A); }
    wram::Ref<uint16_t> u16(uint16_t o) const { return wram::u16(uint32_t(rec_) + o); }
    wram::Ref<uint8_t> u8(uint16_t o) const { return wram::u8(uint32_t(rec_) + o); }
    // The state routine the record runs next frame: a 24-bit ROM pointer in +0..+2, and the one
    // a hurt phase goes back to in +3..+5.
    uint16_t state_address() const { return u16(0); }
    void set_state_address(uint16_t a) const;
    void save_state() const;
    void restore_state() const;

private:
    void move_axis(uint8_t fraction_at, int16_t step) const;
    void flash_palette(HurtFlash flash) const;
    bool eat_bomb(uint16_t cell, uint16_t tile) const;

    uint16_t rec_;
};

// The sun: floats along a fixed beat, stops to strike when the player stands beside it, throws
// sparks once it is hurt, and goes down in a flash. Its hands (CC:A1A2...) are separate records.
class SunBoss : public Boss {
public:
    enum class Phase : uint8_t {
        Intro,      // flickers in while the player is frozen
        Walk,       // 1 px/frame along the facing for a while
        TurnPause,  // stands still, then turns around
        Strike,     // stops for the hands to strike the player beside it
        Hurt,       // took a hit: the hurt flash
        Dying,      // blinks and throws sparks
        Fading,     // gone: waits for the stage to end
    };

    using Boss::Boss;

    // One state routine each (hooked at the address the game stores for the phase).
    void intro() const;
    void walk() const;
    void turn_pause() const;
    void strike() const;
    void hurt() const;
    void dying() const;
    void fading() const;

    // What the parts of the sun follow: the side the player was seen on (a Side bit) and the
    // frames of the strike left.
    // C:97F0  The fight starts (the stage gives the body this as its first state): the player is
    // frozen, the colours and the picture the parts need are set up, and the tile blocks go to
    // the video memory one by one (the ROM routine that does it waits for a vertical blank, so
    // the setup spans frames: `prepare`, then `queue_tile_block(i)` + the upload for each
    // block, then `begin`).
    static constexpr unsigned kTileBlocks = 9;
    static constexpr uint16_t kFirstState = 0x9A85;
    static uint32_t upload_return(unsigned i);
    void prepare() const;
    void queue_tile_block(unsigned i) const;
    // Makes the glow, the flare, the hands and the arms and starts the intro; returns the last
    // child made.
    Child begin() const;

    wram::Ref<uint16_t> seen_side() const { return u16(0x32); }
    wram::Ref<uint16_t> strike_timer() const { return u16(0x36); }
    bool in_phase(Phase p) const;

private:
    // Frames left of: the walk, the strike, the cooldown before the next strike; and the
    // pause / intro / death countdown. `seen_side`: the player was seen left (1) / right (2).
    wram::Ref<uint16_t> walk_timer() const { return u16(0x34); }
    wram::Ref<uint16_t> strike_cooldown() const { return u16(0x38); }
    wram::Ref<uint16_t> phase_timer() const { return u16(0x3A); }

    void enter(Phase p) const;
    // The checks every phase but the intro runs; true when the body was hit.
    bool checks() const;
    void take_hit() const;
    void start_dying() const;
    void watch_for_player() const;
    bool sees_player() const;
    void spawn_sparks() const;
};

// A spark the sun throws around itself: appears at a random spot near it, burns, vanishes.
class SunSpark : public Boss {
public:
    enum class Phase : uint8_t { Appear, Burn };
    using Boss::Boss;
    void appear() const;
    void burn() const;

private:
    void enter(Phase p) const;
};

// Hook adapters (game.c); X = the boss record.
// The records the sun's intro makes beside the sun (C:97F0): they follow its position and are
// drawn from animation scripts.
class SunPart : public Boss {
public:
    using Boss::Boss;

protected:
    // C:9F44  Take the sun's position.
    void follow_sun() const { follow_controller(); }
};

// The glow of the sun's intro: it follows the sun until the sun has left its intro, then puts the
// palette back and is gone.
class SunGlow : public SunPart {
public:
    enum class Phase : uint8_t { Appear, Follow, Fade };
    using SunPart::SunPart;
    void appear() const;
    void follow() const;
    void fade() const;

private:
    void enter(Phase p) const;
};

// The flare in front of the sun: waits, bursts (sound) and stays lit.
class SunFlare : public SunPart {
public:
    enum class Phase : uint8_t { Appear, Charge, Burst, Hold };
    using SunPart::SunPart;
    void appear() const;
    void charge() const;
    void burst() const;
    void hold() const;

private:
    wram::Ref<uint16_t> charge_timer() const { return u16(0x34); }
    void enter(Phase p) const;
};

// The side a limb of the sun is on, as the sun notes where it saw the player.
enum class SunSide : uint8_t { Left = 1, Right = 2 };

// A limb swings with the sun's strike (C:A118): the further out, the further it moves.
class SunLimb : public SunPart {
public:
    using SunPart::SunPart;

protected:
    void swing() const;
    wram::Ref<uint16_t> side() const { return u16(0x34); }
    wram::Ref<uint16_t> reach() const { return u16(0x32); }
};

// The three segments of an arm on each side (the sun's intro makes six).
class SunArm : public SunLimb {
public:
    enum class Phase : uint8_t { Sway };
    using SunLimb::SunLimb;
    static constexpr uint8_t kSegments = 3;
    // Set up arm `index` (side * 3 + segment, right side first); the states are the six starts.
    void appear(uint8_t index) const;
    void sway() const;
};

// The hands strike the player: they swing, and touching one is deadly.
class SunHand : public SunLimb {
public:
    enum class Phase : uint8_t { Right, Left, Strike };
    using SunLimb::SunLimb;
    void appear(SunSide side) const;
    void strike() const;

private:
    wram::Ref<uint16_t> offset_x() const { return u16(0x22); }   // the contact box lies this far off
    wram::Ref<uint16_t> offset_y() const { return u16(0x24); }
};

// The death blast every boss starts when it is beaten: for a while it makes sparks at random
// spots round the body, within the area its +$30 pointer names (four words: the range and the
// offset of x, then of y).
class Explosion : public Boss {
public:
    enum class Phase : uint8_t { Start, Burst };
    using Boss::Boss;
    void start() const;
    void burst() const;

private:
    void enter(Phase p) const;
};

// One spark of the blast: a short animation, then gone.
class ExplosionSpark : public Boss {
public:
    enum class Phase : uint8_t { Appear, Burn };
    using Boss::Boss;
    void appear() const;
    void burn() const;

private:
    void enter(Phase p) const;
};

// The 2-8 boss: a head that floats between spots on the screen and, every time it settles, lets
// its mouth play a picture animation in which it throws bombs to the four sides. The bombs rise
// out of sight and come down again beside the player, ready to go off.
class BombDropper : public Boss {
public:
    enum class Phase : uint8_t {
        Intro,    // flickers in while the player is frozen
        Travel,   // floats towards the next spot
        Drop,     // the mouth animation; throws a bomb at four of its frames
        Hurt,     // the hurt flash
        Dying,    // blinks and throws blasts
        Fading,   // gone: waits for the stage to end
    };
    using Boss::Boss;

    // C:A9EE  The fight starts: like the sun's, the setup spans frames while the tile blocks
    // go to the video memory.
    static constexpr unsigned kTileBlocks = 6;
    static constexpr uint16_t kFirstState = 0xAB9C;
    static uint32_t upload_return(unsigned i);
    void prepare() const;
    void queue_tile_block(unsigned i) const;
    Child begin() const;

    void intro() const;
    void travel() const;
    void drop() const;
    void hurt() const;
    void dying() const;
    void fading() const;

private:
    // Velocity (8.8 pixels per frame), frames left of the move, the mouth animation (step and
    // frames left of it).
    wram::Ref<uint16_t> speed_x() const { return u16(0x28); }
    wram::Ref<uint16_t> speed_y() const { return u16(0x2A); }
    wram::Ref<uint16_t> travel_timer() const { return u16(0x34); }
    wram::Ref<uint16_t> mouth_step() const { return u16(0x16); }
    wram::Ref<uint16_t> mouth_delay() const { return u16(0x18); }

    void enter(Phase p) const;
    void pick_spot() const;
    bool checks() const;
    void animate_mouth() const;
    void throw_bomb() const;
};

// A bomb the head throws: rises off the screen, waits there, comes down on a cell round the
// player (a marker shows where) and goes off at once.
class DroppedBomb : public Boss {
public:
    enum class Phase : uint8_t { Launch, Rise, Climb, Wait, Fall };
    using Boss::Boss;
    void launch() const;
    void rise() const;
    void climb() const;
    void wait() const;
    void fall() const;

private:
    // The wait before it comes down and the cell it picks (index into the offsets round the
    // player), both given by the head.
    wram::Ref<uint16_t> wait_extra() const { return u16(0x36); }
    wram::Ref<uint16_t> offset_pick() const { return u16(0x38); }
    wram::Ref<uint16_t> fall_timer() const { return u16(0x34); }
    wram::Ref<uint16_t> tries() const { return u16(0x3A); }
    void enter(Phase p) const;
    void pick_cell() const;
    void land() const;
};

// The marker where a dropped bomb will land, blinking until it has.
class DropMarker : public Boss {
public:
    enum class Phase : uint8_t { Appear, Blink };
    using Boss::Boss;
    void appear() const;
    void blink() const;

private:
    void enter(Phase p) const;
};

// The puff where a bomb is thrown from.
class LaunchPuff : public Boss {
public:
    enum class Phase : uint8_t { Appear, Burn };
    using Boss::Boss;
    void appear() const;
    void burn() const;

private:
    void enter(Phase p) const;
};

// The part of the head's picture that follows the controller.
class DropperFace : public Boss {
public:
    enum class Phase : uint8_t { Appear, Follow };
    using Boss::Boss;
    void appear() const;
    void follow() const;

private:
    void enter(Phase p) const;
};

// The white-out after a boss is gone: plays two animations, blinks, and ends the boss music. Each
// boss has its own look (the dropper's flash places itself where the head died; the robot's is
// placed by the robot).
class DeathFlash : public Boss {
public:
    enum class Phase : uint8_t { Appear, First, Second };
    struct Look {
        uint8_t layer, sheet;                 // the sprite layer and sheet
        uint16_t first_script, second_script; // the animations (bank $C7)
        bool at_rest_position;                // starts where the controller's body died ($1A)
        uint16_t states[3];                   // the three routines (the phases)
    };
    DeathFlash(uint16_t record, const Look &look) : Boss(record), look_(look) {}
    void appear() const;
    void first() const;
    void second() const;

private:
    wram::Ref<uint16_t> blink_timer() const { return u16(0x22); }
    void enter(Phase p) const;
    const Look &look_;
};

// The 4-8 arena: the setup of the fight (C:BE05) and the record that stays behind, doing nothing,
// while the robot (its child) fights.
class RobotArena : public Boss {
public:
    using Boss::Boss;
    // The setup spans frames like the sun's: the colours and the tile blocks go to the video memory.
    static constexpr unsigned kTileBlocks = 11;
    static constexpr uint16_t kFirstState = 0xBFCF;
    static uint32_t upload_return(unsigned i);
    void prepare() const;
    void queue_tile_block(unsigned i) const;
    Child begin() const;
    void idle() const {}
};

// The robot of 4-8: walks the grid towards the player two cells at a time, hurt only by a flame
// on the cell under its centre (a bomb there it swallows), and puts down a bomb of its own when
// the player is near.
class Robot : public Boss {
public:
    enum class Phase : uint8_t {
        Arrive,   // set up where it stands
        Enter,    // flickers in while the player is frozen
        Walk,     // the fight
        Dying,    // blinks while the blasts go off
        Fading,   // gone: waits for the stage to end
    };
    using Boss::Boss;
    void arrive() const;
    void enter_arena() const;
    void walk() const;
    void dying() const;
    void fading() const;

private:
    // The direction (0 up, 1 right, 2 down, 3 left), frames to the next step on the grid, frames
    // until it may drop the next bomb.
    wram::Ref<uint16_t> direction() const { return u16(0x36); }
    wram::Ref<uint16_t> step_timer() const { return u16(0x38); }
    wram::Ref<uint16_t> bomb_wait() const { return u16(0x3A); }
    void enter(Phase p) const;
    void step_on_grid() const;
    void move_and_draw() const;
    void sense_flame_under_centre() const;
    void drop_bomb() const;
    void begin_death() const;
};

// The bomb the robot puts down: not on the map while its fuse runs, then it lands on the cell it
// is over and goes off.
class RobotBomb : public Boss {
public:
    enum class Phase : uint8_t { Arm, Fuse };
    using Boss::Boss;
    void arm() const;
    void fuse() const;

private:
    wram::Ref<uint16_t> fuse_timer() const { return u16(0x34); }
    void enter(Phase p) const;
};

extern "C" {
void Sun_Setup(void);                 // C:97F0 (and where its tile uploads return to)
void Explosion_Start(void);           // C:A90B
void Explosion_Burst(void);           // C:A92E
void ExplosionSpark_Appear(void);     // C:A9BE
void ExplosionSpark_Burn(void);       // C:A9E3
void Dropper_Setup(void);             // C:A9EE (and where its tile uploads return to)
void Dropper_Intro(void);             // C:AB9C
void Dropper_Travel(void);            // C:ABC4
void Dropper_Drop(void);              // C:AC45
void Dropper_Hurt(void);              // C:AE84
void Dropper_Dying(void);             // C:AF1D
void Dropper_Fading(void);            // C:AF89
void DroppedBomb_Launch(void);        // C:B034
void DroppedBomb_Rise(void);          // C:B078
void DroppedBomb_Climb(void);         // C:B0A9
void DroppedBomb_Wait(void);          // C:B0D5
void DroppedBomb_Fall(void);          // C:B189
void DropMarker_Appear(void);         // C:B2BC
void DropMarker_Blink(void);          // C:B2F1
void LaunchPuff_Appear(void);         // C:B286
void LaunchPuff_Burn(void);           // C:B2B1
void DropperFace_Appear(void);        // C:B30B
void DropperFace_Follow(void);        // C:B336
void DropperFlash_Appear(void);       // C:AFA3
void DropperFlash_First(void);        // C:AFD6
void DropperFlash_Second(void);       // C:B003
void Robot_Setup(void);               // C:BE05 (and where its tile uploads return to)
void Robot_Idle(void);                // C:BFCF
void Robot_Arrive(void);              // C:BFD0
void Robot_Enter(void);               // C:C019
void Robot_Walk(void);                // C:C050
void Robot_Dying(void);               // C:C38B
void Robot_Fading(void);              // C:C3F5
void RobotFlash_Appear(void);         // C:C40F
void RobotFlash_First(void);          // C:C43A
void RobotFlash_Second(void);         // C:C467
void RobotBomb_Arm(void);             // C:C554
void RobotBomb_Fuse(void);            // C:C596
void Sun_Intro(void);
void Sun_Walk(void);
void Sun_TurnPause(void);
void Sun_Strike(void);
void Sun_Hurt(void);
void Sun_Dying(void);
void Sun_Fading(void);
void SunSpark_Appear(void);
void SunSpark_Burn(void);
void SunGlow_Appear(void);
void SunGlow_Follow(void);
void SunGlow_Fade(void);
void SunFlare_Appear(void);
void SunFlare_Charge(void);
void SunFlare_Burst(void);
void SunFlare_Hold(void);
void SunArm_Right0(void);
void SunArm_Right1(void);
void SunArm_Right2(void);
void SunArm_Left0(void);
void SunArm_Left1(void);
void SunArm_Left2(void);
void SunArm_Sway(void);
void SunHand_Right(void);
void SunHand_Left(void);
void SunHand_Strike(void);

// The routines every boss calls (hooked at their ROM addresses; the registers as the callers
// leave and read them).
void Boss_InsertChild(void);          // C:E655
void Boss_SpawnChild(void);           // C:E64F
void Boss_Defeated(void);             // C:9C62
void Boss_KeepAlive(void);            // C:9C76
void Boss_HurtTick2(void);            // C:A6E9
void Boss_HurtTick(void);             // C:A5BC
void Boss_SenseFlames(void);          // C:A266
void Boss_SenseThrownBombs(void);     // C:96D9
void Boss_MoveXFacing(void);          // C:E73D
void Boss_AnchorSprites(void);        // C:E3A1
void Boss_AnchorSpritesDefault(void); // C:E36E
void Boss_TouchPlayer(void);          // C:A538
}
