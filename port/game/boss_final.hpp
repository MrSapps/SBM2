// The 5-8 final boss: the body, its arm, its head with the beam, and the balls.
#pragma once
#include <cstdint>

#include "boss.hpp"

// The 5-8 final boss (docs/enemies.md section 7). Form 1, a skull machine, patrols the top of the
// arena, slams down on the player below it and lets its arm drop balls that roll the grid; its
// picture lives in the scene buffer and changes with its hit points. Beaten, it breaks down in a
// cut scene and comes back as form 2, which flies between waypoints and is hurt only by thrown
// bombs. Its last death starts the escape (the player runs, the arena shakes).
class FinalBoss : public Boss {
public:
    enum class Phase : uint8_t {
        Appear,     // flickers in while the player is frozen
        Patrol,     // sweeps left and right; picks a slam or a volley
        Slam,       // drops on the player below and rises again
        Volley,     // stands while the arm drops balls
        Collapse,   // form 1 is beaten: the blast, the colours fade out, the bombs go off
        Pose,       // the player is put in front of it and strikes a pose
        Brighten,   // the colours come back
        Hold,       // a pause
        Descend,    // the player walks down
        Burst,      // the player poses again; two blasts go off on the body
        Vanish,     // the body flickers out; form 2's music and colours
        Reform,     // form 2 flickers in
        Fly,        // form 2 flies between waypoints
        Hurt,       // form 2 took a hit: the hurt flash
        Dying,      // form 2 blinks while the blasts go off
        Silence,    // gone: a pause
        Escape,     // the player runs, blasts go off round the arena, then the stage ends
        Over,       // nothing left to do
    };
    using Boss::Boss;

    // C:C63D  The fight starts: like the sun's, the setup spans frames while the tile blocks go to
    // the video memory; `begin` makes the arm and the head and starts the appearance.
    static constexpr unsigned kTileBlocks = 8;
    static constexpr uint16_t kFirstState = 0xC884;
    static uint32_t upload_return(unsigned i);
    void prepare() const;
    void queue_tile_block(unsigned i) const;
    Child begin() const;

    void appear() const;
    void patrol() const;
    void slam() const;
    void volley() const;
    // The cut scene between the forms.
    void collapse_scene() const;
    void pose() const;
    void brighten() const;
    void hold() const;
    void descend() const;
    void burst() const;
    void vanish_form1() const;
    // Form 2 and the end.
    void reform() const;
    void fly() const;
    void hurt() const;
    void dying() const;
    void silence() const;
    void escape() const;
    void over() const {}

    bool in_phase(Phase p) const;

protected:
    // The countdown of the cut scene and of form 2 (the field the sweep counts in).
    wram::Ref<uint16_t> scene_timer() const { return u16(0x34); }
    // The palette fades of the cut scene: to the dark colours (C:CCDE, the scene's colours kept
    // aside first) and back (C:CDE3).
    void fade_out_colours() const;
    void fade_in_colours() const;

private:
    // Form 1: frames of the sweep left (it moves while $50 or more are left), of the slam, of the
    // cooldown before the next slam; frames of moving before the next volley (the appearance's
    // countdown at first) and of the volley.
    wram::Ref<uint16_t> sweep_timer() const { return u16(0x34); }
    wram::Ref<uint16_t> slam_timer() const { return u16(0x36); }
    wram::Ref<uint16_t> slam_cooldown() const { return u16(0x38); }
    wram::Ref<uint16_t> volley_wait() const { return u16(0x3A); }
    wram::Ref<uint16_t> volley_timer() const { return u16(0x3C); }
    wram::Ref<uint16_t> unused_32() const { return u16(0x32); }   // cleared at the start, never read
    void enter(Phase p) const;
    // C:C9C2  Form 1's picture plays the animation its hit points pick.
    void animate_by_hit_points() const;
    // C:E37F  The sprites are drawn round the body.
    void anchor() const;
    // C:C8C4  Contact with the player.
    void touch() const;
    // What every phase of form 1 senses: thrown bombs, flames (a bomb on a sense point is eaten).
    void sense_hits() const;
    // C:CBE1  Form 1 is beaten: the blast starts and the cut scene follows.
    void collapse() const;
    // Form 2: the waypoint it flies to and the direction it heads in (a sixteenth of the circle, in
    // the byte at +$2F); the escape's direction (pad bits), its frames left, and the frames to the
    // next blasts.
    wram::Ref<uint16_t> waypoint() const { return u16(0x28); }
    wram::Ref<uint8_t> heading() const { return u8(0x2F); }
    wram::Ref<uint16_t> run_direction() const { return u16(0x3E); }
    wram::Ref<uint16_t> run_timer() const { return u16(0x3C); }
    wram::Ref<uint16_t> blast_timer() const { return u16(0x38); }
    // C:E390  Form 2's sprites are drawn round its body.
    void anchor_form2() const;
    // C:9C4E  The fight goes on: the player gets the hearts back and can be hurt again.
    void fight_resumes() const;
    void aim() const;
    void start_dying() const;
    void pick_run_direction() const;
    void scatter_blasts() const;
};

