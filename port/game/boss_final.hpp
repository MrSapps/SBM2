// The 5-8 final boss: the body, its arm, its head with the beam, and the balls.
#pragma once
#include <cstdint>

#include "boss.hpp"
#include "boss_shared.hpp"

// The 5-8 final boss (docs/enemies.md section 7). Form 1, a skull machine, patrols the top of the
// arena, slams down on the player below it and lets its arm drop balls that roll the grid; its
// picture lives in the scene buffer and changes with its hit points. Beaten, it breaks down in a
// cut scene and comes back as form 2, which flies between waypoints and is hurt only by thrown
// bombs. Its last death starts the escape (the player runs, the arena shakes).
class FinalBoss : public Boss {
public:
    using Boss::Boss;

    // C:C63D  The fight starts: like the sun's, the setup spans frames while the tile blocks go to
    // the video memory; `begin` makes the arm and the head and starts the appearance.
    static constexpr unsigned kTileBlocks = 8;
    void prepare() const;
    static boss_shared::TileBlock tile_block(unsigned i);
    void begin() const;

    void appear() const;            // flickers in while the player is frozen
    void patrol() const;            // sweeps left and right; picks a slam or a volley
    void slam() const;              // drops on the player below and rises again
    void volley() const;            // stands while the arm drops balls
    // The cut scene between the forms.
    void collapse_scene() const;    // form 1 is beaten: the blast, the colours fade out, the bombs go off
    void pose() const;              // the player is put in front of it and strikes a pose
    void brighten() const;          // the colours come back
    void hold() const;              // a pause
    void descend() const;           // the player walks down
    void burst() const;             // the player poses again; two blasts go off on the body
    void vanish_form1() const;      // the body flickers out; form 2's music and colours
    // Form 2 and the end.
    void reform() const;            // form 2 flickers in
    void fly() const;               // form 2 flies between waypoints
    void hurt() const;              // form 2 took a hit: the hurt flash
    void dying() const;             // form 2 blinks while the blasts go off
    void silence() const;           // gone: a pause
    void escape() const;            // the player runs, blasts go off round the arena, then the stage ends
    void over() const {}


protected:
    // The countdown of the cut scene and of form 2 (the field the sweep counts in).
    // The palette fades of the cut scene: to the dark colours (C:CCDE, the scene's colours kept
    // aside first) and back (C:CDE3).
    void fade_out_colours() const;
    void fade_in_colours() const;

private:
    // Form 1: frames of the sweep left (it moves while $50 or more are left), of the slam, of the
    // cooldown before the next slam; frames of moving before the next volley (the appearance's
    // countdown at first) and of the volley.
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
    // C:D714  The cut scene has begun: it sinks.
    void start_sinking() const;
};

// The head of form 1: on top of the body; in the cut scene it is left behind in the middle of the
// arena, rises, flashes (a beam) and fades.
class FinalBossHead : public Boss {
public:
    using Boss::Boss;
    void appear() const;
    void watch() const;
    void fallen() const;
    void rise() const;
    void rest() const;
    void flash() const;
    void fade() const;
};

// The beam of the head's flash: falls a little and is gone.
class FinalBossBeam : public Boss {
public:
    using Boss::Boss;
    void appear() const;
    void fall() const;
};

// A ball of the volley: dropped below the arm on a column, it blinks for a while (and already
// rolls), then a second record takes it over (it copies the ball's fields) and rolls on: one
// pixel a frame along the grid, re-aimed every 32 frames towards the player, turned clockwise at
// a bomb or a hard block ahead; deadly to touch, gone after its time.
class FinalBall : public Boss {
public:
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
    void move() const;
    void aim() const;
    void steer() const;
    void avoid_obstacles() const;
    bool blocked_ahead() const;
    void draw_and_age(bool in_front) const;
    void roll(bool in_front) const;
};