// The arm of form 1: hangs from the body; for a volley it drops, drops the balls and is pulled
// back; in the cut scene it sinks out of sight.
class FinalBossArm : public Boss {
public:
    enum class Phase : uint8_t { Appear, Hang, Drop, Hold, Lift, Sink, Fall, Gone };
    using Boss::Boss;
    void appear() const;
    void hang() const;
    void drop() const;
    void hold() const;
    void lift() const;
    void sink() const;
    void fall() const;
    void gone() const;

private:
    wram::Ref<uint16_t> drop_step() const { return u16(0x26); }
    void enter(Phase p) const;
    // C:D714  The cut scene has begun: it sinks.
    void start_sinking() const;
};

// The head of form 1: on top of the body; in the cut scene it is left behind in the middle of the
// arena, rises, flashes (a beam) and fades.
class FinalBossHead : public Boss {
public:
    enum class Phase : uint8_t { Appear, Watch, Fallen, Rise, Rest, Flash, Fade };
    using Boss::Boss;
    void appear() const;
    void watch() const;
    void fallen() const;
    void rise() const;
    void rest() const;
    void flash() const;
    void fade() const;

private:
    wram::Ref<uint16_t> timer() const { return u16(0x34); }
    void enter(Phase p) const;
};

// The beam of the head's flash: falls a little and is gone.
class FinalBossBeam : public Boss {
public:
    enum class Phase : uint8_t { Appear, Fall };
    using Boss::Boss;
    void appear() const;
    void fall() const;

private:
    wram::Ref<uint16_t> timer() const { return u16(0x34); }
    void enter(Phase p) const;
};

// A ball of the volley: dropped below the arm on a column, it blinks for a while (and already
// rolls), then a second record takes it over (it copies the ball's fields) and rolls on: one
// pixel a frame along the grid, re-aimed every 32 frames towards the player, turned clockwise at
// a bomb or a hard block ahead; deadly to touch, gone after its time.
class FinalBall : public Boss {
public:
    enum class Phase : uint8_t { Drop, Blink, HandOver, TakeOver, Roll };
    using Boss::Boss;
    void drop() const;
    void blink() const;
    void hand_over() const { remove(); }
    void take_over() const;
    void roll_on() const;

private:
    // Frames left to live; the direction (0 up, 1 right, 2 down, 3 left); frames to the next aim;
    // frames it waits (blocked on every side); the blink before the hand-over (the record the
    // second one copies, there); the turns left of the obstacle check.
    wram::Ref<uint16_t> life() const { return u16(0x34); }
    wram::Ref<uint16_t> direction() const { return u16(0x36); }
    wram::Ref<uint16_t> aim_timer() const { return u16(0x38); }
    wram::Ref<uint16_t> stuck() const { return u16(0x2E); }
    wram::Ref<uint16_t> blink_timer() const { return u16(0x30); }
    wram::Ref<uint16_t> turns_left() const { return u16(0x3E); }
    void enter(Phase p) const;
    void move() const;
    void aim() const;
    void steer() const;
    void avoid_obstacles() const;
    bool blocked_ahead() const;
    void draw_and_age() const;
    void roll() const;
};
